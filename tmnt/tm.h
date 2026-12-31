/*
 * Teenage Mutant Ninja Turtles and M.I.A. - Missing in Action (Konami,
 * 1989), the emulated boards, for the Frens family of RP2350 emulators.
 *
 * Plain C with no Pico dependencies: the same sources build for the board
 * and for the host harness in hosttest/. One set runs at a time.
 *
 * The boards, after MAME's konami/tmnt.cpp (license BSD-3-Clause, Nicola
 * Salmoria) and its devices konami/k052109.cpp and k051960.cpp (Fabio
 * Priuli, Acho A. Tang, R. Belmont), sound/k007232.cpp (Nicola Salmoria,
 * Hiromitsu Shioya) and sound/upd7759.cpp (Juergen Buchmueller, Mike
 * Balfour, Howie Cohen, Olivier Galibert, Aaron Giles), all BSD-3-Clause:
 *   - a 68000 at 8 MHz;
 *   - a K052109/K051962 pair: three 512x256 layers of 8x8 tiles, two of
 *     them scrolling (by the whole layer, per line or per column), the
 *     third fixed, from 1 MB of graphics ROM (M.I.A.: 256 KB);
 *   - a K051960/K051937 pair: 128 sprites of 16x16 to 128x128, zoomed,
 *     with shadows, from 2 MB of graphics ROM (M.I.A.: 1 MB);
 *   - 1024 colours of xBGR555;
 *   - a sound board fed by a latch and an interrupt: a Z80 at 3.58 MHz with
 *     a YM2151 and a K007232 playing 128 KB of samples; TMNT adds a uPD7759
 *     speech chip and the title theme, a 512 KB sample.
 * The raster is 320x224 at 59.18 Hz, horizontal (ROT0).
 *
 * Speed. One frame of the board runs per frame of the display (60 Hz), as in
 * the family's other arcade games: the game runs 1.4% faster than the
 * arcade. The sound chips are rendered at the output rate, so the music keeps
 * its pitch and tempo.
 *
 * Video. The picture is drawn in bands of rows into the canvas of the
 * framework (tm_render_rows), from the machine's RAM as it is, right after a
 * frame (tm_run_frame), which ends at the start of vblank.
 *
 * Sound. The main CPU only ever reaches the sound board through the latch
 * and its interrupt, so the sound board runs a frame after the main CPU,
 * from the frame's list of timestamped writes (tm_sound.c). On the board
 * that is on core1.
 */
#ifndef TM_CORE_H
#define TM_CORE_H

#include <stdint.h>

#include "flashstore_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The picture. */
#define TM_W 320
#define TM_H 224

/* The games. */
typedef enum
{
    TM_SET_TMNT = 0,
    TM_SET_MIA,
    TM_SET_COUNT
} tm_set_id_t;

/* Pixel format of the canvas: RGB555 on HSTX, RGB565 on the host. */
typedef enum
{
    TM_FMT_RGB555 = 0,
    TM_FMT_RGB444,
    TM_FMT_RGB565
} tm_fmt_t;

/* Inputs, active high: a player's in the order of the board's input ports
 * (Konami's KONAMI16_LSB), P1 in bits 0..6, P2 the same in bits 8..14. */
#define TM_IN_LEFT 0x01
#define TM_IN_RIGHT 0x02
#define TM_IN_UP 0x04
#define TM_IN_DOWN 0x08
#define TM_IN_B1 0x10 /* TMNT: attack; M.I.A.: knife */
#define TM_IN_B2 0x20 /* TMNT: jump; M.I.A.: jump */
#define TM_IN_B3 0x40 /* M.I.A.: the weapon picked up */
#define TM_IN_P2(b) ((uint32_t)(b) << 8)
#define TM_IN_START1 0x10000u
#define TM_IN_START2 0x20000u
#define TM_IN_COIN1 0x40000u
#define TM_IN_COIN2 0x80000u
#define TM_IN_SERVICE 0x100000u

/* --- File access, implemented by the board (FatFs) and the host (stdio) --- */

typedef void (*tm_dir_cb)(void *arg, const char *name, uint32_t size, int is_dir);

