/*
 * TMNT and M.I.A.: the picture, after MAME's konami/tmnt.cpp (license
 * BSD-3-Clause, Nicola Salmoria) with konami/k052109.cpp and k051960.cpp
 * (license BSD-3-Clause, Fabio Priuli, Acho A. Tang, R. Belmont) and MAME's
 * tilemap and zoomed drawing (emu/tilemap.cpp, emu/drawgfxt.ipp, license
 * BSD-3-Clause, Aaron Giles).
 *
 * Back to front (MAME's screen_update):
 *   - the K052109's layer B, opaque;
 *   - the K051960's sprites, when bit 2 of the priority register is set;
 *   - layer A, pen 0 transparent;
 *   - the sprites, when that bit is clear;
 *   - the fixed layer, pen 0 transparent.
 * A layer is 64x32 tiles of 8x8 (512x256 pixels). Layers A and B scroll as
 * the K052109 latched it at the end of vblank: by the whole layer, by line
 * (per line or per 8 lines) and by column of 8 pixels, or both. The layers
 * are shown 96 pixels (the fixed one) and 90 pixels (A and B) to the left
 * (MAME's scrolldx). A map entry is a byte of code and a byte of colour; the
 * game's wiring turns the colour byte, the K052109's bank registers and the
 * code into the tile and its colour code (MAME's tile callbacks).
 *
 * The sprites are drawn in the order of their priority code, the highest on
 * top; of two with the same code, only the later one in RAM. A sprite is 1x1
 * to 8x8 cells of 16x16, zoomed in X and Y; pen 15 of a sprite with the
 * shadow attribute darkens what is under it (by 0.75 in TMNT, MAME's 0.6 in
 * M.I.A.). A pixel is darkened once however many shadows cover it, as on
 * the board: bit 15 of the canvas's pixel (which the HSTX output ignores)
 * marks it darkened.
 *
 * Colours: 1024 of xBGR555 in the low bytes of 080000-080fff, two bytes
 * each, high byte first; turned into the canvas's format once per frame
 * when they have changed.
 *
 * Drawn in bands of rows (tm_render_rows): each band complete before the
 * next. The graphics are 4-bit pixels in memory (tm_load.c), read a row of
 * 8 pixels (32 bits) at a time.
 */
#include "tm_internal.h"

/* The palette in the canvas's format (RGB555). */
static uint16_t TM_RAM_DATA pal16[1024];

/* The shadow: a component of 5 bits darkened */
static uint8_t TM_RAM_DATA shade[32];

/* The tile attributes of the frame, per layer and colour byte. */
typedef struct
{
    uint16_t code_hi; /* bits added to the code byte */
    uint16_t pal;     /* the colour code x 16 */
    uint8_t flip;     /* bit 0 X, bit 1 Y */
} tattr_t;

static tattr_t TM_RAM_DATA tattr[3][256];

/* the fixed layer's column scroll: none */
static const uint8_t TM_RAM_CONST zero_ys[64];

/* The sprites of the frame, in drawing order. */
typedef struct
{
    int16_t ox, oy;   /* MAME's: X 0-511, Y the screen line of the top */
    int16_t top, bot; /* the screen lines covered, [top, bot) */
    int32_t zoomx, zoomy;
    uint16_t code;
    uint16_t pal;
    uint8_t w, h;
    uint8_t flipx, flipy;
    uint8_t shadow;
} spr_t;

static spr_t TM_RAM_DATA spr[128];
static int nspr;

/* The host harness's choice of what is drawn (--layers): bit 0 the fixed
 * layer, 1 layer A, 2 layer B, 3 the sprites. */
int tm_video_mask = 15;

static const uint8_t TM_RAM_CONST xoffset[8] = {0, 1, 4, 5, 16, 17, 20, 21};
static const uint8_t TM_RAM_CONST yoffset[8] = {0, 2, 8, 10, 32, 34, 40, 42};
static const uint8_t TM_RAM_CONST width_of[8] = {1, 2, 1, 2, 4, 2, 4, 8};
static const uint8_t TM_RAM_CONST height_of[8] = {1, 1, 2, 2, 2, 4, 4, 8};

/* Y zoom is not linear (MAME's values, from Devastators) */
static const uint8_t TM_RAM_CONST zoomy_table[0x40] = {
    0x00, 0x01, 0x03, 0x05, 0x07, 0x09, 0x0a, 0x0c, 0x0e, 0x0f, 0x11, 0x12, 0x14, 0x15, 0x16, 0x18,
    0x19, 0x1a, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29,
    0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2e, 0x2f, 0x30, 0x31, 0x31, 0x32, 0x33, 0x34, 0x34, 0x35, 0x36,
    0x36, 0x37, 0x38, 0x38, 0x39, 0x39, 0x3a, 0x3b, 0x3b, 0x3c, 0x3c, 0x3d, 0x3d, 0x3e, 0x3e, 0x3f};

