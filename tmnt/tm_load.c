/*
 * Loading a set: the ROM files into their regions, then the parts the
 * machine runs from, after MAME's konami/tmnt.cpp (license BSD-3-Clause,
 * Nicola Salmoria): init_tmnt, init_mia, chunky_to_planar and
 * tmnt_decode_sample, and the K052109's and K051960's graphics layouts.
 *
 *   - The 68000's program: a byte from each of two files in turn
 *     (ROM_LOAD16_BYTE), made 16-bit words in the host's byte order.
 *   - The graphics: 32-bit words, 16 bits from each of two files
 *     (ROM_LOAD32_WORD) or 8 from each of four (ROM_LOAD32_BYTE), the first
 *     file in the low bytes. Each word is 8 pixels of 4 bits, packed, the
 *     leftmost in the top nibble: MAME's chunky_to_planar and the chips'
 *     layout (planes 24, 16, 8, 0) undo each other to that. The core keeps
 *     the leftmost pixel in the low nibble, so the nibbles of each word are
 *     reversed. A tile of 8x8 is 8 such words, a row each. A sprite of
 *     16x16 is 32: rows 0-7 of its left half, rows 0-7 of its right half,
 *     then rows 8-15 of each; the core keeps it a row at a time, the left
 *     half first.
 *   - The sprite ROMs' address lines are wired out of order, differently for
 *     each size of sprite (TMNT: the PROM 963a30 tells which, per 2 KB of
 *     the ROM; M.I.A.: a fixed order). MAME moves the 32-bit words back
 *     within each 4 KB; so does this loader, 4 KB at a time.
 *   - TMNT's title theme: 16-bit words of Yamaha floating point, made 16-bit
 *     samples (ymfm's decode_fp, license BSD-3-Clause, Aaron Giles).
 *
 * The lanes of the graphics are put together in place: the first lane is
 * loaded into the end of the part, the others into memory of their own, and
 * the words are made from the start, which never overtakes what is still to
 * be read. The same for the program's even bytes. That keeps the loader's
 * peak at about 1.4 times what the machine keeps (5.7 MB for TMNT).
 */
#include "tm_internal.h"

#include <stdlib.h>

typedef struct
{
    const tm_set_info_t *s;
    uint8_t *region[TM_R_COUNT];
    uint8_t own[TM_R_COUNT]; /* the region is memory of its own (freed after) */
} load_ctx_t;

static uint8_t *dest(void *arg, int i)
{
    load_ctx_t *c = (load_ctx_t *)arg;
    const tm_romfile_t *f = &c->s->files[i];
    if (!c->region[f->region])
        return NULL;
    return c->region[f->region] + f->offset;
}

/* the 8 pixels of a word the other way round */
static inline uint32_t rev_nibbles(uint32_t px)
{
    px = __builtin_bswap32(px);
    return ((px >> 4) & 0x0f0f0f0fu) | ((px & 0x0f0f0f0fu) << 4);
}

/* The lanes (nl of them, n bytes each; lane 0 already at out + (nl-1)*n)
 * put together into 32-bit words at out, in place. */
static void join_lanes(uint8_t *out, const uint8_t *const *lane, int nl, uint32_t n)
{
    const int w = 4 / nl;
    const uint32_t words = n / (uint32_t)w;
    for (uint32_t i = 0; i < words; i++)
    {
        uint8_t b[4];
        for (int l = 0; l < nl; l++)
            for (int k = 0; k < w; k++)
                b[l * w + k] = lane[l][i * (uint32_t)w + (uint32_t)k];
        for (int k = 0; k < 4; k++)
            out[4 * i + (uint32_t)k] = b[k];
    }
}

/* TMNT's sprite address lines: MAME's init_tmnt, for word A of the ROM, the
 * word it comes from */
