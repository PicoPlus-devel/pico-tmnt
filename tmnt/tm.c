/*
 * TMNT and M.I.A.: the 68000's side of the board and the frame, after
 * MAME's konami/tmnt.cpp (license BSD-3-Clause, copyright-holders Nicola
 * Salmoria) and konami/k052109.cpp, k051960.cpp (license BSD-3-Clause,
 * Fabio Priuli, Acho A. Tang, R. Belmont).
 *
 * Main CPU (68000, 8 MHz):
 *   000000-05ffff  ROM (M.I.A.: 000000-03ffff)
 *   040000-043fff  RAM (M.I.A. only)
 *   060000-063fff  RAM
 *   080000-080fff  palette: the low bytes, 1024 colours of xBGR555
 *   0a0000  (r)    COINS; (w) b0-1 coin counters, b3 high then low
 *                  interrupts the sound CPU, b5 enables IRQ5, b7 reads the
 *                  K052109's char ROM through its RAM (RMRD)
 *   0a0002/4/6     P1, P2, P3 (TMNT)
 *   0a0009  (w)    the sound latch
 *   0a0010         DSW1; (w) watchdog
 *   0a0012         DSW2
 *   0a0014         P4 (TMNT)
 *   0a0018         DSW3
 *   0c0000  (w)    priority: b2 the sprites under layer A (TMNT)
 *   100000-107fff  K052109 (see tm_bus.h)
 *   140000-140007  K051937: b0 of 140000 reads the sprite copy's busy flag
 *   140400-1407ff  K051960: 128 sprites of 8 bytes
 * Interrupt: IRQ5 at the start of vblank while enabled, asserted until bit
 * 5 of 0a0000 is cleared. Unmapped addresses read 0.
 *
 * The main CPU only writes to the sound board (the latch and the
 * interrupt), so the 68000 runs its frame in two parts, split at the end of
 * vblank, where the K052109 latches the layers' scroll; the sound board
 * runs afterwards from the events of the frame (tm_sound.c).
 */
#include "tm_internal.h"

#include "tm_bus.h"
#include "m68k.h"

tm_t m = {.set = -1};

const uint16_t *tm_fetch_page[256];
const uint16_t *tm_rd_page[256];
uint16_t *tm_wr_page[256];

/* what is not mapped executes as zeros (flash) */
static const uint16_t zero_page[2048];

/* The 4 KB pages of the program ROM kept in SRAM, in order of how much they
 * are read, from 140 s of attract mode and scripted play after the boot's
 * test (the host harness's --profile): 83% of the instructions of TMNT
 * (World 4 Players), 99% of M.I.A.'s (version T). */
static const uint8_t hot_pages_tmnt[] = {2, 71, 70, 9, 3, 30, 29, 72};
static const uint8_t hot_pages_mia[] = {4, 2, 1, 0, 5, 22, 3, 6};
#define NHOT_TMNT (int)sizeof(hot_pages_tmnt)
#define NHOT_MIA (int)sizeof(hot_pages_mia)

#if TM_FRAME_STATS
uint32_t tm_prof[TM_NPROF];
#endif

/* the 68000's cycles of this frame run so far (the last frame's overshoot
 * included) */
static int32_t done;
/* the overshoot carried into the next frame */
static int32_t debt;

uint32_t TM_HOT(tm_main_cycle_now)(void)
{
    int32_t cycle = done + m68k_cycles_run();
    if (cycle < 0)
        cycle = 0;
    return (uint32_t)cycle;
}

static void TM_HOT(add_event)(uint8_t kind, uint8_t value)
{
    if (m.nevents >= TM_MAX_EVENTS)
    {
        m.stats.events_dropped++;
        return;
    }
    tm_event_t *e = &m.events[m.nevents++];
    e->cycle = tm_main_cycle_now();
    if (e->cycle >= TM_MAIN_PER_FRAME)
        e->cycle = TM_MAIN_PER_FRAME - 1;
    e->kind = kind;
    e->value = value;
}

/* ---------------------------------------------------------------------------
 * The slow side of the bus
 * ------------------------------------------------------------------------ */

/* A player's port, KONAMI16_LSB, active low: b0 left, b1 right, b2 up, b3
 * down, b4-6 buttons 1-3, b7 start (the two-player TMNT). */
static uint8_t player_port(uint32_t p, uint32_t start)
{
    uint8_t v = (uint8_t)(p & 0x3f);
    if (!m.is_tmnt)
        v |= (uint8_t)(p & 0x40); /* M.I.A.'s third button */
    if (start)
        v |= 0x80;
    return (uint8_t)~v;
}