void tm_video_init(void)
{
    nspr = 0;
}

void tm_video_reset(void)
{
    nspr = 0;
    m.palette_dirty = 1;
    memset(m.scroll, 0, sizeof(m.scroll));
    /* MAME's shadow factor: 0.75 for TMNT, the palette's default 0.6 for
     * M.I.A.; on the 8-bit components MAME makes of the 5-bit ones */
    const int f_q8 = m.is_tmnt ? 192 : 154;
    for (int c = 0; c < 32; c++)
        shade[c] = (uint8_t)(((((c << 3) | (c >> 2)) * f_q8) >> 8) >> 3);
}

static void rebuild_palette(void)
{
    for (int i = 0; i < 1024; i++)
    {
        const uint16_t v = (uint16_t)(((m.palram[2 * i] & 0xff) << 8) | (m.palram[2 * i + 1] & 0xff)); /* xBGR555 */
        pal16[i] = (uint16_t)(((v & 31) << 10) | (v & (31 << 5)) | ((v >> 10) & 31));
    }
    m.palette_dirty = 0;
    m.stats.palette_rebuilds++;
}

/* A scrolling layer's byte of the K052109's RAM: layer A's in the high
 * bytes, layer B's in the low ones */
static inline uint8_t scroll_byte(int t, int w)
{
    return t ? (uint8_t)(m.k52[w] & 0xff) : (uint8_t)(m.k52[w] >> 8);
}

/* MAME's k052109_device::update_scroll, at the end of vblank: per screen
 * line the X scroll, per column of the layer the Y scroll */
void TM_HOT(tm_video_latch_scroll)(void)
{
    static const uint16_t rows_table[4] = {1, 1, 32, 256};
    const uint8_t ctrl_all = (uint8_t)(m.k52[K52_SCROLLCTRL] >> 8);
    for (int t = 0; t < 2; t++)
    {
        tm_scroll_t *s = &m.scroll[t];
        const uint8_t ctrl = (uint8_t)((ctrl_all >> (3 * t)) & 7);
        const int rows = rows_table[ctrl & 3];
        const int cols = (ctrl & 4) ? 64 : 1;
        s->rows = (uint8_t)(rows == 256 ? 0 : rows); /* 0 stands for 256 */
        s->cols = (uint8_t)cols;
        if (rows == 1)
        {
            const uint16_t x = (uint16_t)((scroll_byte(t, K52_SCROLL_X) + 256 * scroll_byte(t, K52_SCROLL_X + 1)) & 511);
            for (int y = 0; y < 256; y++)
                s->xs[y] = x;
        }
        else
        {
            const int mask = rows == 256 ? 0xff : 0xf8;
            for (int y = 0; y < 256; y++)
            {
                const int e = y & mask;
                s->xs[y] = (uint16_t)((scroll_byte(t, K52_SCROLL_X + 2 * e) +
                                       256 * scroll_byte(t, K52_SCROLL_X + 2 * e + 1)) & 511);
            }
        }
        if (cols == 1)
        {
            const uint8_t y = scroll_byte(t, K52_SCROLL_Y + 12);
            for (int c = 0; c < 64; c++)
                s->ys[c] = y;
        }
        else
        {
            for (int c = 0; c < 64; c++)
                s->ys[c] = scroll_byte(t, K52_SCROLL_Y + c);
        }
    }
}

/* MAME's k052109_device::get_tile_info with tmnt.cpp's tile callbacks, for
 * every colour byte */
