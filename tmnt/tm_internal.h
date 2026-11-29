/*
 * TMNT core internals: the machine state shared by the core's files.
 *
 * One machine runs at a time. `m` holds the 68000's side and the video;
 * tm_sound.c keeps the sound board (which may run on another core).
 */
#ifndef TM_INTERNAL_H
#define TM_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "tm.h"
#include "tm_port.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The board's timing: a 6 MHz pixel clock, 384 x 264, 59.185 Hz; the 68000
 * at 8 MHz, 512 cycles a line (TM_MAIN_PER_FRAME in tm.h). Vblank is lines
 * 240-263 and 0-15: a frame starts at line 240, and the visible part (lines
 * 16-239, the picture's rows 0-223) starts 40 lines into it. */
#define TM_MAIN_PER_LINE 512
#define TM_VBLANK_END (40 * TM_MAIN_PER_LINE)
#define TM_FIRST_LINE 16

/* The sound CPU's cycles in a frame: 3.579545 MHz over the same frame
 * (60479.7). A main CPU cycle is 945/2112 of a sound CPU cycle. */
#define TM_SOUND_PER_FRAME 60480
#define TM_SOUND_PER_LINE 229

/* The K052109's RAM as the 68000 sees it (MAME's k052109_word_noA12): word
 * w holds byte w of the chip's RAM in its high half and byte 0x2000 + w in
 * its low one. Words 0000-07ff are the fixed layer's map (the high byte the
 * colour and bank, the low one the code), 0800-0fff layer A's, 1000-17ff
 * layer B's; 1800-1fff the scroll RAM and the registers. */
#define K52_F 0x0000
#define K52_A 0x0800
#define K52_B 0x1000
#define K52_SCROLL_Y 0x1800 /* the high bytes: layer A, the low ones: layer B */
#define K52_SCROLL_X 0x1a00
#define K52_ADDRMAP 0x1c00
#define K52_SCROLLCTRL 0x1c80
#define K52_BANK01 0x1d80
#define K52_ROMSUBBANK 0x1e00
#define K52_TILEFLIP 0x1e80
#define K52_BANK23 0x1f00

/* A scrolling layer's scroll for a frame, as the K052109 latches it at the
 * end of vblank (MAME's update_scroll). */
typedef struct
{
    uint8_t rows;       /* 1: one X for the layer; else 256 values of X, by line of the layer */
    uint8_t cols;       /* 1: one Y; else 64 values of Y, by column of the layer */
    uint16_t xs[256];   /* X by line of the layer (rows > 1), xs[0] otherwise */
    uint8_t ys[64];     /* Y by column (cols > 1), ys[0] otherwise */
} tm_scroll_t;

typedef struct
{
    int set; /* tm_set_id_t, or -1 */
    int variant;
    tm_fmt_t fmt;
    int samplerate;
    int is_tmnt;

    /* the data, see tm_part_t */
    const uint8_t *part[TM_P_COUNT];
    uint32_t part_size[TM_P_COUNT];

    /* the 68000's RAM and the video RAM, 16-bit words in the host's order */
    uint16_t ram[0x2000];  /* 060000-063fff */
    uint16_t ram2[0x2000]; /* M.I.A.: 040000-043fff */
    uint16_t palram[0x800]; /* 080000-080fff, the low bytes only */
    uint16_t k52[0x2000];   /* 100000-107fff, see above */
    uint16_t obj[0x200];    /* the K051960's sprites, 140400-1407ff */
    uint16_t obj_buf[0x200]; /* as copied at the start of vblank */
    uint8_t k51937[8];      /* 140000-140007: control, shadows, ROM bank */
    uint32_t sprite_busy_until; /* the sprite copy's busy flag, in cycles of the frame */

    uint8_t last_0a0000;   /* bit 3, whose falling edge interrupts the sound CPU */
    uint8_t irq5_mask;
    uint8_t rmrd;          /* the K052109's char ROM is read through its RAM */
    uint8_t priority;      /* 0c0000 bits 2-3 */
    uint8_t dsw[TM_DIP_PORTS];
    uint32_t inputs;
    uint8_t palette_dirty;

    tm_scroll_t scroll[2]; /* layers A and B */

    tm_event_t events[TM_MAX_EVENTS];
    int nevents;

    tm_stats_t stats;
    uint32_t fast_bytes;
} tm_t;

extern tm_t m;

/* tm.c: the 68000's cycle of the frame now */
uint32_t tm_main_cycle_now(void);

/* tm_video.c */
void tm_video_init(void);
void tm_video_reset(void);
/* the end of vblank: the scroll of the frame */
void tm_video_latch_scroll(void);

/* tm_sound.c */
void tm_sound_start(void);

/* --- Profiling ---------------------------------------------------------------
 * In TM_FRAME_STATS builds: CPU cycles summed per part of the frame into
 * tm_prof[]: 0 the 68000, 1 the sound board (2 the YM2151, 3 the other
 * chips, 7 the Z80 included), 4 drawing (5 the layers and 6 the sprites
 * included). The board provides tm_cycles() and prints the sums. */
#if TM_FRAME_STATS
#define TM_NPROF 8
extern uint32_t tm_prof[TM_NPROF];
uint32_t tm_cycles(void);
#define TM_PROF_START(t) const uint32_t t = tm_cycles()
#define TM_PROF_ADD(i, t) (tm_prof[i] += tm_cycles() - (t))
#else
#define TM_PROF_START(t) ((void)0)
#define TM_PROF_ADD(i, t) ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif
