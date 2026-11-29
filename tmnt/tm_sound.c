/*
 * TMNT and M.I.A.: the sound board, after MAME's konami/tmnt.cpp (license
 * BSD-3-Clause, copyright-holders Nicola Salmoria).
 *
 * Sound CPU (Z80, 3.579545 MHz):
 *   0000-7fff  ROM
 *   8000-87ff  RAM
 *   9000       (TMNT) b1 the uPD7759's /RESET, b2 plays the title theme
 *              while set; reads back what was written
 *   a000  (r)  the latch the main CPU writes
 *   b000-b00d  K007232 (register 12 sets the volumes: the high nibble of
 *              channel A, the low nibble of channel B)
 *   c000-c001  YM2151 (its IRQ is not connected)
 *   d000  (w)  (TMNT) uPD7759 data
 *   e000  (w)  (TMNT) b0 the uPD7759's /ST, inverted
 *   f000  (r)  (TMNT) the uPD7759's /BUSY
 * Interrupts (IRQ, held until taken) come from the main CPU (bit 3 of
 * 0a0000 falling).
 *
 * The title theme is a 512 KB sample of 16-bit words in Yamaha's floating
 * point format, which the board plays through a YM3014 at 20 kHz; MAME's
 * samples device plays it, with linear interpolation, and so does this one.
 *
 * The main CPU only ever reaches this board through the latch and the
 * interrupt line, so the board runs a frame at a time after the main CPU,
 * from that frame's writes and interrupts, timestamped in main CPU cycles.
 * That is exact: whatever the sound CPU reads from the latch at a given
 * cycle is what the main CPU had last written by then. It lets the board run
 * on the same core after each frame, or on core1 a frame behind.
 *
 * The chips are rendered up to the current cycle before each register write
 * and read, so every write lands at its own sample. MAME's mix, into one
 * speaker: TMNT the YM2151 at 0.40 (both outputs), the K007232 at 0.15
 * (both), the uPD7759 at 0.30, the title theme at 0.25; M.I.A. the YM2151 at
 * 0.75 and the K007232 at 0.15.
 *
 * From pico-salamander's sal_sound.c.
 */
#include "tm_internal.h"

#include "k007232.h"
#include "upd7759.h"
#include "ym2151.h"
#include "z80.h"

#define YM_CLOCK 3579545
#define PCM_CLOCK 3579545
#define UPD_CLOCK 640000
#define TITLE_RATE 20000
#define TITLE_SAMPLES 0x40000

/* MAME's levels in Q8 of the chips' own full scale: the YM2151's 16 bits,
 * the K007232's 32640 (sample x volume x 2), the uPD7759's 256 (as 16 bits:
 * x 128), the title theme's 16 bits */
#define YM_GAIN_TMNT_Q8 102 /* 0.40 */
#define YM_GAIN_MIA_Q8 192  /* 0.75 */
#define PCM_GAIN_Q8 38      /* 0.15 */
#define UPD_GAIN_Q8 9830    /* 0.30 x 128 */
#define TITLE_GAIN_Q8 64    /* 0.25 */

/* the whole mix, in Q8: MAME's mix peaks at about 21000 (TMNT) and 17500
 * (M.I.A.) in play, at about 2000 RMS; half as loud again */
#define MASTER_Q8 384

#define MAX_CHUNK 64

typedef struct
{
    z80_t cpu;
    uint8_t ram[0x800];
    uint8_t latch;
    uint8_t sres; /* 9000 as written */
    ym2151_t ym;
    k007232_t pcm;
    upd7759_t upd;

    /* the title theme */
    const int16_t *title;
    uint8_t title_playing;
    uint32_t title_pos;  /* 18.14: the sample, and the fraction for the interpolation */
    uint32_t title_step;

    /* the frame being made */
    int16_t *out;        /* stereo, interleaved */
    int nout, pos;       /* samples in the frame, and made so far */
    int32_t frame_cycle; /* sound CPU cycles of the frame done by the current slice's start */
    int32_t slice_start; /* the CPU's icount at the start of the slice */
} sound_t;

static sound_t snd;