static void build_tile_attrs(void)
{
    static const uint8_t colorbase[3] = {0, 32, 40};
    const uint8_t addrmap = (uint8_t)(m.k52[K52_ADDRMAP] >> 8);
    const uint8_t tileflip = (uint8_t)((m.k52[K52_TILEFLIP] >> 8) & 7);
    const uint8_t b01 = (uint8_t)(m.k52[K52_BANK01] >> 8), b23 = (uint8_t)(m.k52[K52_BANK23] >> 8);
    const uint8_t charrombank[4] = {(uint8_t)(b01 & 15), (uint8_t)(b01 >> 4), (uint8_t)(b23 & 15), (uint8_t)(b23 >> 4)};
    for (int layer = 0; layer < 3; layer++)
        for (int a = 0; a < 256; a++)
        {
            int color = a;
            int bank = charrombank[(color & 0x0c) >> 2];
            if (!(addrmap & 0x40))
                color = (color & 0xf3) | ((bank & 0x03) << 2);
            bank >>= 2;
            const int flipy = color & 0x02;
            int flags = 0, code_hi, col;
            if (m.is_tmnt)
            {
                code_hi = ((color & 0x03) << 8) | ((color & 0x10) << 6) | ((color & 0x0c) << 9) | (bank << 13);
                col = colorbase[layer] + ((color & 0xe0) >> 5);
            }
            else
            {
                flags = (color & 0x04) ? 1 : 0;
                if (layer == 0)
                {
                    code_hi = (color & 0x01) << 8;
                    col = colorbase[0] + ((color & 0x80) >> 5) + ((color & 0x10) >> 1);
                }
                else
                {
                    code_hi = ((color & 0x01) << 8) | ((color & 0x18) << 6) | (bank << 11);
                    col = colorbase[layer] + ((color & 0xe0) >> 5);
                }
            }
            if (!(tileflip & 2))
                flags &= ~1;
            if (flipy && (tileflip & 4))
                flags |= 2;
            tattr_t *t = &tattr[layer][a];
            t->code_hi = (uint16_t)code_hi;
            t->pal = (uint16_t)((col & 63) * 16);
            t->flip = (uint8_t)flags;
        }
}

/* MAME's k051960_sprites_draw, its list: sorted by priority code */
static void build_sprites(void)
{
    int16_t sorted[128];
    for (int i = 0; i < 128; i++)
        sorted[i] = -1;
    for (int s = 0; s < 128; s++)
    {
        const uint16_t w0 = m.obj_buf[s * 4];
        if (w0 & 0x8000)
            sorted[(w0 >> 8) & 0x7f] = (int16_t)s;
    }
    const uint8_t shadow_config = m.k51937[1] & 7;
    const uint32_t nsprites = m.part_size[TM_P_SPRITES] / 128;
    nspr = 0;
    for (int pri = 0; pri < 128; pri++)
    {
        const int s = sorted[pri];
        if (s < 0)
            continue;
        const uint16_t *b = &m.obj_buf[s * 4];
        /* bytes 0-7: b[0] = 0,1; b[1] = 2,3; b[2] = 4,5; b[3] = 6,7 */
        int code = (b[1] >> 8) | ((b[0] & 0x1f) << 8);
        const int color_byte = b[1] & 0xff;
        const int shadow = !(shadow_config & 4) && ((shadow_config & 2) || (color_byte & 0x80));
        if (m.is_tmnt)
            code |= (color_byte & 0x10) << 9;
        const int color = 16 + (color_byte & 0x0f);
        const int size = (b[0] & 0xe0) >> 5;
        const int w = width_of[size], h = height_of[size];
        if (w >= 2)
            code &= ~0x01;
        if (h >= 2)
            code &= ~0x02;
        if (w >= 4)
            code &= ~0x04;
        if (h >= 4)
            code &= ~0x08;
        if (w >= 8)
            code &= ~0x10;
        if (h >= 8)
            code &= ~0x20;
        const int ox = b[3] & 0x01ff;
        const int oy = 256 - (b[2] & 0x01ff);
        int zoomx = (b[3] >> 10) & 0x3f;
        zoomx = 0x10000 / 128 * (128 - zoomx);
        int zoomy = (b[2] >> 10) & 0x3f;
        zoomy = 128 - zoomy_table[zoomy];
        for (int i = 0; i < 3; i++)
            if (h <= (1 << i))
                zoomy = (zoomy + 1) / 2;
        zoomy *= 8 / h;
        zoomy = 0x10000 / 128 * zoomy;
        /* the screen lines the sprite covers (bit 3 of the control, flip
         * screen, is not emulated) */
        const int top = oy, bot = oy + ((zoomy * h + (1 << 11)) >> 12);
        if (bot <= TM_FIRST_LINE || top >= TM_FIRST_LINE + TM_H)
            continue;
        spr_t *t = &spr[nspr++];
        t->ox = (int16_t)ox;
        t->oy = (int16_t)oy;
        t->top = (int16_t)top;
        t->bot = (int16_t)bot;
        t->zoomx = zoomx;
        t->zoomy = zoomy;
        t->code = (uint16_t)((uint32_t)code % nsprites);
        t->pal = (uint16_t)(color * 16);
        t->w = (uint8_t)w;
        t->h = (uint8_t)h;
        t->flipx = (uint8_t)((b[3] >> 9) & 1);
        t->flipy = (uint8_t)((b[2] >> 9) & 1);
        t->shadow = (uint8_t)shadow;
    }
}