static uint8_t TM_HOT(io_r)(unsigned port)
{
    const uint32_t in = m.inputs;
    const int two_p = m.is_tmnt && !tm_variant_4p((tm_set_id_t)m.set, m.variant);
    switch (port)
    {
    case 0x00: /* COINS */
        if (m.is_tmnt)
            return (uint8_t)~(((in & TM_IN_COIN1) ? 0x01 : 0) | ((in & TM_IN_COIN2) ? 0x02 : 0) |
                              ((in & TM_IN_SERVICE) ? 0x10 : 0));
        return (uint8_t)~(((in & TM_IN_COIN1) ? 0x01 : 0) | ((in & TM_IN_COIN2) ? 0x02 : 0) |
                          ((in & TM_IN_START1) ? 0x08 : 0) | ((in & TM_IN_START2) ? 0x10 : 0) |
                          ((in & TM_IN_SERVICE) ? 0x40 : 0));
    case 0x02:
        return player_port(in & 0x7f, two_p && (in & TM_IN_START1));
    case 0x04:
        return player_port((in >> 8) & 0x7f, two_p && (in & TM_IN_START2));
    case 0x06: /* P3 */
    case 0x14: /* P4 */
        return m.is_tmnt ? 0xff : 0x00;
    case 0x10:
        return m.dsw[TM_DIP_DSW1];
    case 0x12:
        return m.dsw[TM_DIP_DSW2];
    case 0x18:
        return m.dsw[TM_DIP_DSW3];
    }
    return 0;
}

/* The K052109's char ROM read through its RAM (RMRD set): MAME's
 * k052109_device::read with the tile callback for layer 0. The graphics are
 * kept as pixels (tm_load.c); the ROM's byte is made from them: byte p of a
 * row of a tile holds bit p of its 8 pixels, the leftmost in bit 7. */
static uint8_t k52_char_rom(unsigned a)
{
    const unsigned o = (a >> 1) & 0x3fff;
    const unsigned offset = ((o & 0x3000) >> 1) | (o & 0x07ff);
    const int color = m.k52[K52_ROMSUBBANK] >> 8;
    const int b01 = m.k52[K52_BANK01] >> 8, b23 = m.k52[K52_BANK23] >> 8;
    const int charrombank[4] = {b01 & 15, b01 >> 4, b23 & 15, b23 >> 4};
    const int bank = charrombank[(color & 0x0c) >> 2] >> 2;
    uint32_t code = (offset & 0x1fff) >> 5;
    if (m.is_tmnt)
        code |= (uint32_t)(((color & 0x03) << 8) | ((color & 0x10) << 6) | ((color & 0x0c) << 9) | (bank << 13));
    else
        code |= (uint32_t)((color & 0x01) << 8);
    code &= m.part_size[TM_P_TILES] / 32 - 1;
    const unsigned off = offset & 0x1f;
    const uint32_t row = ((const uint32_t *)m.part[TM_P_TILES])[code * 8 + (off >> 2)];
    const int plane = (int)(off & 3);
    uint8_t v = 0;
    for (int x = 0; x < 8; x++)
        v |= (uint8_t)(((row >> (4 * x + plane)) & 1) << (7 - x));
    return v;
}

/* the sprite copy's busy flag, which changes with the time: a change for
 * the polling loop detector */
static uint8_t TM_HOT(k51937_r)(unsigned offset)
{
    if ((offset & 7) == 0)
    {
        tm_m68k_changes++;
        return tm_main_cycle_now() < m.sprite_busy_until ? 1 : 0;
    }
    return 0;
}

unsigned TM_HOT(tm_m68k_read16_slow)(unsigned a)
{
    if (a >= 0x100000 && a < 0x108000)
        return (unsigned)k52_char_rom(a) << 8; /* RMRD: the high byte only */
    switch (a >> 12)
    {
    case 0x80: /* the palette: the low bytes */
        return m.palram[(a & 0xfff) >> 1] & 0xff;
    case 0xa0:
        if ((a & 0xfff) < 0x20)
            return io_r(a & 0x1e);
        break;
    case 0x140:
        if ((a & 0xfff) < 8)
            return ((unsigned)k51937_r(a & 6) << 8) | k51937_r((a & 6) + 1);
        break;
    }
    return 0;
}

unsigned TM_HOT(tm_m68k_read8_slow)(unsigned a)
{
    if (a >= 0x100000 && a < 0x108000)
        return k52_char_rom(a);
    switch (a >> 12)
    {
    case 0x80:
        return (a & 1) ? (m.palram[(a & 0xfff) >> 1] & 0xff) : 0;
    case 0xa0:
        if ((a & 0xfff) < 0x20)
            return (a & 1) ? io_r(a & 0x1e) : 0;
        break;
    case 0x140:
        if ((a & 0xfff) < 8)
            return k51937_r(a & 7);
        break;
    }
    return 0;
}