typedef struct
{
    void *ctx;
    /* Calls cb for every entry of dir; returns 0 when dir cannot be opened. */
    int (*list_dir)(void *ctx, const char *dir, tm_dir_cb cb, void *arg);
    void *(*open)(void *ctx, const char *path);
    uint32_t (*size)(void *ctx, void *file);
    /* Returns the number of bytes read, or -1. */
    int (*read_at)(void *ctx, void *file, uint32_t offset, void *buf, uint32_t len);
    void (*close)(void *ctx, void *file);
    /* The loader's scratch memory, all freed before it returns: the list of a
     * folder's files, a 4 KB read buffer and the inflate state (about 8 KB).
     * NULL for malloc and free. */
    void *(*alloc)(void *ctx, uint32_t size);
    void (*free)(void *ctx, void *p);
    /* Told of each file loaded, by its size: for a progress bar. NULL: nobody. */
    void (*loaded)(void *ctx, uint32_t size);
} tm_io_t;

/* --- The ROM sets ----------------------------------------------------------- */

/* The regions the files are loaded into. MAME loads the 68000's program a
 * byte from each of two files in turn (ROM_LOAD16_BYTE), and the graphics
 * 16 bits (ROM_LOAD32_WORD) or 8 bits (ROM_LOAD32_BYTE) at a time from
 * several: here each such lane of bytes is a region of its own, put
 * together by tm_load. */
typedef enum
{
    TM_R_MAIN_EVEN = 0, /* the 68000's program, the bytes at even addresses */
    TM_R_MAIN_ODD,
    TM_R_SOUND,   /* the Z80's ROM */
    TM_R_TILES_A, /* the K052109's graphics: TMNT 2 lanes of 16 bits, M.I.A. 4 of 8 */
    TM_R_TILES_B,
    TM_R_TILES_C,
    TM_R_TILES_D,
    TM_R_SPRITES_A, /* the K051960's: 2 lanes of 16 bits */
    TM_R_SPRITES_B,
    TM_R_PROMS,   /* TMNT: the sprite address decoder (and the unused priority PROM) */
    TM_R_K007232, /* the K007232's samples */
    TM_R_UPD,     /* TMNT: the uPD7759's */
    TM_R_TITLE,   /* TMNT: the title theme */
    TM_R_COUNT
} tm_region_t;

typedef struct
{
    const char *name; /* MAME's name, for messages */
    uint32_t crc;
    uint32_t size;
    uint8_t region; /* tm_region_t */
    uint8_t skip;   /* 1: contiguous */
    uint32_t offset; /* in the region */
    /* 0: every variant of the set needs the file; else the variants (bit v)
     * whose own file it is */
    uint16_t variants;
} tm_romfile_t;

#define TM_MAX_VARIANTS 16

/* The DIP switches, as rows of a menu. */
typedef enum
{
    TM_DIP_DSW1 = 0,
    TM_DIP_DSW2,
    TM_DIP_DSW3,
    TM_DIP_PORTS
} tm_dip_port_t;

typedef struct
{
    const char *label;        /* "Lives" */
    const char *help;         /* at most 40 characters */
    uint8_t port;             /* tm_dip_port_t */
    uint8_t mask;             /* its bits in that port */
    uint8_t count;            /* its choices */
    const char *const *names; /* what each choice is shown as */
    const uint8_t *values;    /* the bits of each choice */
} tm_dip_t;

typedef struct
{
    const char *title;   /* "Teenage Mutant Ninja Turtles" */
    const char *folder;  /* below /roms/arcade: "TMNT" */
    const char *mameset; /* "tmnt": the zip the set is usually found in */
    /* The variants in order of preference: MAME's set names ("tmntu"), and
     * what is shown for each ("US 4 Players, version R"). */
    const char *variant_set[TM_MAX_VARIANTS];
    const char *variant_name[TM_MAX_VARIANTS];
    uint8_t nvariants;
    const tm_romfile_t *files;
    uint8_t nfiles;
    uint32_t region_size[TM_R_COUNT];
    uint8_t dsw[TM_DIP_PORTS]; /* MAME's defaults */
} tm_set_info_t;

extern const tm_set_info_t tm_sets[TM_SET_COUNT];

/* The title of a variant: "Teenage Mutant Hero Turtles" for the British
 * versions. */
const char *tm_variant_title(tm_set_id_t set, int variant);

/* Whether a variant is one of the four-player cabinets: a coin slot per
 * player and no start buttons, a coin starts its player. */
int tm_variant_4p(tm_set_id_t set, int variant);

/* The switches a menu offers for a variant, and how many. */
const tm_dip_t *tm_variant_dips(tm_set_id_t set, int variant, int *count);