static uint32_t tmnt_src(uint32_t A, const uint8_t *prom)
{
    static const uint8_t bit_pick_table[10][8] = {
        /* 0(1x1) 1(2x1) 2(1x2) 3(2x2) 4(4x2) 5(2x4) 6(4x4) 7(8x8) */
        {3, 3, 3, 3, 3, 3, 3, 3}, /* CA3 */
        {0, 0, 5, 5, 5, 5, 5, 5}, /* OA1 */
        {1, 1, 0, 0, 0, 7, 7, 7}, /* OA2 */
        {2, 2, 1, 1, 1, 0, 0, 9}, /* OA3 */
        {4, 4, 2, 2, 2, 1, 1, 0}, /* OA4 */
        {5, 6, 4, 4, 4, 2, 2, 1}, /* OA5 */
        {6, 5, 6, 6, 6, 4, 4, 2}, /* OA6 */
        {7, 7, 7, 7, 8, 6, 6, 4}, /* OA7 */
        {8, 8, 8, 8, 7, 8, 8, 6}, /* OA8 */
        {9, 9, 9, 9, 9, 9, 9, 8}  /* OA9 */
    };
    const int entry = prom[(A & 0x7f800) >> 11] & 7;
    uint32_t B = A & 0x7fc00;
    for (int i = 0; i < 10; i++)
        B |= ((A >> bit_pick_table[i][entry]) & 1) << i;
    return B;
}

/* M.I.A.'s: MAME's init_mia */
static uint32_t mia_src(uint32_t A)
{
    uint32_t B = A & 0x3ff00;
#define BIT(n) ((A >> (n)) & 1)
    if ((A & 0x3c000) == 0x3c000)
        B |= (BIT(7) << 7) | (BIT(6) << 6) | (BIT(4) << 5) | (BIT(2) << 4) | (BIT(1) << 3) | (BIT(0) << 2) |
             (BIT(5) << 1) | BIT(3);
    else
        B |= (BIT(6) << 7) | (BIT(4) << 6) | (BIT(2) << 5) | (BIT(1) << 4) | (BIT(0) << 3) | (BIT(7) << 2) |
             (BIT(5) << 1) | BIT(3);
#undef BIT
    return B;
}

/* The sprites, joined into 32-bit words, to the core's form: their words put
 * back in place (4 KB at a time, through tmp), their rows in order and their
 * pixels the other way round. words[0] is word `first` of the part (a
 * multiple of 1024: the flash store converts a window at a time). */
static void convert_sprites(uint32_t *words, uint32_t nwords, uint32_t first, int is_tmnt, const uint8_t *prom,
                            uint32_t *tmp)
{
    for (uint32_t block = 0; block < nwords; block += 1024)
    {
        for (int k = 0; k < 1024; k++)
            tmp[k] = words[block + (uint32_t)k];
        for (int s = 0; s < 32; s++)
        {
            const uint32_t base = block + (uint32_t)s * 32;
            for (int r = 0; r < 16; r++)
                for (int h = 0; h < 2; h++)
                {
                    const uint32_t A = first + base + (uint32_t)((r < 8 ? r : r + 8) + 8 * h);
                    const uint32_t B = is_tmnt ? tmnt_src(A, prom) : mia_src(A);
                    words[base + (uint32_t)(2 * r + h)] = rev_nibbles(tmp[B - first - block]);
                }
        }
    }
}

/* ymfm's decode_fp: 13 bits of Yamaha floating point, 3 of exponent */
static inline int16_t decode_fp(int value)
{
    value ^= 0x1e00;
    return (int16_t)((int16_t)(uint16_t)(value << 6) >> ((value >> 10) & 7));
}