/* 0a0000: MAME's tmnt_state::_0a0000_w, the low byte */
static void TM_HOT(io_0a0000_w)(uint8_t data)
{
    /* bit 3 high then low interrupts the sound CPU */
    if (m.last_0a0000 == 0x08 && !(data & 0x08))
    {
        add_event(TM_EV_IRQ, 0);
        m.stats.sound_irqs++;
    }
    m.last_0a0000 = data & 0x08;
    m.irq5_mask = data & 0x20;
    if (!m.irq5_mask)
        m68k_set_irq(0);
    m.rmrd = (data & 0x80) ? 1 : 0;
}

static void TM_HOT(k51937_w)(unsigned offset, uint8_t data)
{
    m.k51937[offset & 7] = data;
}

/* a write of 16 bits or 8 (mask: the byte lanes, 0xff00 the high one) */
static void TM_HOT(write_slow)(unsigned a, unsigned v, unsigned mask)
{
    tm_m68k_changes++;
    switch (a >> 12)
    {
    case 0x80:
        if (mask & 0x00ff)
        {
            m.palram[(a & 0xfff) >> 1] = (uint16_t)(v & 0xff);
            m.palette_dirty = 1;
        }
        break;
    case 0xa0:
        switch (a & 0xffe)
        {
        case 0x000:
            /* the handler sees the low byte; a byte written to the even
             * address leaves it 0 (MAME) */
            io_0a0000_w((mask & 0x00ff) ? (uint8_t)v : 0);
            break;
        case 0x008:
            if (mask & 0x00ff)
            {
                add_event(TM_EV_LATCH, (uint8_t)v);
                m.stats.latch_writes++;
            }
            break;
        }
        break;
    case 0xc0:
        if ((a & 0xffe) == 0 && m.is_tmnt)
            m.priority = (uint8_t)((((mask & 0x00ff) ? v : 0) & 0x0c) >> 2);
        break;
    case 0x140:
        if ((a & 0xfff) < 8)
        {
            if (mask & 0xff00)
                k51937_w(a & 6, (uint8_t)(v >> 8));
            if (mask & 0x00ff)
                k51937_w((a & 6) + 1, (uint8_t)v);
        }
        break;
    }
}

void TM_HOT(tm_m68k_write16_slow)(unsigned a, unsigned v)
{
    if (a >= 0x100000 && a < 0x108000)
        return;
    write_slow(a, v & 0xffff, 0xffff);
}

void TM_HOT(tm_m68k_write8_slow)(unsigned a, unsigned v)
{
    v &= 0xff;
    if (a & 1)
        write_slow(a & ~1u, v, 0x00ff);
    else
        write_slow(a, v << 8, 0xff00);
}

/* MAME's ASSERT_LINE: the line stays until the game clears it (bit 5 of
 * 0a0000) */
int TM_HOT(tm_m68k_int_ack)(int level)
{
    (void)level;
    return M68K_INT_ACK_AUTOVECTOR;
}

/* ---------------------------------------------------------------------------
 * Life cycle
 * ------------------------------------------------------------------------ */

void tm_init(tm_fmt_t fmt, int samplerate)
{
    m.fmt = fmt;
    m.samplerate = samplerate;
    m.set = -1;
    for (int p = 0; p < 256; p++)
    {
        tm_fetch_page[p] = zero_page;
        tm_rd_page[p] = NULL;
        tm_wr_page[p] = NULL;
    }
    tm_video_init();
}