/* The ports (TM_DIP_PORTS bytes) a variant starts with: MAME's defaults. */
void tm_dip_defaults(tm_set_id_t set, int variant, uint8_t *ports);

/* The choice these ports hold for a switch, or -1 if they hold none of them. */
int tm_dip_choice(const tm_dip_t *d, const uint8_t *ports);

/* Puts a choice of a switch into the ports. */
void tm_dip_select(const tm_dip_t *d, uint8_t *ports, int choice);

/* A mask of a set's files: bit i = files[i]. */
typedef uint64_t tm_files_t;

/* The files of the set's variant v. */
tm_files_t tm_variant_files(tm_set_id_t set, int v);

/* The first variant (in order of preference) whose files are all in found, or
 * -1. */
int tm_variant_found(tm_set_id_t set, tm_files_t found);

/* The variant closest to complete: for listing the missing files. */
int tm_variant_nearest(tm_set_id_t set, tm_files_t found);

/* The mask of the set's files present in dir (and dir/<mameset>, and
 * dir/<variant set> for an unzipped merged set), from the zip directories and
 * the CRCs of loose files, without loading anything. */
tm_files_t tm_probe(tm_set_id_t set, const tm_io_t *io, const char *dir);

/* The ROM loader: loads the files in `want` from dir, each to dest(arg, i)
 * (i = its index in the set's files), which may return NULL to skip one.
 * Returns the mask of the wanted files found. */
tm_files_t tm_load_files(tm_set_id_t set, tm_files_t want, const tm_io_t *io, const char *dir,
                         uint8_t *(*dest)(void *arg, int i), void *arg);

/* --- The machine's data ---------------------------------------------------
 * What the machine runs from, built from the ROMs in memory from alloc (PSRAM
 * on the board): the 68000's program as 16-bit words in the host's byte
 * order, the Z80's program and the samples as they are, the graphics as
 * 4-bit pixels (two a byte, the left one in the low nibble). */
typedef enum
{
    TM_P_MAIN = 0, /* TMNT 384 KB, M.I.A. 256 KB */
    TM_P_SOUND,    /* 32 KB */
    TM_P_TILES,    /* tiles of 8x8, 32 bytes each */
    TM_P_SPRITES,  /* sprites of 16x16, 128 bytes each */
    TM_P_K007232,  /* 128 KB */
    TM_P_UPD,      /* TMNT: 128 KB */
    TM_P_TITLE,    /* TMNT: 512 KB, 16-bit words of Yamaha floating point */
    TM_P_COUNT
} tm_part_t;

/* Loads the set's variant v from dir into memory from alloc (about 4.2 MB for
 * TMNT, 1.6 MB for M.I.A., plus the largest graphics region again while
 * loading). Fills parts[] (and their sizes) and returns the mask of files
 * found; the parts are complete only when the variant's files are all in
 * it. */
tm_files_t tm_load(tm_set_id_t set, int v, const tm_io_t *io, const char *dir, void *(*alloc)(uint32_t),
                   void (*free_fn)(void *), const uint8_t **parts, uint32_t *part_sizes);

/* --- The flash store (boards without PSRAM; pico_shared's flashstore_core.h)
 * Finds the files in `want` as tm_probe does and notes in locs where each is,
 * so that the store can stream them again without a scan of the folders.
 * Returns the mask of the wanted files found. */
tm_files_t tm_locate(tm_set_id_t set, tm_files_t want, const tm_io_t *io, const char *dir, fs_locs_t *locs);

/* The sprites' PROM (TMNT; 0 bytes for M.I.A.), read before the sprites'
 * windows (tm_load_window's extra). */
uint32_t tm_prom_bytes(tm_set_id_t set);
/* tm_load_window's extra: the PROM and the sprites' 4 KB buffer. */
uint32_t tm_extra_bytes(tm_set_id_t set);
int tm_load_prom(tm_set_id_t set, int v, const fs_reader_t *rd, const fs_locs_t *locs, fs_stream_t *st,
                 uint8_t *prom);

/* Each part's size in the flash store for the variant (0: none there). */
void tm_part_sizes(tm_set_id_t set, int v, uint32_t *sizes);

/* A window of a part, ofs..ofs+size-1, built in buf from the files
 * tm_locate found (rd reads them): the same bytes as tm_load makes.
 * Returns 1 when done. */