/* The host harness's choice of what is heard (--only): bit 0 the YM2151,
 * bit 1 the K007232, bit 2 the uPD7759, bit 3 the title theme. */
int tm_snd_mask = 15;

/* The host harness's log of the YM2151's writes (--ymlog); NULL on the board. */
void (*tm_ym_log)(int a0, uint8_t value, int sample);

/* ---------------------------------------------------------------------------
 * Audio
 * ------------------------------------------------------------------------ */

static inline int16_t TM_HOT(clamp16)(int32_t v)
{
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (int16_t)v;
}

/* the title theme, n samples added to t */
static void TM_HOT(title_render)(int32_t *t, int n)
{
    if (!snd.title_playing)
        return;
    uint32_t pos = snd.title_pos;
    for (int i = 0; i < n; i++)
    {
        const uint32_t k = pos >> 14;
        if (k >= TITLE_SAMPLES)
        {
            snd.title_playing = 0;
            break;
        }
        const int32_t s1 = snd.title[k];
        const int32_t s2 = k + 1 < TITLE_SAMPLES ? snd.title[k + 1] : s1;
        const int32_t f = (int32_t)(pos & 0x3fff);
        t[i] += (s1 * (0x4000 - f) + s2 * f) >> 14;
        pos += snd.title_step;
    }
    snd.title_pos = pos;
}

/* Renders the chips up to sample `upto` of the frame. */
static void TM_HOT(render_upto)(int upto)
{
    if (upto > snd.nout)
        upto = snd.nout;
    while (snd.pos < upto)
    {
        int n = upto - snd.pos;
        if (n > MAX_CHUNK)
            n = MAX_CHUNK;
        int32_t l[MAX_CHUNK], r[MAX_CHUNK], a[MAX_CHUNK], b[MAX_CHUNK], u[MAX_CHUNK], t[MAX_CHUNK];
        for (int i = 0; i < n; i++)
            l[i] = r[i] = a[i] = b[i] = u[i] = t[i] = 0;
        TM_PROF_START(t0);
        ym2151_render(&snd.ym, l, r, n);
        TM_PROF_ADD(2, t0);
        TM_PROF_START(t1);
        k007232_render(&snd.pcm, a, b, n);
        if (m.is_tmnt)
        {
            upd7759_render(&snd.upd, u, n);
            title_render(t, n);
        }
        TM_PROF_ADD(3, t1);
        const int gy = (tm_snd_mask & 1) ? (m.is_tmnt ? YM_GAIN_TMNT_Q8 : YM_GAIN_MIA_Q8) : 0;
        const int gp = (tm_snd_mask & 2) ? PCM_GAIN_Q8 : 0;
        const int gu = (tm_snd_mask & 4) ? UPD_GAIN_Q8 : 0;
        const int gt = (tm_snd_mask & 8) ? TITLE_GAIN_Q8 : 0;
        int16_t *out = snd.out + 2 * snd.pos;
        for (int i = 0; i < n; i++)
        {
            const int32_t mix = (l[i] + r[i]) * gy + (a[i] + b[i]) * gp + u[i] * gu + t[i] * gt;
            const int16_t v = clamp16((int32_t)(((int64_t)mix * MASTER_Q8) >> 16));
            out[2 * i] = v;
            out[2 * i + 1] = v;
        }
        snd.pos += n;
    }
}

/* The sample of the frame the sound CPU is at now. */
static inline int TM_HOT(sample_now)(void)
{
    int32_t cycle = snd.frame_cycle + (snd.slice_start - snd.cpu.icount);
    if (cycle < 0)
        cycle = 0;
    /* 60480 * 735 fits in 32 bits: no 64-bit division (in flash) */
    return (int)(((uint32_t)cycle * (uint32_t)snd.nout) / TM_SOUND_PER_FRAME);
}

/* ---------------------------------------------------------------------------
 * Sound CPU memory
 * ------------------------------------------------------------------------ */

/* The chips are brought up to now before they are read, as MAME's stream
 * update does: the YM2151's flags, the uPD7759's busy flag and the
 * K007232's start-on-read depend on the time. They are also changes for the
 * Z80's polling loop detector, as their time is not the CPU's. */