tm_files_t tm_load(tm_set_id_t set, int v, const tm_io_t *io, const char *dir, void *(*alloc)(uint32_t),
                   void (*free_fn)(void *), const uint8_t **parts, uint32_t *part_sizes)
{
    const tm_set_info_t *s = &tm_sets[set];
    load_ctx_t c;
    memset(&c, 0, sizeof(c));
    c.s = s;
    uint8_t *out[TM_P_COUNT];
    uint32_t out_size[TM_P_COUNT];
    for (int p = 0; p < TM_P_COUNT; p++)
    {
        out[p] = NULL;
        out_size[p] = 0;
        parts[p] = NULL;
        part_sizes[p] = 0;
    }
    uint32_t *tmp = NULL;

    /* the parts, and the regions that are parts of them */
    const uint32_t tiles_lane = s->region_size[TM_R_TILES_A];
    const int tiles_nl = s->region_size[TM_R_TILES_C] ? 4 : 2;
    const uint32_t sprites_lane = s->region_size[TM_R_SPRITES_A];
    const uint32_t main_half = s->region_size[TM_R_MAIN_EVEN];
    out_size[TM_P_MAIN] = 2 * main_half;
    out_size[TM_P_SOUND] = s->region_size[TM_R_SOUND];
    out_size[TM_P_TILES] = (uint32_t)tiles_nl * tiles_lane;
    out_size[TM_P_SPRITES] = 2 * sprites_lane;
    out_size[TM_P_K007232] = s->region_size[TM_R_K007232];
    out_size[TM_P_UPD] = s->region_size[TM_R_UPD];
    out_size[TM_P_TITLE] = s->region_size[TM_R_TITLE];
    for (int p = 0; p < TM_P_COUNT; p++)
    {
        if (!out_size[p])
            continue;
        out[p] = (uint8_t *)alloc(out_size[p]);
        if (!out[p])
            goto fail;
        memset(out[p], 0, out_size[p]);
    }
    c.region[TM_R_MAIN_EVEN] = out[TM_P_MAIN] + main_half;
    c.region[TM_R_SOUND] = out[TM_P_SOUND];
    c.region[TM_R_TILES_A] = out[TM_P_TILES] + (uint32_t)(tiles_nl - 1) * tiles_lane;
    c.region[TM_R_SPRITES_A] = out[TM_P_SPRITES] + sprites_lane;
    c.region[TM_R_K007232] = out[TM_P_K007232];
    c.region[TM_R_UPD] = out[TM_P_UPD];
    c.region[TM_R_TITLE] = out[TM_P_TITLE];
    static const uint8_t own[] = {TM_R_MAIN_ODD, TM_R_TILES_B, TM_R_TILES_C, TM_R_TILES_D, TM_R_SPRITES_B,
                                  TM_R_PROMS};
    for (unsigned k = 0; k < sizeof(own); k++)
    {
        const int r = own[k];
        if (!s->region_size[r])
            continue;
        c.region[r] = (uint8_t *)alloc(s->region_size[r]);
        if (!c.region[r])
            goto fail;
        c.own[r] = 1;
        memset(c.region[r], 0, s->region_size[r]);
    }

    const tm_files_t want = tm_variant_files(set, v);
    const tm_files_t got = tm_load_files(set, want, io, dir, dest, &c);
    if (got != want)
    {
        for (int r = 0; r < TM_R_COUNT; r++)
            if (c.own[r])
                free_fn(c.region[r]);
        for (int p = 0; p < TM_P_COUNT; p++)
            if (out[p])
                free_fn(out[p]);
        return got;
    }

    /* the 68000's program: word k is (even[k] << 8) | odd[k] */
    {
        uint16_t *words = (uint16_t *)out[TM_P_MAIN];
        const uint8_t *even = c.region[TM_R_MAIN_EVEN], *odd = c.region[TM_R_MAIN_ODD];
        for (uint32_t k = 0; k < main_half; k++)
        {
            const uint16_t w = (uint16_t)((even[k] << 8) | odd[k]);
            words[k] = w;
        }
    }

    /* the tiles */
    {
        const uint8_t *lanes[4] = {c.region[TM_R_TILES_A], c.region[TM_R_TILES_B], c.region[TM_R_TILES_C],
                                   c.region[TM_R_TILES_D]};
        join_lanes(out[TM_P_TILES], lanes, tiles_nl, tiles_lane);
        /* (the host and the board are little-endian: a word is the four
         * bytes as MAME reads them) */
        uint32_t *w = (uint32_t *)out[TM_P_TILES];
        for (uint32_t i = 0; i < out_size[TM_P_TILES] / 4; i++)
            w[i] = rev_nibbles(w[i]);
    }

    /* the sprites */
    {
        const uint8_t *lanes[2] = {c.region[TM_R_SPRITES_A], c.region[TM_R_SPRITES_B]};
        join_lanes(out[TM_P_SPRITES], lanes, 2, sprites_lane);
        uint32_t *w = (uint32_t *)out[TM_P_SPRITES];
        tmp = (uint32_t *)alloc(4096);
        if (!tmp)
            goto fail;
        convert_sprites(w, out_size[TM_P_SPRITES] / 4, 0, set == TM_SET_TMNT, c.region[TM_R_PROMS], tmp);
        free_fn(tmp);
        tmp = NULL;
    }

    /* the title theme */
    if (out[TM_P_TITLE])
    {
        uint8_t *b = out[TM_P_TITLE];
        int16_t *smp = (int16_t *)b;
        for (uint32_t i = 0; i < out_size[TM_P_TITLE] / 2; i++)
        {
            const int val = b[2 * i] | (b[2 * i + 1] << 8);
            smp[i] = decode_fp(val >> 3);
        }
    }

    for (int r = 0; r < TM_R_COUNT; r++)
        if (c.own[r])
        {
            free_fn(c.region[r]);
            c.own[r] = 0;
        }
    for (int p = 0; p < TM_P_COUNT; p++)
    {
        parts[p] = out[p];
        part_sizes[p] = out_size[p];
    }
    return got;

fail:
    if (tmp)
        free_fn(tmp);
    for (int r = 0; r < TM_R_COUNT; r++)
        if (c.own[r])
            free_fn(c.region[r]);
    for (int p = 0; p < TM_P_COUNT; p++)
        if (out[p])
            free_fn(out[p]);
    for (int p = 0; p < TM_P_COUNT; p++)
    {
        parts[p] = NULL;
        part_sizes[p] = 0;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * A window of a part at a time (the flash store, pico_shared's
 * flashstore_core.h), the same bytes as tm_load's: the regions are zero where
 * no file is; the program's word k is (even[k] << 8) | odd[k]; a window of
 * tiles or sprites takes each lane's slice straight to its bytes of the
 * words (as join_lanes: 4 / lanes bytes of each word); the sprites' words are
 * put back in place within each 4 KB, through the PROM (TMNT) and a 4 KB
 * buffer (both in `extra`, see tm_extra_bytes), so their windows are whole
 * 4 KB blocks; the title theme's samples are decoded in place.
 * ------------------------------------------------------------------------ */
void tm_part_sizes(tm_set_id_t set, int v, uint32_t *sizes)
{
    (void)v;
    const tm_set_info_t *s = &tm_sets[set];
    for (int p = 0; p < TM_P_COUNT; p++)
        sizes[p] = 0;
    sizes[TM_P_MAIN] = 2 * s->region_size[TM_R_MAIN_EVEN];
    sizes[TM_P_SOUND] = s->region_size[TM_R_SOUND];
    sizes[TM_P_TILES] = (s->region_size[TM_R_TILES_C] ? 4u : 2u) * s->region_size[TM_R_TILES_A];
    sizes[TM_P_SPRITES] = 2 * s->region_size[TM_R_SPRITES_A];
    sizes[TM_P_K007232] = s->region_size[TM_R_K007232];
    sizes[TM_P_UPD] = s->region_size[TM_R_UPD];
    sizes[TM_P_TITLE] = s->region_size[TM_R_TITLE];
}

typedef struct
{
    const tm_set_info_t *s;
    tm_files_t want;
} files_ctx_t;

/* file i: its region (the key), in one run from its offset */
static int file_runs(void *ctx, int i, uint32_t *size, uint32_t *crc, fs_run_t *runs)
{
    const files_ctx_t *c = (const files_ctx_t *)ctx;
    if (!(c->want >> i & 1))
        return 0;
    const tm_romfile_t *f = &c->s->files[i];
    *size = f->size;
    *crc = f->crc;
    runs[0] = (fs_run_t){f->region, 0, f->size, f->offset};
    return 1;
}

static int window_fill(fs_window_t *w, tm_set_id_t set, int v, const fs_reader_t *rd, const fs_locs_t *locs,
                       fs_stream_t *st)
{
    files_ctx_t c = {&tm_sets[set], tm_variant_files(set, v)};
    w->file = file_runs;
    w->ctx = &c;
    w->nfiles = tm_sets[set].nfiles;
    return fs_window_fill(w, rd, locs, st);
}

uint32_t tm_prom_bytes(tm_set_id_t set)
{
    return tm_sets[set].region_size[TM_R_PROMS];
}

/* extra: the PROM, then the sprites' 4 KB buffer (on a 4-byte boundary) */
static uint32_t prom_space(tm_set_id_t set)
{
    return (tm_prom_bytes(set) + 3) & ~3u;
}

uint32_t tm_extra_bytes(tm_set_id_t set)
{
    return prom_space(set) + 4096;
}

int tm_load_prom(tm_set_id_t set, int v, const fs_reader_t *rd, const fs_locs_t *locs, fs_stream_t *st,
                 uint8_t *prom)
{
    const uint32_t n = tm_prom_bytes(set);
    if (!n)
        return 1;
    memset(prom, 0, n);
    fs_window_t w;
    memset(&w, 0, sizeof(w));
    w.want[0] = (fs_want_t){TM_R_PROMS, 0, n, prom, 1, 0};
    w.nwant = 1;
    return window_fill(&w, set, v, rd, locs, st);
}

int tm_load_window(tm_set_id_t set, int v, const fs_reader_t *rd, const fs_locs_t *locs, fs_stream_t *st,
                   const uint8_t *extra, int part, uint32_t ofs, uint32_t size, uint8_t *buf)
{
    const tm_set_info_t *s = &tm_sets[set];
    uint32_t sizes[TM_P_COUNT];
    tm_part_sizes(set, v, sizes);
    if (part < 0 || part >= TM_P_COUNT || !size || ofs + size > sizes[part])
        return 0;
    fs_window_t w;
    memset(&w, 0, sizeof(w));
    int nl = 0;
    switch (part)
    {
    case TM_P_MAIN:
        if ((ofs | size) & 1)
            return 0;
        memset(buf, 0, size);
        w.want[0] = (fs_want_t){TM_R_MAIN_EVEN, ofs / 2, (ofs + size) / 2, buf + 1, 2, 0};
        w.want[1] = (fs_want_t){TM_R_MAIN_ODD, ofs / 2, (ofs + size) / 2, buf, 2, 0};
        w.nwant = 2;
        break;
    case TM_P_SOUND:
    case TM_P_K007232:
    case TM_P_UPD:
    case TM_P_TITLE:
    {
        const int r = part == TM_P_SOUND     ? TM_R_SOUND
                      : part == TM_P_K007232 ? TM_R_K007232
                      : part == TM_P_UPD     ? TM_R_UPD
                                             : TM_R_TITLE;
        if (part == TM_P_TITLE && ((ofs | size) & 1))
            return 0;
        memset(buf, 0, size);
        w.want[0] = (fs_want_t){r, ofs, ofs + size, buf, 1, 0};
        w.nwant = 1;
        break;
    }
    case TM_P_TILES:
    case TM_P_SPRITES:
    {
        const int sprites = part == TM_P_SPRITES;
        if (sprites ? ((ofs | size) & 4095) : ((ofs | size) & 3))
            return 0;
        nl = sprites ? 2 : (s->region_size[TM_R_TILES_C] ? 4 : 2);
        const uint32_t g = 4 / (uint32_t)nl;     /* a lane's bytes of a word */
        const uint32_t l0 = ofs / (uint32_t)nl;  /* where the window starts in a lane */
        const uint32_t n = size / (uint32_t)nl; /* a lane's slice */
        static const uint8_t tile_lanes[4] = {TM_R_TILES_A, TM_R_TILES_B, TM_R_TILES_C, TM_R_TILES_D};
        static const uint8_t sprite_lanes[2] = {TM_R_SPRITES_A, TM_R_SPRITES_B};
        memset(buf, 0, size);
        for (int l = 0; l < nl; l++)
            w.want[l] = (fs_want_t){sprites ? sprite_lanes[l] : tile_lanes[l], l0, l0 + n, buf + (uint32_t)l * g, 4, g};
        w.nwant = nl;
        break;
    }
    default:
        return 0;
    }
    if (!window_fill(&w, set, v, rd, locs, st))
        return 0;
    if (nl)
    {
        uint32_t *words = (uint32_t *)buf;
        if (part == TM_P_TILES)
            for (uint32_t i = 0; i < size / 4; i++)
                words[i] = rev_nibbles(words[i]);
        else
        {
            if (!extra)
                return 0;
            convert_sprites(words, size / 4, ofs / 4, set == TM_SET_TMNT, extra,
                            (uint32_t *)(extra + prom_space(set)));
        }
    }
    if (part == TM_P_TITLE)
    {
        int16_t *smp = (int16_t *)buf;
        for (uint32_t i = 0; i < size / 2; i++)
        {
            const int val = buf[2 * i] | (buf[2 * i + 1] << 8);
            smp[i] = decode_fp(val >> 3);
        }
    }
    return 1;
}