int tm_load_window(tm_set_id_t set, int v, const fs_reader_t *rd, const fs_locs_t *locs, fs_stream_t *st,
                   const uint8_t *extra, int part, uint32_t ofs, uint32_t size, uint8_t *buf);

/* The store's description of a version (tm_flash.c): its parts, and how to
 * build them, from dir through io. ctx must stay while s is used. */
typedef struct
{
    tm_set_id_t set;
    int variant;
    const tm_io_t *io;
    const char *dir;
    fs_reader_t rd;
} tm_flash_ctx_t;
void tm_flash_set(fs_set_t *s, tm_flash_ctx_t *ctx, tm_set_id_t set, int v, const tm_io_t *io,
                  const char *dir);

/* --- Life cycle ------------------------------------------------------------ */

/* Once, before anything else. */
void tm_init(tm_fmt_t fmt, int samplerate);

/* The machine's own memory (*bytes of it), for a buffer while no set runs
 * (the flash store's copy). It holds nothing then that is kept: clear it and
 * call tm_init again before a set is started. */
void *tm_idle_memory(uint32_t *bytes);

/* Memory the core keeps for good in SRAM (for the program ROM read most),
 * or NULL when it cannot be had. */
typedef void *(*tm_alloc_fn)(uint32_t size);

/* Starts the machine on the parts (which must stay where they are). Returns
 * 0 when the set is not valid. */
int tm_start(tm_set_id_t set, int variant, const uint8_t *const *parts, const uint32_t *part_sizes,
             tm_alloc_fn fast);

/* The running set, or -1. */
int tm_running(void);

/* Power-on reset. */
void tm_reset(void);

/* The DIP switches (TM_DIP_PORTS bytes), seen the next time the game reads
 * them. tm_start sets the defaults. */
void tm_set_dips(const uint8_t *ports);

/* --- Running ---------------------------------------------------------------
 * A frame is the 68000's tm_run_frame, then the sound board's frame from the
 * latch writes and interrupts it made: tm_sound_frame on the same core, or
 * the same function on another core with the events of tm_take_events. */

/* The 68000's cycles in a frame: 264 lines of 512. */
#define TM_MAIN_PER_FRAME 135168

/* Runs a frame of the 68000 with these inputs (TM_IN_*): from the start of
 * vblank to the start of the next. */
void tm_run_frame(uint32_t inputs);

/* Something the main CPU did to the sound board, at its cycle in the frame. */
typedef struct
{
    uint32_t cycle;
    uint8_t kind; /* TM_EV_* */
    uint8_t value;
} tm_event_t;

#define TM_EV_LATCH 0 /* the sound latch written */
#define TM_EV_IRQ 1   /* the sound CPU's interrupt (held until taken) */
#define TM_MAX_EVENTS 64

/* The events of the frame just run; they stay valid until the next
 * tm_run_frame. */
int tm_take_events(const tm_event_t **events);

/* The sound board: a frame from those events, n stereo samples (left and
 * right interleaved) at the rate given to tm_init. */
void tm_sound_frame(const tm_event_t *events, int nevents, int16_t *audio, int n);

/* The sound board's own reset (with tm_reset when it runs elsewhere). */
void tm_sound_reset(void);

/* --- Video ------------------------------------------------------------------ */

/* Once per frame, before its bands: the sprite list and the colours. */
void tm_render_begin(void);

/* Draws rows y0..y1-1 of the picture; `fb` is the canvas pixel of the
 * picture's (0, y0), `stride` the canvas width in pixels. */
void tm_render_rows(uint16_t *fb, int stride, int y0, int y1);

/* --- Diagnostics ------------------------------------------------------------ */

typedef struct
{
    uint32_t main_pc, sound_pc;
    uint32_t latch_writes;
    uint32_t max_events, events_dropped; /* a frame's events to the sound board */
    uint32_t sprites_drawn; /* last frame: 16x16 cells */
    uint32_t palette_rebuilds;
    uint32_t main_irqs, sound_irqs;
    uint32_t ym_keyons, k007232_starts, upd_starts, title_starts;
    uint32_t m68k_spins, z80_spins; /* polling loops skipped */
} tm_stats_t;

const tm_stats_t *tm_stats(void);

/* The core's SRAM use: the bytes from `fast` at the last tm_start. */
uint32_t tm_fast_bytes(void);

#ifdef __cplusplus
}
#endif

#endif