void *tm_idle_memory(uint32_t *bytes)
{
    *bytes = (uint32_t)sizeof(m);
    return &m;
}
int tm_start(tm_set_id_t set, int variant, const uint8_t *const *parts, const uint32_t *part_sizes,
             tm_alloc_fn fast)
{
    if ((int)set < 0 || set >= TM_SET_COUNT || variant < 0 || variant >= tm_sets[set].nvariants)
        return 0;
    m.set = -1;
    m.fast_bytes = 0;
    for (int p = 0; p < TM_P_COUNT; p++)
    {
        m.part[p] = parts[p];
        m.part_size[p] = part_sizes[p];
    }
    m.is_tmnt = set == TM_SET_TMNT;
    const uint16_t *rom = (const uint16_t *)parts[TM_P_MAIN];
    const int rom_pages = (int)(part_sizes[TM_P_MAIN] / 4096);

    /* the pages: the ROM, its hottest pages copied into SRAM, the RAM */
    for (int p = 0; p < 256; p++)
    {
        tm_fetch_page[p] = zero_page;
        tm_rd_page[p] = NULL;
        tm_wr_page[p] = NULL;
    }
    for (int p = 0; p < rom_pages; p++)
        tm_fetch_page[p] = tm_rd_page[p] = rom + p * 2048;
    const uint8_t *hot = m.is_tmnt ? hot_pages_tmnt : hot_pages_mia;
    const int nhot = m.is_tmnt ? NHOT_TMNT : NHOT_MIA;
    for (int i = 0; i < nhot; i++)
    {
        uint16_t *copy = fast ? (uint16_t *)fast(4096) : NULL;
        if (!copy)
            break;
        memcpy(copy, rom + hot[i] * 2048, 4096);
        tm_fetch_page[hot[i]] = tm_rd_page[hot[i]] = copy;
        m.fast_bytes += 4096;
    }
    for (int p = 0; p < 4; p++)
    {
        tm_fetch_page[0x60 + p] = tm_rd_page[0x60 + p] = tm_wr_page[0x60 + p] = m.ram + p * 2048;
        if (!m.is_tmnt)
            tm_fetch_page[0x40 + p] = tm_rd_page[0x40 + p] = tm_wr_page[0x40 + p] = m.ram2 + p * 2048;
    }

    uint8_t dips[TM_DIP_PORTS];
    tm_dip_defaults(set, variant, dips);
    tm_set_dips(dips);
    m.set = set;
    m.variant = variant;

    static int cpu_done;
    if (!cpu_done)
    {
        m68k_init();
        m68k_set_cpu_type(M68K_CPU_TYPE_68000);
        cpu_done = 1;
    }
    tm_sound_start();
    tm_reset();
    return 1;
}

int tm_running(void)
{
    return m.set;
}

uint32_t tm_fast_bytes(void)
{
    return m.fast_bytes;
}

const tm_stats_t *tm_stats(void)
{
    m.stats.main_pc = m68k_get_reg(NULL, M68K_REG_PC);
    extern uint32_t tm_m68k_spins;
    m.stats.m68k_spins = tm_m68k_spins;
    return &m.stats;
}

void tm_set_dips(const uint8_t *ports)
{
    for (int p = 0; p < TM_DIP_PORTS; p++)
        m.dsw[p] = ports[p];
}

void tm_reset(void)
{
    if (m.set < 0)
        return;
    memset(m.ram, 0, sizeof(m.ram));
    memset(m.ram2, 0, sizeof(m.ram2));
    memset(m.palram, 0, sizeof(m.palram));
    memset(m.k52, 0, sizeof(m.k52));
    memset(m.obj, 0, sizeof(m.obj));
    memset(m.obj_buf, 0, sizeof(m.obj_buf));
    memset(m.k51937, 0, sizeof(m.k51937));
    m.sprite_busy_until = 0;
    m.last_0a0000 = 0;
    m.irq5_mask = 0;
    m.rmrd = 0;
    m.priority = 0;
    m.palette_dirty = 1;
    m.nevents = 0;
    done = debt = 0;
    memset(&m.stats, 0, sizeof(m.stats));
    tm_video_reset();
    m68k_set_irq(0);
    m68k_pulse_reset();
}

/* ---------------------------------------------------------------------------
 * Running
 * ------------------------------------------------------------------------ */

static void TM_HOT(run_to)(int32_t target)
{
    const int32_t n = target - done;
    if (n > 0)
        done += m68k_execute(n);
}

void TM_HOT(tm_run_frame)(uint32_t inputs)
{
    if (m.set < 0)
        return;
    m.inputs = inputs;
    m.nevents = 0;
    TM_PROF_START(t0);

    /* the start of vblank (MAME's vblank callbacks): the K051960 copies the
     * sprites unless bit 4 of its control stops it, busy meanwhile (32
     * clocks of 6 MHz per active sprite, 18 per other); IRQ5 */
    if (!(m.k51937[0] & 0x10))
    {
        int active = 0;
        for (int s = 0; s < 128; s++)
        {
            active += m.obj[s * 4] >> 15;
            for (int k = 0; k < 4; k++)
                m.obj_buf[s * 4 + k] = m.obj[s * 4 + k];
        }
        m.sprite_busy_until = (uint32_t)((active * 32 + (128 - active) * 18) * 4 / 3);
    }
    else
        m.sprite_busy_until = 0;
    if (m.irq5_mask)
    {
        m68k_set_irq(5);
        m.stats.main_irqs++;
    }

    done = debt;
    run_to(TM_VBLANK_END);
    tm_video_latch_scroll();
    run_to(TM_MAIN_PER_FRAME);
    debt = done - TM_MAIN_PER_FRAME;
    TM_PROF_ADD(0, t0);
    if (m.nevents > (int)m.stats.max_events)
        m.stats.max_events = (uint32_t)m.nevents;
}

int tm_take_events(const tm_event_t **events)
{
    *events = m.events;
    return m.nevents;
}
