/*
 * The 68000's bus: what Musashi reads and writes, inline, from the machine's
 * RAM (tm_internal.h) and the ROM pages. Included by m68kconf.h, so every
 * file of Musashi sees it.
 *
 * The CPU's first megabyte goes through tables of 4 KB pages: for
 * instruction fetches tm_fetch_page (the ROM, its pages copied into SRAM,
 * the RAM, a page of zeros for the rest), for data tm_rd_page and
 * tm_wr_page (NULL where the slow side of tm.c answers). The RAM is 16-bit
 * words in the host's byte order, so a byte at address A is at byte A ^ 1
 * of its word (both the host and the board are little-endian). Above the
 * first megabyte, the K052109's RAM and the K051960's sprites are answered
 * here too.
 *
 * The K052109 is wired to the 68000 without its A12 (MAME's
 * k052109_word_noA12): 100000-107fff mirror 4000 words twice, and a word
 * access reads or writes only the high byte, the chip's RAM at the word's
 * index; the low byte, at the index + 0x2000, is reached by a byte access to
 * the odd address only. That is MAME's behaviour, and the game's.
 *
 * From pico-rastan's ra_bus.h (from pico-salamander's sal_bus.h).
 */
#ifndef TM_BUS_H
#define TM_BUS_H

#include <stdint.h>

#include "tm_internal.h"

extern const uint16_t *tm_fetch_page[256];
extern const uint16_t *tm_rd_page[256];
extern uint16_t *tm_wr_page[256];

/* musashi/m68kcpu.c: for the polling loop detector, the I/O changes and the
 * words of RAM written since its last check, with what they held then */
extern uint32_t tm_m68k_changes;
typedef struct
{
    uint16_t *p[16];
    uint16_t old[16];
    uint8_t n, overflow;
} tm_m68k_wlog_t;
extern tm_m68k_wlog_t tm_m68k_wlog;

/* a word about to change */
static inline void tm_m68k_log(uint16_t *p)
{
    if (tm_m68k_wlog.overflow)
        return;
    for (int i = 0; i < tm_m68k_wlog.n; i++)
        if (tm_m68k_wlog.p[i] == p)
            return;
    if (tm_m68k_wlog.n == 16)
    {
        tm_m68k_wlog.overflow = 1;
        return;
    }
    tm_m68k_wlog.p[tm_m68k_wlog.n] = p;
    tm_m68k_wlog.old[tm_m68k_wlog.n++] = *p;
}

/* tm.c: the interrupt acknowledge, and the slow side of the bus: the
 * palette, the inputs, the registers, the K052109's char ROM and what is
 * unmapped */
int tm_m68k_int_ack(int level);
unsigned tm_m68k_read16_slow(unsigned a);
unsigned tm_m68k_read8_slow(unsigned a);
void tm_m68k_write16_slow(unsigned a, unsigned v);
void tm_m68k_write8_slow(unsigned a, unsigned v);

static inline unsigned tm_m68k_fetch16(unsigned a)
{
    return tm_fetch_page[(a >> 12) & 0xff][(a & 0xfff) >> 1];
}

static inline unsigned tm_m68k_fetch32(unsigned a)
{
    return (tm_m68k_fetch16(a) << 16) | tm_m68k_fetch16(a + 2);
}

/* The K052109's word for 68000 address a (1xxxxx, below 108000). */
static inline uint16_t *tm_k52_word(unsigned a)
{
    const unsigned o = (a >> 1) & 0x3fff;
    return &m.k52[((o & 0x3000) >> 1) | (o & 0x07ff)];
}

static inline unsigned tm_m68k_read16(unsigned a)
{
    a &= 0xffffff;
    if (a < 0x100000)
    {
        const uint16_t *p = tm_rd_page[a >> 12];
        if (p)
            return p[(a & 0xfff) >> 1];
        return tm_m68k_read16_slow(a);
    }
    if (a < 0x108000)
    {
        if (m.rmrd)
            return tm_m68k_read16_slow(a);
        return *tm_k52_word(a) & 0xff00;
    }
    if ((a & 0xfffc00) == 0x140400)
        return m.obj[(a & 0x3ff) >> 1];
    return tm_m68k_read16_slow(a);
}

static inline unsigned tm_m68k_read8(unsigned a)
{
    a &= 0xffffff;
    if (a < 0x100000)
    {
        const uint16_t *p = tm_rd_page[a >> 12];
        if (p)
            return ((const uint8_t *)p)[(a & 0xfff) ^ 1];
        return tm_m68k_read8_slow(a);
    }
    if (a < 0x108000)
    {
        if (m.rmrd)
            return tm_m68k_read8_slow(a);
        return ((const uint8_t *)tm_k52_word(a))[(a & 1) ^ 1];
    }
    if ((a & 0xfffc00) == 0x140400)
        return ((const uint8_t *)&m.obj[(a & 0x3ff) >> 1])[(a & 1) ^ 1];
    return tm_m68k_read8_slow(a);
}

static inline unsigned tm_m68k_read32(unsigned a)
{
    return (tm_m68k_read16(a) << 16) | tm_m68k_read16(a + 2);
}

static inline void tm_m68k_write16(unsigned a, unsigned v)
{
    a &= 0xffffff;
    uint16_t *p;
    if (a < 0x100000)
    {
        uint16_t *page = tm_wr_page[a >> 12];
        if (!page)
        {
            tm_m68k_write16_slow(a, v);
            return;
        }
        p = &page[(a & 0xfff) >> 1];
    }
    else if (a < 0x108000)
    {
        /* the high byte only */
        p = tm_k52_word(a);
        v = (v & 0xff00) | (*p & 0x00ff);
    }
    else if ((a & 0xfffc00) == 0x140400)
        p = &m.obj[(a & 0x3ff) >> 1];
    else
    {
        tm_m68k_write16_slow(a, v);
        return;
    }
    if (*p != (uint16_t)v)
    {
        tm_m68k_log(p);
        *p = (uint16_t)v;
    }
}

static inline void tm_m68k_write8(unsigned a, unsigned v)
{
    a &= 0xffffff;
    uint16_t *p;
    if (a < 0x100000)
    {
        uint16_t *page = tm_wr_page[a >> 12];
        if (!page)
        {
            tm_m68k_write8_slow(a, v);
            return;
        }
        p = &page[(a & 0xfff) >> 1];
    }
    else if (a < 0x108000)
        p = tm_k52_word(a);
    else if ((a & 0xfffc00) == 0x140400)
        p = &m.obj[(a & 0x3ff) >> 1];
    else
    {
        tm_m68k_write8_slow(a, v);
        return;
    }
    uint8_t *b = &((uint8_t *)p)[(a & 1) ^ 1];
    if (*b != (uint8_t)v)
    {
        tm_m68k_log(p);
        *b = (uint8_t)v;
    }
}

static inline void tm_m68k_write32(unsigned a, unsigned v)
{
    tm_m68k_write16(a, v >> 16);
    tm_m68k_write16(a + 2, v & 0xffff);
}

#endif