void TM_HOT(tm_render_begin)(void)
{
    if (m.set < 0)
        return;
    if (m.palette_dirty)
        rebuild_palette();
    build_tile_attrs();
    build_sprites();
    m.stats.sprites_drawn = (uint32_t)nspr;
}

/* the 8 pixels of a row the other way round */
static inline uint32_t flip_row(uint32_t px)
{
    px = __builtin_bswap32(px);
    return ((px >> 4) & 0x0f0f0f0fu) | ((px & 0x0f0f0f0fu) << 4);
}

/* One row of a layer: screen line sy, to dst[0..TM_W-1]. Layer 0 is the
 * fixed one, 1 and 2 are A and B. */
static void TM_HOT(layer_row)(int layer, uint16_t *dst, int sy, int opaque)
{
    const uint16_t *map = &m.k52[layer == 0 ? K52_F : layer == 1 ? K52_A : K52_B];
    const uint32_t *gfx = (const uint32_t *)m.part[TM_P_TILES];
    const uint32_t tmask = m.part_size[TM_P_TILES] / 32 - 1;
    const tattr_t *ta = tattr[layer];
    int xs, colsh;
    const uint8_t *ys;
    if (layer == 0)
    {
        xs = 96;
        colsh = 0;
        ys = zero_ys;
    }
    else
    {
        const tm_scroll_t *s = &m.scroll[layer - 1];
        const int x = s->xs[sy & 0xff];
        xs = x + 90;
        colsh = x >> 3;
        ys = s->ys;
    }
    int tx = xs & 511;
    int x = 0;
    while (x < TM_W)
    {
        const int c = tx >> 3, px0 = tx & 7;
        int n = 8 - px0;
        if (n > TM_W - x)
            n = TM_W - x;
        const int ty = (sy + ys[(c - colsh) & 63]) & 255;
        const uint16_t a = map[(ty >> 3) * 64 + c];
        const tattr_t *t = &ta[a >> 8];
        const uint32_t code = ((uint32_t)(a & 0xff) | t->code_hi) & tmask;
        const int r = (t->flip & 2) ? 7 - (ty & 7) : (ty & 7);
        uint32_t px = gfx[code * 8 + r];
        if (t->flip & 1)
            px = flip_row(px);
        px >>= 4 * px0;
        const uint16_t *pal = pal16 + t->pal;
        uint16_t *d = dst + x;
        if (opaque)
        {
            for (int k = 0; k < n; k++, px >>= 4)
                d[k] = pal[px & 15];
        }
        else if (px)
        {
            for (int k = 0; k < n; k++, px >>= 4)
                if (px & 15)
                    d[k] = pal[px & 15];
        }
        x += n;
        tx = (tx + n) & 511;
    }
}

static inline uint16_t TM_HOT(darken)(uint16_t d)
{
    if (d & 0x8000)
        return d;
    return (uint16_t)(0x8000 | (shade[(d >> 10) & 31] << 10) | (shade[(d >> 5) & 31] << 5) | shade[d & 31]);
}

/* One cell of 16x16 of a sprite at (destx, desty) on the screen, zoomed to
 * zw x zh: its rows within screen lines [ya, yb). MAME's drawgfxzoom_core:
 * the source steps are 16.16, the first pixel of a row or column the one at
 * 0 (flipped: at the last step). */