static uint8_t TM_HOT(s_read)(z80_t *cpu, uint16_t addr)
{
    switch (addr & 0xf000)
    {
    case 0x9000:
        return m.is_tmnt ? snd.sres : 0;
    case 0xa000:
        return snd.latch;
    case 0xb000:
        if ((addr & 0xfff) <= 13)
        {
            z80_spin_break(cpu);
            render_upto(sample_now());
            if ((addr & 0xf) == 5 || (addr & 0xf) == 11)
                m.stats.k007232_starts++;
            return k007232_read(&snd.pcm, addr & 0xf);
        }
        return 0;
    case 0xc000:
        if ((addr & 0xfff) <= 1)
        {
            z80_spin_break(cpu);
            render_upto(sample_now());
            return ym2151_read(&snd.ym, addr & 1);
        }
        return 0;
    case 0xf000:
        if (m.is_tmnt && !(addr & 0xfff))
        {
            z80_spin_break(cpu);
            render_upto(sample_now());
            return upd7759_busy_r(&snd.upd) ? 1 : 0;
        }
        return 0;
    }
    return 0;
}

static void TM_HOT(s_write)(z80_t *cpu, uint16_t addr, uint8_t value)
{
    (void)cpu;
    switch (addr & 0xf000)
    {
    case 0x9000:
        if (m.is_tmnt && !(addr & 0xfff))
        {
            render_upto(sample_now());
            upd7759_reset_w(&snd.upd, (value >> 1) & 1);
            if (value & 0x04)
            {
                if (!snd.title_playing)
                {
                    snd.title_playing = 1;
                    snd.title_pos = 0;
                    m.stats.title_starts++;
                }
            }
            else
                snd.title_playing = 0;
            snd.sres = value;
        }
        break;
    case 0xb000:
        if ((addr & 0xfff) <= 13)
        {
            render_upto(sample_now());
            k007232_write(&snd.pcm, addr & 0xf, value);
            if ((addr & 0xf) == 5 || (addr & 0xf) == 11)
                m.stats.k007232_starts++;
            if ((addr & 0xf) == 12)
            {
                /* MAME's volume_callback */
                k007232_set_volume(&snd.pcm, 0, (value >> 4) * 0x11, 0);
                k007232_set_volume(&snd.pcm, 1, 0, (value & 0x0f) * 0x11);
            }
        }
        break;
    case 0xc000:
        if ((addr & 0xfff) <= 1)
        {
            const int now = sample_now();
            if (addr & 1)
            {
                render_upto(now); /* a register: up to now with the old value */
                if (snd.ym.lastreg == 0x08)
                    m.stats.ym_keyons++;
            }
            if (tm_ym_log)
                tm_ym_log(addr & 1, value, now);
            ym2151_write(&snd.ym, addr & 1, value);
        }
        break;
    case 0xd000:
        if (m.is_tmnt && !(addr & 0xfff))
        {
            render_upto(sample_now());
            upd7759_port_w(&snd.upd, value);
        }
        break;
    case 0xe000:
        if (m.is_tmnt && !(addr & 0xfff))
        {
            render_upto(sample_now());
            const int was_idle = upd7759_busy_r(&snd.upd);
            upd7759_start_w(&snd.upd, !(value & 1));
            if (was_idle && !upd7759_busy_r(&snd.upd))
                m.stats.upd_starts++;
        }
        break;
    }
}

static uint8_t s_in(z80_t *cpu, uint16_t port)
{
    (void)cpu;
    (void)port;
    return 0xff;
}

static void s_out(z80_t *cpu, uint16_t port, uint8_t value)
{
    (void)cpu;
    (void)port;
    (void)value;
}

/* ---------------------------------------------------------------------------
 * Life cycle
 * ------------------------------------------------------------------------ */

void tm_sound_start(void)
{
    ym2151_init(&snd.ym, YM_CLOCK, (uint32_t)m.samplerate);
    k007232_init(&snd.pcm, m.part[TM_P_K007232], m.part_size[TM_P_K007232], PCM_CLOCK, (uint32_t)m.samplerate);
    upd7759_init(&snd.upd, m.part[TM_P_UPD], m.part_size[TM_P_UPD] ? m.part_size[TM_P_UPD] : 1, UPD_CLOCK,
                 (uint32_t)m.samplerate);
    snd.title = (const int16_t *)m.part[TM_P_TITLE];
    snd.title_step = (uint32_t)(((uint64_t)TITLE_RATE << 14) / (uint32_t)m.samplerate);
    tm_sound_reset();
}