static void TM_HOT(draw_cell)(uint16_t *fb, int stride, int y0, const spr_t *t, uint32_t code, int destx, int desty,
                              int zw, int zh, int flipx, int flipy, int ya, int yb)
{
    const uint32_t *tile = (const uint32_t *)(m.part[TM_P_SPRITES] + code * 128);
    const uint16_t *pal = pal16 + t->pal;
    const int32_t dx = (16 << 16) / zw, dy = (16 << 16) / zh;
    int xa = destx < 0 ? 0 : destx;
    int xb = destx + zw > TM_W ? TM_W : destx + zw;
    if (xa >= xb)
        return;
    const int ylo = desty > ya ? desty : ya;
    const int yhi = desty + zh < yb ? desty + zh : yb;
    for (int y = ylo; y < yhi; y++)
    {
        const int iy = y - desty;
        const int srow = (flipy ? (zh - 1 - iy) * dy : iy * dy) >> 16;
        const uint32_t w0 = tile[srow * 2], w1 = tile[srow * 2 + 1];
        if (!(w0 | w1))
            continue;
        uint16_t *d = fb + (y - TM_FIRST_LINE - y0) * stride;
        if (zw == 16)
        {
            /* unzoomed: the 16 pixels as they are, or the other way round */
            uint32_t a = w0, b = w1;
            if (flipx)
            {
                a = flip_row(w1);
                b = flip_row(w0);
            }
            for (int x = xa; x < xb; x++)
            {
                const int k = x - destx;
                const int pen = (int)((k < 8 ? a >> (4 * k) : b >> (4 * (k - 8))) & 15);
                if (!pen)
                    continue;
                if (pen == 15 && t->shadow)
                    d[x] = darken(d[x]);
                else
                    d[x] = pal[pen];
            }
        }
        else
        {
            for (int x = xa; x < xb; x++)
            {
                const int ix = x - destx;
                const int scol = (flipx ? (zw - 1 - ix) * dx : ix * dx) >> 16;
                const int pen = (int)(((scol < 8 ? w0 >> (4 * scol) : w1 >> (4 * (scol - 8)))) & 15);
                if (!pen)
                    continue;
                if (pen == 15 && t->shadow)
                    d[x] = darken(d[x]);
                else
                    d[x] = pal[pen];
            }
        }
    }
}

/* The sprites' rows of screen lines [ya, yb). */
static void TM_HOT(draw_sprites)(uint16_t *fb, int stride, int y0, int ya, int yb)
{
    for (int i = 0; i < nspr; i++)
    {
        const spr_t *t = &spr[i];
        if (t->bot <= ya || t->top >= yb)
            continue;
        for (int y = 0; y < t->h; y++)
        {
            const int sy = t->oy + ((t->zoomy * y + (1 << 11)) >> 12);
            const int zh = (t->oy + ((t->zoomy * (y + 1) + (1 << 11)) >> 12)) - sy;
            if (zh < 1 || sy >= yb || sy + zh <= ya)
                continue;
            const int cy = t->flipy ? yoffset[t->h - 1 - y] : yoffset[y];
            for (int x = 0; x < t->w; x++)
            {
                const int sx = t->ox + ((t->zoomx * x + (1 << 11)) >> 12);
                const int zw = (t->ox + ((t->zoomx * (x + 1) + (1 << 11)) >> 12)) - sx;
                if (zw < 1)
                    continue;
                const int destx = (sx & 0x1ff) - 96;
                if (destx >= TM_W || destx + zw <= 0)
                    continue;
                const int cx = t->flipx ? xoffset[t->w - 1 - x] : xoffset[x];
                draw_cell(fb, stride, y0, t, (uint32_t)(t->code + cx + cy), destx, sy, zw, zh, t->flipx, t->flipy, ya,
                          yb);
            }
        }
    }
}

void TM_HOT(tm_render_rows)(uint16_t *fb, int stride, int y0, int y1)
{
    if (m.set < 0)
        return;
    if (y1 > TM_H)
        y1 = TM_H;
    if (y0 >= y1)
        return;
    TM_PROF_START(t0);
    int spr_first = m.priority & 1;
    const int vm = tm_video_mask;
    for (int y = y0; y < y1; y++)
    {
        if (vm & 4)
            layer_row(2, fb + (y - y0) * stride, y + TM_FIRST_LINE, 1);
        else
            for (int x = 0; x < TM_W; x++)
                fb[(y - y0) * stride + x] = 0;
    }
    if (!(vm & 8))
        spr_first = 2;
    if (spr_first == 1)
    {
        TM_PROF_START(t1);
        draw_sprites(fb, stride, y0, y0 + TM_FIRST_LINE, y1 + TM_FIRST_LINE);
        TM_PROF_ADD(6, t1);
    }
    if (vm & 2)
        for (int y = y0; y < y1; y++)
            layer_row(1, fb + (y - y0) * stride, y + TM_FIRST_LINE, 0);
    if (spr_first == 0)
    {
        TM_PROF_START(t1);
        draw_sprites(fb, stride, y0, y0 + TM_FIRST_LINE, y1 + TM_FIRST_LINE);
        TM_PROF_ADD(6, t1);
    }
    for (int y = y0; y < y1; y++)
    {
        uint16_t *d = fb + (y - y0) * stride;
        if (vm & 1)
            layer_row(0, d, y + TM_FIRST_LINE, 0);
        if (!m.is_tmnt)
        {
            /* M.I.A.'s picture is 304 pixels wide (MAME's visible area) */
            for (int x = 0; x < 8; x++)
                d[x] = d[TM_W - 8 + x] = 0;
        }
    }
    TM_PROF_ADD(4, t0);
}