void tm_sound_reset(void)
{
    z80_t *cpu = &snd.cpu;
    memset(snd.ram, 0, sizeof(snd.ram));
    snd.latch = 0;
    snd.sres = 0;
    z80_init(cpu);
    z80_reset(cpu);
    for (int p = 0; p < 256; p++)
    {
        cpu->rd_page[p] = NULL;
        cpu->wr_page[p] = NULL;
    }
    for (int p = 0; p < 0x80; p++)
        cpu->rd_page[p] = m.part[TM_P_SOUND] + p * 256;
    for (int p = 0; p < 8; p++)
        cpu->rd_page[0x80 + p] = cpu->wr_page[0x80 + p] = snd.ram + p * 256;
    cpu->read = s_read;
    cpu->write = s_write;
    cpu->in = s_in;
    cpu->out = s_out;
    cpu->spin_state = NULL;
    ym2151_reset(&snd.ym);
    k007232_reset(&snd.pcm);
    /* MAME's machine reset: the uPD7759's control flip-flops are cleared,
     * /ST is 1 and /RESET 0 */
    upd7759_reset(&snd.upd);
    snd.upd.start = 1;
    snd.upd.reset = 1;
    upd7759_reset_w(&snd.upd, 0);
    snd.title_playing = 0;
    snd.title_pos = 0;
}

/* ---------------------------------------------------------------------------
 * A frame
 * ------------------------------------------------------------------------ */

/* Runs the sound CPU for `cycles`, about a line at a time. A CPU halted with
 * no interrupt to take only waits: its cycles are counted instead of run. */
static void TM_HOT(run_sound)(int cycles)
{
    z80_t *cpu = &snd.cpu;
    while (cycles > 0)
    {
        const int n = cycles < TM_SOUND_PER_LINE ? cycles : TM_SOUND_PER_LINE;
        if (cpu->halt && !cpu->irq_state)
        {
            cpu->icount += n;
            if (cpu->icount > 0)
                cpu->icount = 0;
        }
        else
        {
            snd.slice_start = cpu->icount + n;
            z80_run(cpu, n);
        }
        snd.frame_cycle += n;
        cycles -= n;
    }
}

/* A main CPU cycle of the frame as a sound CPU cycle: 60480 / 135168 =
 * 945 / 2112. */
static inline int32_t TM_HOT(sound_cycle)(uint32_t main_cycle)
{
    return (int32_t)((main_cycle * 945u) / 2112u);
}

void TM_HOT(tm_sound_frame)(const tm_event_t *events, int nevents, int16_t *audio, int n)
{
    for (int i = 0; i < 2 * n; i++)
        audio[i] = 0;
    if (m.set < 0)
        return;
    snd.out = audio;
    snd.nout = n;
    snd.pos = 0;
    snd.frame_cycle = 0;
    snd.slice_start = snd.cpu.icount;

    TM_PROF_START(t0);
    int ev = 0;
    int32_t t = 0;
    while (t < TM_SOUND_PER_FRAME)
    {
        int32_t until = TM_SOUND_PER_FRAME;
        if (ev < nevents && sound_cycle(events[ev].cycle) < until)
            until = sound_cycle(events[ev].cycle);
        run_sound(until - t);
        t = until;
        while (ev < nevents && sound_cycle(events[ev].cycle) <= t)
        {
            const tm_event_t *e = &events[ev++];
            if (e->kind == TM_EV_LATCH)
                snd.latch = e->value;
            else if (e->kind == TM_EV_IRQ)
                z80_hold_irq(&snd.cpu, 0xff);
            z80_spin_break(&snd.cpu);
        }
    }
    render_upto(n);
    TM_PROF_ADD(1, t0); /* the whole board, the chips (2, 3) included */
    m.stats.sound_pc = snd.cpu.pc.w;
    m.stats.z80_spins = snd.cpu.spins;
}
