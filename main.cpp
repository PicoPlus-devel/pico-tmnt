/*
 * picoTMNT - Teenage Mutant Ninja Turtles and M.I.A. - Missing in Action
 * (Konami, 1989) for RP2350 boards with HSTX video output and PSRAM.
 *
 * Boots the pico_shared framework, finds the ROM sets on the SD card, and
 * runs the board (tmnt/) one frame per display frame. The core has no Pico
 * dependencies and is shared with the host harness in hosttest/; this file
 * wires it to the display, audio and controller drivers and to the settings
 * menu.
 *
 * Like the other arcade games of this family there is no ROM browser:
 *   - menu() is never called; only the settings menu is used (SELECT + START, or SELECT alone
 *     outside a game).
 *   - the games are read from /roms/arcade/TMNT and /roms/arcade/MIA: MAME's
 *     tmnt.zip and mia.zip, merged, or a split clone zip, as a zip or
 *     unzipped. With both on the card a menu at start-up offers them (the
 *     game played last is chosen after 10 seconds); with one, it starts.
 *   - the machine's data (4.2 MB for TMNT, 1.6 MB for M.I.A.) is built in
 *     PSRAM at every start; a board without PSRAM shows a screen saying so.
 *
 * The picture is 320x224, in the middle of the 320x240 canvas.
 *
 * The board runs at 384 MHz, as pico-salamander does: the 68000, the drawing
 * and the controllers on core0; the sound board (the Z80 and its chips) on
 * core1 between the display's interrupts, a frame behind, from the main
 * CPU's writes to it.
 *
 * Built from pico-rastan's main.cpp, with pico-salamander's menu of sets.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "pico/stdlib.h"
#include "pico/rand.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"

#include "ff.h"
#include "tusb.h"

#include "FrensHelpers.h"
// pico-bootLoader attract mode may start this application (bootloader builds only, see
// pico_shared/attract.h), also on a board without PSRAM, where the games run from flash (see
// "The flash store"); a set too large for the board's flash is never picked, and with none
// that fits the application hands back to the loader at once.
FRENS_ATTRACT_DIRS("/roms/arcade/TMNT|/roms/arcade/MIA");
#include "FrensFonts.h"
#include "flashstore.h"
#include "carousel.h"
#include "carousel_art.h"
#include "arcade_ui.h"
#include "gamepad.h"
#include "gpio_gamepad.h"
#include "pwm_audio.h"
#include "menu.h"
#include "menu_settings.h"
#include "nespad.h"
#include "settings.h"
#include "vumeter.h"
#include "wiipad.h"

#include "tm.h"
#include "tm_input.h"

#if !HSTX
#error "picoTMNT needs a board with HSTX video output"
#endif

// 384 MHz at 1.35 V on every board: 8 x 48 MHz, so USB runs from PLL_SYS and
// PLL_USB is the 126 MHz HSTX clock (pico_shared's setClocksAndStartStdio).
// Fixed: the Overclock entry of the settings menu is not offered.
#define TM_CLOCKFREQ_KHZ 384000
#define TM_VOLTAGE VREG_VOLTAGE_1_35

// Must be a power of two (util::RingBuffer asserts it). It holds the audio
// cushion (see pushAudio()) plus a whole frame of 735 samples. The I2S ring of
// pico_shared is given the same size in CMakeLists.txt.
#define AUDIOBUFFERSIZE 2048

// The picture is drawn in bands of DRAW_BAND rows (see presentFrame()), in
// the middle of the canvas.
#define DRAW_BAND 16

#if FRENS_LCD
// HDMI reads a row just after it has been drawn; the SPI LCD (FRENS_LCD) reads
// the framebuffer at any moment, a column at a time. A band drawn straight into
// the framebuffer, layer by layer, would show half drawn there (little blocks
// without the layers in front), so on the LCD a band is drawn here and copied
// into the framebuffer in whole rows.
static uint16_t __attribute__((aligned(4))) bandBuf[DRAW_BAND * TM_W];
#endif
#define PIC_Y ((SCREENHEIGHT - TM_H) / 2)

#define SAMPLERATE 44100
#define SAMPLES_PER_FRAME (SAMPLERATE / 60) // 735

#define ROMROOT "/roms/arcade"
#define SAVEDIR GAMESAVEDIR "/TMNT" // the game chosen last and the DIP switches
#define LASTSET_FILE SAVEDIR "/LASTSET.TXT"

// The carousel never starts a game by itself (0), except in a build for timing
// on the board (CMake TM_FORCE_SET): that one after ten seconds without input.
#ifdef TM_FORCE_SET
#define CHOOSER_TIMEOUT_FRAMES (10 * 60)
#else
#define CHOOSER_TIMEOUT_FRAMES 0
#endif

// 1: print the time spent per part of a frame over the serial console every
// 5 seconds. For measuring a board.
#ifndef TM_FRAME_STATS
#define TM_FRAME_STATS 0
#endif

// Output gains in Q8 (256 = unity). The board's mix peaks at about half of
// full scale; the I2S DAC drives the amplifier or headphones directly and gets
// a quarter, as in pico-galagino.
#ifndef DVI_AUDIO_GAIN_Q8
#define DVI_AUDIO_GAIN_Q8 256
#endif
#ifndef EXT_AUDIO_GAIN_Q8
#define EXT_AUDIO_GAIN_Q8 64
#endif

// SRAM the core keeps for good: the main CPU's most read pages of program ROM
// (see tm_start). A fixed arena, so that its cost shows at link time, and the heap
// the drivers need is never taken.
#ifndef TM_ARENA_SIZE
#define TM_ARENA_SIZE (32 * 1024)
#endif

static int16_t audioBuf[2 * SAMPLES_PER_FRAME]; // stereo, interleaved
static bool audioPending = false;              // a frame's sound is made (or being made), not pushed yet

// The sound board on core1: core1 only feeds the display from DMA interrupts
// and runs a background task in between (pico_shared's
// video_output_set_background_task), so the sound board runs there, a frame
// at a time: core0 runs the main CPU's frame and posts its latch writes and
// interrupts, core1 makes the frame's sound, and core0 pushes it two frames
// later: the sound board takes up to 7 ms of a frame, and core0 must never
// wait for it at the start of a frame, when the display is to be fed.
extern "C" void video_output_set_background_task(void (*task)(void));

// What the board is showing.
enum class State
{
    NoSets,  // no SD card, no complete ROM set, or no PSRAM: what is missing
    Chooser, // both sets are there: which one
    Game,    // a set is running
    Failed,  // a set could not be started: the reason, until a button
};
static State state = State::NoSets;

static bool sdOk = false;
static int available[TM_SET_COUNT]; // per set: the variant that can be played, or -1
// Without PSRAM: a set complete on the card that needs more flash than the
// board has (each version), and what its smallest version needs, in KB. Such
// a set is not offered (pickVariant()).
static bool tooLarge[TM_SET_COUNT];
static uint32_t tooLargeKB[TM_SET_COUNT];
static uint32_t flashRoomKB; // the flash store's room
static int navailable = 0;
static tm_files_t probed[TM_SET_COUNT];
static int running = -1;
static bool showSettings = false;
static uint32_t fps = 0;
static uint64_t lastFrameUs = 0;
static tm_pads_t pads;

// ---------------------------------------------------------------------------
// Settings menu wiring.
//
// Positional, indexed by MenuSettingsIndex - append only, never reorder.
// 1 = shown, 0 = hidden, -1 = never shown. 0 and -1 differ only for Exit, Save/
// Restore state and Reset, which the in-game menu shows unless they are -1.
// C++ designated initializers may not skip members, so every entry up to the
// last one used is listed.
//
// Two tables: with both sets on the card "Quit game" returns to the set menu;
// with one there is nothing to quit to.
// ---------------------------------------------------------------------------
#define TM_VISIBILITY(canQuit, runs)                                                      \
    {                                                                                     \
        [MOPT_EXIT_GAME] = (canQuit) ? 1 : -1, /* back to the set menu */                 \
        [MOPT_RESET_GAME] = (runs) ? 1 : -1,                                              \
        [MOPT_REBOOT_TO_LOADER] = BOOTLOADER_BUILD, /* the bootloader's picker */         \
        [MOPT_SAVE_RESTORE_STATE] = -1,             /* no save states */                  \
        [MOPT_SCREENMODE] = 1,                                                            \
        [MOPT_SCANLINES] = 0, /* covered by the screen modes */                           \
        [MOPT_SCANLINE_TYPE] = 1,                                                         \
        [MOPT_FPS_OVERLAY] = 1,                                                           \
        [MOPT_AUDIO_ENABLE] = 1,                                                          \
        [MOPT_FRAMESKIP] = 0,                                                             \
        [MOPT_DISPLAY_MODE] = ENABLEDVI,                                                  \
        [MOPT_EXTERNAL_AUDIO] = EXT_AUDIO_IS_ENABLED,                                     \
        [MOPT_FONT_COLOR] = 1,                                                            \
        [MOPT_FONT_BACK_COLOR] = 1,                                                       \
        [MOPT_FRUITJAM_VUMETER] = ENABLE_VU_METER,                                        \
        [MOPT_VOLUME_CONTROL] = FRENS_VOLUME_CONTROL,                                     \
        [MOPT_DMG_PALETTE] = 0,            /* Game Boy */                                 \
        [MOPT_BORDER_MODE] = 0,            /* Game Boy */                                 \
        [MOPT_RAPID_FIRE_ON_A] = 0,                                                       \
        [MOPT_RAPID_FIRE_ON_B] = 1,        /* NES B: button 1, attack */                  \
        [MOPT_AUTO_INSERT_FDS_DISK_A] = 0, /* Famicom Disk System */                      \
        [MOPT_AUTO_SWAP_FDS_DISK] = 0,     /* Famicom Disk System */                      \
        [MOPT_FDS_DISK_SWAP] = 0,          /* Famicom Disk System */                      \
        [MOPT_OVERCLOCK] = 0,              /* the clock is fixed (see above) */           \
        [MOPT_FM_AUDIO] = 0,               /* Master System YM2413 */                     \
        [MOPT_ENTER_BOOTSEL_MODE] = 1,                                                    \
        [MOPT_CONTROLLER_TEST] = 1,                                                       \
        [MOPT_RECENT_GAMES] = 0,  /* ROM browser only */                                  \
        [MOPT_USB_DRIVE_MODE] = 0, /* shown regardless: FRENS_FORCE_USB_MSC_IN_SETTINGS */ \
        [MOPT_CASSETTE] = 0,      /* TI-99/4A */                                          \
        [MOPT_DISK] = 0,          /* TI-99/4A */                                          \
        [MOPT_SERIAL_KEYBOARD] = 0, /* TI-99/4A */                                        \
        [MOPT_SPRITE_LIMIT] = 0,  /* NES */                                               \
        [MOPT_MENU_OVERSCAN] = 0, /* shown regardless: listed below the menu colors */    \
        [MOPT_GENESIS_PAD] = 0,   /* Genesis */                                           \
        [MOPT_NES_PALETTE] = 0,   /* NES */                                               \
        [MOPT_BUTTON_LAYOUT] = 1, /* NES or SNES: pads with four face buttons */          \
        [MOPT_TATE_MODE] = 0,     /* the games are horizontal */                          \
        [MOPT_DISABLE_PSRAM] = 2, /* in-game: the only menu there is */                            \
        [MOPT_DATE_TIME] = 0,     /* ROM browser only */                                  \
        [MOPT_TEAR_FREE] = 0,                                                             \
        [MOPT_REBOOT] = 0,        /* shown regardless */                                  \
        [MOPT_BOX_ART] = !(runs), /* pictures in the list of games */                     \
        [MOPT_MENU_TUNE] = 1,     /* no ROM browser that offers it */                     \
    }

static const int8_t visibilityQuit[MOPT_COUNT] = TM_VISIBILITY(1, 1);
static const int8_t visibilityOnly[MOPT_COUNT] = TM_VISIBILITY(0, 1);
static const int8_t visibilityList[MOPT_COUNT] = TM_VISIBILITY(0, 0);

// The 8:7 modes stretch NES pixels; the board's are square-ish, so only the
// 1:1 modes are offered.
const uint8_t g_available_screen_modes_ct[] = {
    0, // SCANLINE_8_7
    0, // NOSCANLINE_8_7
    1, // SCANLINE_1_1
    1, // NOSCANLINE_1_1
};

// ---------------------------------------------------------------------------
// Framebuffer access: a contiguous 16-bit RGB555 buffer of 320x240 pixels.
// ---------------------------------------------------------------------------
static inline uint16_t *fbLine(int line)
{
    return hstx_getlineFromFramebuffer(line);
}

static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
}

// ---------------------------------------------------------------------------
// Text on the framebuffer, for the FPS overlay; the pages and the game list
// are pico_shared's (arcade_ui.h, carousel.h), in the graphical menu's look.
// ---------------------------------------------------------------------------
// col/row in 8x8 cells of the canvas (40x30); col < 0 centres the text.
static void overlayText(int col, int row, const char *s, uint16_t fg, uint16_t bg)
{
    const int cols = SCREENWIDTH / FONT_CHAR_WIDTH;
    const int len = (int)strlen(s);
    if (col < 0)
        col = (len < cols) ? (cols - len) / 2 : 0;
    for (int i = 0; i < len && col + i < cols; i++)
    {
        char c = s[i];
        if (c < FONT_FIRST_ASCII || c >= FONT_FIRST_ASCII + FONT_N_CHARS)
            c = ' ';
        for (int line = 0; line < FONT_CHAR_HEIGHT; line++)
        {
            uint16_t *dst = fbLine(row * FONT_CHAR_HEIGHT + line) + (col + i) * FONT_CHAR_WIDTH;
            // leftmost pixel in the low bit
            char slice = getcharslicefrom8x8font(c, line);
            for (int bit = 0; bit < FONT_CHAR_WIDTH; bit++, slice >>= 1)
                *dst++ = (slice & 1) ? fg : bg;
        }
    }
}

#define PROGRAM "picoTMNT"

static void setDir(int set, char *buf, size_t n)
{
    snprintf(buf, n, ROMROOT "/%s", tm_sets[set].folder);
}

// No SD card, or no complete ROM set: the folders, and what is missing.
static const char NO_SETS_MORE[] = ", with USB drive mode";
static void drawNoSetsScreen()
{
    char buf[48];
    int row = 3;

    ArcadeUi::page(PROGRAM);
    ArcadeUi::settingsLine(NO_SETS_MORE);
    bool anyTooLarge = false;
    for (int s = 0; s < TM_SET_COUNT; s++)
        anyTooLarge |= tooLarge[s];
    if (!sdOk)
    {
        ArcadeUi::text(1, row++, "No SD card found.", MenuGfx::WARN);
    }
    else if (anyTooLarge)
    {
        // without PSRAM: the sets on the card are complete, but too large
        ArcadeUi::text(1, row++, "The games on the card need more", MenuGfx::WARN);
        snprintf(buf, sizeof(buf), "flash than this board has (%lu KB):", (unsigned long)flashRoomKB);
        ArcadeUi::text(1, row++, buf, MenuGfx::WARN);
        row++;
        for (int s = 0; s < TM_SET_COUNT; s++)
            if (tooLarge[s])
            {
                snprintf(buf, sizeof(buf), "%s: %lu KB", tm_sets[s].title, (unsigned long)tooLargeKB[s]);
                ArcadeUi::text(3, row++, buf, MenuGfx::FOLDER);
            }
    }
    else
    {
        ArcadeUi::text(1, row++, "No complete ROM set found.", MenuGfx::WARN);
        row++;
        ArcadeUi::text(1, row++, "Copy MAME's tmnt.zip to", MenuGfx::TEXT);
        ArcadeUi::text(3, row++, ROMROOT "/TMNT", MenuGfx::FOLDER);
        ArcadeUi::text(1, row++, "and mia.zip to", MenuGfx::TEXT);
        ArcadeUi::text(3, row++, ROMROOT "/MIA", MenuGfx::FOLDER);
        ArcadeUi::text(1, row++, "as zips or unzipped.", MenuGfx::TEXT);
        for (int s = 0; s < TM_SET_COUNT && row < 24; s++)
        {
            if (!probed[s])
                continue;
            // a set partly there: what it lacks
            const tm_set_info_t *si = &tm_sets[s];
            const int v = tm_variant_nearest((tm_set_id_t)s, probed[s]);
            const tm_files_t missing = tm_variant_files((tm_set_id_t)s, v) & ~probed[s];
            row++;
            snprintf(buf, sizeof(buf), "%s lacks:", si->folder);
            ArcadeUi::text(1, row++, buf, MenuGfx::TEXT);
            int shown = 0, n = 0;
            for (int i = 0; i < si->nfiles; i++)
            {
                if (!(missing & ((tm_files_t)1 << i)))
                    continue;
                n++;
                if (shown < 6 && row < 25)
                {
                    snprintf(buf, sizeof(buf), "  %s", si->files[i].name);
                    ArcadeUi::text(1, row++, buf, MenuGfx::FOLDER);
                    shown++;
                }
            }
            if (n > shown && row < 25)
            {
                snprintf(buf, sizeof(buf), "  ...and %d more", n - shown);
                ArcadeUi::text(1, row++, buf, MenuGfx::TEXT);
            }
        }
    }
}

// A set whose files looked complete could not be started.
static void drawFailedScreen(int set, const char *why)
{
    ArcadeUi::failed(PROGRAM, tm_sets[set].title, why);
}

// ---------------------------------------------------------------------------
// The set menu, when both sets are on the card (from pico-salamander).
// ---------------------------------------------------------------------------

static int readLastSet()
{
#ifdef TM_FORCE_SET
    // a build for timing on the board (CMake TM_FORCE_SET, as pico-cps1's
    // CPS_FORCE_SET): this set, after the carousel's wait, whatever was played
    // last
    for (int s = 0; s < TM_SET_COUNT; s++)
        if (strcmp(TM_FORCE_SET, tm_sets[s].folder) == 0)
            return s;
#endif
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    int set = 0;
    char c = '0';
    UINT br = 0;
    if (fil && f_open(fil, LASTSET_FILE, FA_READ) == FR_OK)
    {
        if (f_read(fil, &c, 1, &br) == FR_OK && br == 1 && c >= '0' && c < '0' + TM_SET_COUNT)
            set = c - '0';
        f_close(fil);
    }
    Frens::f_free(fil);
    return set;
}

static void writeLastSet(int set)
{
    if (!sdOk || readLastSet() == set)
        return;
#if FRENS_ATTRACT_APP
    if (Frens::attractActive())
        return; // attract mode's pick, not the player's
#endif
    f_mkdir(GAMESAVEDIR);
    f_mkdir(SAVEDIR);
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    const char c = (char)('0' + set);
    UINT bw = 0;
    if (fil && f_open(fil, LASTSET_FILE, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
    {
        f_write(fil, &c, 1, &bw);
        f_close(fil);
    }
    Frens::f_free(fil);
}

// The set menu is pico_shared's game carousel: the title screen of each set
// (carousel_art.c, from tools/carousel_frames.sh and pico_shared/tools/
// mkcarousel.py) with its title and version.
static const uint16_t *const carouselPics[] = {CAROUSEL_ART_TABLE(CAROUSEL_PIC)};
static_assert(sizeof(carouselPics) / sizeof(carouselPics[0]) == TM_SET_COUNT, "a picture per set");

static bool carouselListed(int s) { return available[s] >= 0; }
static const uint16_t *carouselPicture(int s) { return carouselPics[s]; }
static const char *carouselTitle(int s) { return tm_variant_title((tm_set_id_t)s, available[s]); }
static const char *carouselSubtitle(int s) { return tm_sets[s].variant_name[available[s]]; }

static const CarouselPort carousel = {"picoTMNT", TM_SET_COUNT, CHOOSER_TIMEOUT_FRAMES, carouselListed,
                                      carouselPicture, carouselTitle, carouselSubtitle, fbLine};

// The pad as the carousel's buttons
static uint32_t carouselButtons(uint32_t p)
{
    uint32_t b = 0;
    if (p & TM_PAD_UP)
        b |= CAROUSEL_UP;
    if (p & TM_PAD_DOWN)
        b |= CAROUSEL_DOWN;
    if (p & TM_PAD_LEFT)
        b |= CAROUSEL_LEFT;
    if (p & TM_PAD_RIGHT)
        b |= CAROUSEL_RIGHT;
    if (p & (TM_PAD_A | TM_PAD_START))
        b |= CAROUSEL_PLAY;
    if (p & ~(uint32_t)(TM_PAD_UP | TM_PAD_DOWN | TM_PAD_LEFT | TM_PAD_RIGHT | TM_PAD_A | TM_PAD_START))
        b |= CAROUSEL_OTHER;
    return b;
}

// ---------------------------------------------------------------------------
// ROM loading through FatFs
// ---------------------------------------------------------------------------
static int ffListDir(void *ctx, const char *dir, tm_dir_cb cb, void *arg)
{
    (void)ctx;
    DIR *d = (DIR *)Frens::f_malloc(sizeof(DIR));
    FILINFO *fno = (FILINFO *)Frens::f_malloc(sizeof(FILINFO));
    int ok = 0;
    if (d && fno && f_opendir(d, dir) == FR_OK)
    {
        ok = 1;
        while (f_readdir(d, fno) == FR_OK && fno->fname[0])
            cb(arg, fno->fname, (uint32_t)fno->fsize, (fno->fattrib & AM_DIR) ? 1 : 0);
        f_closedir(d);
    }
    Frens::f_free(fno);
    Frens::f_free(d);
    return ok;
}

static void *ffOpen(void *ctx, const char *path)
{
    (void)ctx;
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    if (fil && f_open(fil, path, FA_READ) == FR_OK)
        return fil;
    Frens::f_free(fil);
    return nullptr;
}

static uint32_t ffSize(void *ctx, void *file)
{
    (void)ctx;
    return (uint32_t)f_size((FIL *)file);
}

static int ffReadAt(void *ctx, void *file, uint32_t ofs, void *buf, uint32_t len)
{
    (void)ctx;
    UINT br = 0;
    if (f_lseek((FIL *)file, ofs) != FR_OK || f_read((FIL *)file, buf, len, &br) != FR_OK)
        return -1;
    return (int)br;
}

static void ffClose(void *ctx, void *file)
{
    (void)ctx;
    f_close((FIL *)file);
    Frens::f_free(file);
}

// The loader's scratch buffers go where f_malloc puts them: PSRAM, or the SRAM
// heap on a board without.
static void *ffAlloc(void *ctx, uint32_t size)
{
    (void)ctx;
    return Frens::f_malloc(size);
}

static void ffFree(void *ctx, void *p)
{
    (void)ctx;
    Frens::f_free(p);
}

static const tm_io_t romIo = {nullptr, ffListDir, ffOpen, ffSize, ffReadAt, ffClose, ffAlloc, ffFree};

// The screen while a set loads from the SD card: its title, its version and a
// bar. It returns the romIo of that load, which fills the bar file by file.
struct Loading
{
    uint32_t done, total;
};

static void ffLoaded(void *ctx, uint32_t size)
{
    Loading *l = (Loading *)ctx;
    l->done += size;
    ArcadeUi::loadingBar(l->done, l->total);
}

static tm_io_t drawLoadingScreen(int set, int v, Loading &l)
{
    const tm_files_t files = tm_variant_files((tm_set_id_t)set, v);
    l = {0, 0};
    for (int i = 0; i < tm_sets[set].nfiles; i++)
        if (files & ((tm_files_t)1 << i))
            l.total += tm_sets[set].files[i].size;
    ArcadeUi::loading(tm_variant_title((tm_set_id_t)set, v), tm_sets[set].variant_name[v]);
    tm_io_t io = romIo;
    io.ctx = &l;
    io.loaded = ffLoaded;
    return io;
}

// ---------------------------------------------------------------------------
// Memory: the arena (SRAM) and PSRAM
// ---------------------------------------------------------------------------
static uint8_t __attribute__((aligned(4))) arena[TM_ARENA_SIZE];
static uint32_t arenaUsed = 0;

// What the core keeps in SRAM: from the arena, while it lasts.
static void *fastAlloc(uint32_t size)
{
    size = (size + 3) & ~3u;
    if (arenaUsed + size > sizeof(arena))
        return nullptr;
    void *p = arena + arenaUsed;
    arenaUsed += size;
    return p;
}

static void *psramAlloc(uint32_t size)
{
    return Frens::f_malloc(size);
}

static void psramFree(void *p)
{
    Frens::f_free(p);
}

// ---------------------------------------------------------------------------
// Before initAll(): no restart of picoTMNT is a ROM picked in the browser
// (the SDK's watchdog_enable() mark, which initAll() takes for one).
// ---------------------------------------------------------------------------
static void clearRestartMark()
{
    watchdog_hw->scratch[4] = 0;
}

// ---------------------------------------------------------------------------
// The flash store (boards without PSRAM; pico_shared/flashstore.h).
//
// Without PSRAM a set's data is built in flash once, from the card, and the
// machine runs from it there, as from PSRAM. One set at a time: starting
// another copies that one over it. The copy runs while no set does, with the
// progress screen; besides the framebuffer it gets memory the port lends
// (the arena: the hot pages, made again when a set starts), and is followed
// by a restart that starts the set (FlashStore::restartToStart()).
// ---------------------------------------------------------------------------
static int startedAfterCopy = -1; // the set this boot started for, after its copy

// The flash store's description of a version (tmnt/tm_flash.c), on the
// stack of whoever needs it.
struct FlashSet
{
    fs_set_t s;
    tm_flash_ctx_t ctx;
    char dir[48];
};

static fs_set_t *flashSet(FlashSet &f, int set, int v)
{
    setDir(set, f.dir, sizeof(f.dir));
    tm_flash_set(&f.s, &f.ctx, (tm_set_id_t)set, v, &romIo, f.dir);
    return &f.s;
}

// Whether the store holds the version whole (checked once a boot).
static bool storeValid(int set, int v)
{
    FlashSet f;
    return FlashStore::room() && FlashStore::valid(flashSet(f, set, v));
}

// The version the store holds of the set, whole, or -1.
static int storeVariant(int set)
{
    for (int v = 0; v < tm_sets[set].nvariants; v++)
        if (storeValid(set, v))
            return v;
    return -1;
}

// The flash a version takes in the store.
static uint32_t storeNeed(int set, int v)
{
    FlashSet f;
    return fs_need(flashSet(f, set, v));
}

// Copies the version into the store (fs_result_t). Besides the framebuffer
// it gets the machine's own memory, which holds nothing while no set runs
// (cleared and set up again after), and the arena.
static int writeStore(int set, int v)
{
    uint32_t idle = 0;
    void *const mem = tm_idle_memory(&idle);
    const FlashStore::Region lend[] = {{mem, idle}, {arena, (uint32_t)sizeof(arena)}};
    FlashSet f;
    const int r = FlashStore::write(flashSet(f, set, v), tm_sets[set].title, lend, 2);
    // the machine's memory as at boot
    memset(mem, 0, idle);
    tm_init(TM_FMT_RGB555, SAMPLERATE);
    return r;
}

// Without PSRAM: the first complete version that fits the flash store. A set
// whose every complete version needs more flash than the board has is not
// offered (tooLarge: the screen without sets says so).
static int pickVariant(int s, tm_files_t found)
{
    const int first = tm_variant_found((tm_set_id_t)s, found);
    if (FlashStore::usePsram() || first < 0)
        return first;
    uint32_t least = UINT32_MAX;
    for (int v = 0; v < tm_sets[s].nvariants; v++)
    {
        const tm_files_t want = tm_variant_files((tm_set_id_t)s, v);
        if ((found & want) != want)
            continue;
        const uint32_t need = storeNeed(s, v);
        if (need <= FlashStore::room())
            return v;
        if (need < least)
            least = need;
    }
    tooLarge[s] = true;
    tooLargeKB[s] = least / 1024;
    return -1;
}

// ---------------------------------------------------------------------------
// The sets that can be played: complete on the card
// ---------------------------------------------------------------------------
// The least flash a version of the set takes in the store.
static uint32_t storeLeast(int set)
{
    uint32_t least = UINT32_MAX;
    for (int v = 0; v < tm_sets[set].nvariants; v++)
    {
        const uint32_t need = storeNeed(set, v);
        if (need < least)
            least = need;
    }
    return least;
}

// Whether the set's folder is on the card.
static bool setFolderThere(int set)
{
    char dir[48];
    setDir(set, dir, sizeof(dir));
    FILINFO fno;
    return f_stat(dir, &fno) == FR_OK && (fno.fattrib & AM_DIR);
}

static bool allProbed = false; // probeSets() has run (not yet after a copy's restart, see main)

// The probe on the screen: a row per set, filled in as its files are looked
// for (reading the card can take seconds on some boards).
#define PROBE_ROW 6 // the first set's row

static void drawProbeScreen()
{
    ArcadeUi::page(PROGRAM);
    ArcadeUi::text(1, 3, "Looking for the games in " ROMROOT, MenuGfx::TEXT);
    if (!FlashStore::usePsram())
    {
        char buf[48];
        snprintf(buf, sizeof(buf), "No PSRAM: they run from flash (%lu KB)", (unsigned long)flashRoomKB);
        ArcadeUi::text(1, 4, buf, MenuGfx::TEXT);
    }
}

static void drawProbeRow(int set, const char *status, MenuGfx::Ink ink)
{
    ArcadeUi::text(1, PROBE_ROW + set, tm_sets[set].title, ink, status);
}

// The sets that can be played. Without PSRAM, the card is read only where it
// has to be (some boards read it slowly): the set in the flash store plays
// without the card, so its files are not looked for, and of a set no
// version of which fits the store only its folder is.
static void probeSets()
{
    char dir[48];
    navailable = 0;
    flashRoomKB = FlashStore::room() / 1024;
    drawProbeScreen();
    bool anyTooLarge = false;
    for (int s = 0; s < TM_SET_COUNT; s++)
    {
        available[s] = -1;
        probed[s] = 0;
        tooLarge[s] = false;
        drawProbeRow(s, "looking...", MenuGfx::SOFT);
        const int stored = FlashStore::usePsram() ? -1 : storeVariant(s);
        if (stored >= 0)
            available[s] = stored;
        else if (!FlashStore::usePsram() && storeLeast(s) > FlashStore::room())
        {
            if (sdOk && setFolderThere(s))
            {
                tooLarge[s] = true;
                tooLargeKB[s] = storeLeast(s) / 1024;
            }
        }
        else if (sdOk)
        {
            setDir(s, dir, sizeof(dir));
            probed[s] = tm_probe((tm_set_id_t)s, &romIo, dir);
            available[s] = pickVariant(s, probed[s]);
        }
        if (available[s] >= 0)
        {
            tooLarge[s] = false;
            navailable++;
            printf("%-17s %s (%s)%s\n", tm_sets[s].title, tm_sets[s].variant_set[available[s]],
                   tm_sets[s].variant_name[available[s]], available[s] == stored ? ", in flash" : "");
            drawProbeRow(s, available[s] == stored ? "in flash" : "found", MenuGfx::TEXT);
        }
        else if (tooLarge[s])
        {
            printf("%-17s not offered: needs %lu KB of flash, this board has %lu KB\n", tm_sets[s].title,
                   (unsigned long)tooLargeKB[s], (unsigned long)flashRoomKB);
            drawProbeRow(s, "too large", MenuGfx::WARN);
            anyTooLarge = true;
        }
        else
        {
            printf("%-17s not found (%d files of it)\n", tm_sets[s].title, __builtin_popcountll(probed[s]));
            drawProbeRow(s, "not found", MenuGfx::SOFT);
        }
    }
    if (anyTooLarge)
    {
        char buf[48];
        snprintf(buf, sizeof(buf), "too large: more than the %lu KB of flash", (unsigned long)flashRoomKB);
        ArcadeUi::text(1, PROBE_ROW + TM_SET_COUNT + 1, buf, MenuGfx::WARN);
    }
    allProbed = true;
}

// ---------------------------------------------------------------------------
// The DIP switches: rows of the settings menu while a set runs
// (menuSetEmulatorOptions in menu.h), kept in a file per set,
// GAMESAVEDIR/TMNT/<folder>.DIP, with a line per variant,
// "tmntu=ff 5e ff": DSW1, DSW2 and DSW3, in hex. Saving a change restarts the game,
// which then sees the switches from its start.
// ---------------------------------------------------------------------------
static void dipPath(char *buf, size_t n, int set)
{
    snprintf(buf, n, SAVEDIR "/%s.DIP", tm_sets[set].folder);
}

static const tm_dip_t *dips = nullptr;
static int ndips = 0;
static uint8_t dipPorts[TM_DIP_PORTS];
static bool dipsChanged = false;
// The rows a set can have, eight: dipGets/dipSets below. pico_shared's menu takes up to
// MENU_MAX_EMULATOR_OPTIONS; the array is not that long, which would only
// cost SRAM.
#define DIP_ROWS 8
static_assert(DIP_ROWS <= MENU_MAX_EMULATOR_OPTIONS, "the settings menu shows every row");
static MenuEmulatorOption dipOptions[DIP_ROWS];

// What the file holds per variant of the set; have[v]: it holds variant v.
static void readDipFile(int set, uint8_t ports[][TM_DIP_PORTS], bool *have)
{
    if (!sdOk)
        return;
    char path[48];
    dipPath(path, sizeof(path), set);
    char text[TM_MAX_VARIANTS * 24];
    UINT n = 0;
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    if (fil && f_open(fil, path, FA_READ) == FR_OK)
    {
        if (f_read(fil, text, sizeof(text) - 1, &n) != FR_OK)
            n = 0;
        f_close(fil);
    }
    Frens::f_free(fil);
    text[n] = 0;
    for (char *line = strtok(text, "\r\n"); line; line = strtok(nullptr, "\r\n"))
    {
        char *p = strchr(line, '=');
        if (!p)
            continue;
        *p++ = 0;
        for (int v = 0; v < tm_sets[set].nvariants; v++)
        {
            if (strcmp(line, tm_sets[set].variant_set[v]))
                continue;
            uint8_t got[TM_DIP_PORTS];
            int i = 0;
            for (; i < TM_DIP_PORTS; i++)
            {
                char *end;
                const unsigned long x = strtoul(p, &end, 16);
                if (end == p || x > 0xff)
                    break;
                got[i] = (uint8_t)x;
                p = end;
            }
            if (i == TM_DIP_PORTS)
            {
                memcpy(ports[v], got, sizeof(got));
                have[v] = true;
            }
        }
    }
}

// The running variant's switches; the lines of the set's other variants stay.
static void saveDips()
{
    if (!sdOk)
        return;
    const tm_set_info_t *si = &tm_sets[running];
    uint8_t ports[TM_MAX_VARIANTS][TM_DIP_PORTS];
    bool have[TM_MAX_VARIANTS] = {};
    readDipFile(running, ports, have);
    memcpy(ports[available[running]], dipPorts, sizeof(dipPorts));
    have[available[running]] = true;

    char path[48];
    dipPath(path, sizeof(path), running);
    f_mkdir(GAMESAVEDIR);
    f_mkdir(SAVEDIR);
    FIL *fil = (FIL *)Frens::f_malloc(sizeof(FIL));
    if (fil && f_open(fil, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
    {
        for (int v = 0; v < si->nvariants; v++)
        {
            if (!have[v])
                continue;
            char line[32];
            const int n = snprintf(line, sizeof(line), "%s=%02x %02x %02x\n", si->variant_set[v],
                                   ports[v][TM_DIP_DSW1], ports[v][TM_DIP_DSW2], ports[v][TM_DIP_DSW3]);
            UINT bw;
            f_write(fil, line, n, &bw);
        }
        f_close(fil);
    }
    Frens::f_free(fil);
}

template <int K>
static int dipGet()
{
    return tm_dip_choice(&dips[K], dipPorts);
}

// Called for every row on SAVE, in order. The file is written at the last row,
// not when the menu returns: saving a change of Disable PSRAM restarts the
// board from within the menu.
template <int K>
static void dipSet(int choice)
{
    const uint8_t was = dipPorts[dips[K].port];
    tm_dip_select(&dips[K], dipPorts, choice);
    if (dipPorts[dips[K].port] != was)
        dipsChanged = true;
    if (K == ndips - 1 && dipsChanged)
        saveDips();
}

static int (*const dipGets[DIP_ROWS])(void) = {
    dipGet<0>, dipGet<1>, dipGet<2>, dipGet<3>, dipGet<4>, dipGet<5>, dipGet<6>, dipGet<7>,
};
static void (*const dipSets[DIP_ROWS])(int) = {
    dipSet<0>, dipSet<1>, dipSet<2>, dipSet<3>, dipSet<4>, dipSet<5>, dipSet<6>, dipSet<7>,
};

// The rows of the variant just started, and the values kept for it. What the
// file holds that is not a choice of a row is left at its default.
static void startDips(int set, int variant)
{
    dips = tm_variant_dips((tm_set_id_t)set, variant, &ndips);
    dipsChanged = false;

    uint8_t defaults[TM_DIP_PORTS];
    tm_dip_defaults((tm_set_id_t)set, variant, defaults);
    memcpy(dipPorts, defaults, sizeof(dipPorts));

    uint8_t saved[TM_MAX_VARIANTS][TM_DIP_PORTS];
    bool have[TM_MAX_VARIANTS] = {};
    readDipFile(set, saved, have);
    for (int k = 0; k < ndips; k++)
    {
        const int choice = have[variant] ? tm_dip_choice(&dips[k], saved[variant]) : -1;
        if (choice >= 0)
            tm_dip_select(&dips[k], dipPorts, choice);
        dipOptions[k] = {dips[k].label, dips[k].help, dips[k].count, dips[k].names,
                         tm_dip_choice(&dips[k], defaults), dipGets[k], dipSets[k]};
    }
    menuSetEmulatorOptions(dipOptions, ndips);
    tm_set_dips(dipPorts);
}

// ---------------------------------------------------------------------------
// Starting a set
// ---------------------------------------------------------------------------
static void waitSound();

// The data of the set started last, when built in PSRAM: freed before another
// set is loaded (the machine is not running then).
static const uint8_t *psramParts[TM_P_COUNT];

static void freePsramParts()
{
    for (int p = 0; p < TM_P_COUNT; p++)
    {
        if (psramParts[p])
            psramFree((void *)psramParts[p]);
        psramParts[p] = nullptr;
    }
}

static void startSet(int set)
{
    const int v = available[set];
    char dir[48];
    setDir(set, dir, sizeof(dir));
    const uint8_t *parts[TM_P_COUNT];
    uint32_t sizes[TM_P_COUNT];
    const uint64_t t0 = Frens::time_us();
    waitSound(); // the sound board is not running on core1 while it is set up
    freePsramParts();
    if (FlashStore::usePsram())
    {
        Loading progress;
        const tm_io_t io = drawLoadingScreen(set, v, progress);
        const tm_files_t got = tm_load((tm_set_id_t)set, v, &io, dir, psramAlloc, psramFree, parts, sizes);
        if (got != tm_variant_files((tm_set_id_t)set, v))
        {
            drawFailedScreen(set, "Its files could not be read.");
            state = State::Failed;
            return;
        }
        for (int p = 0; p < TM_P_COUNT; p++)
            psramParts[p] = parts[p];
    }
    else
    {
        // from the flash store, copied there first if it does not hold the set
        if (!storeValid(set, v))
        {
            const uint32_t need = storeNeed(set, v);
            if (need > FlashStore::room())
            {
                char why[48];
                snprintf(why, sizeof(why), "It needs %lu KB of flash, has %lu.", (unsigned long)(need / 1024),
                         (unsigned long)(FlashStore::room() / 1024));
                drawFailedScreen(set, why);
                state = State::Failed;
                return;
            }
            // Copied for this start and still not there: copying again would
            // only restart the board over and over, wearing the flash.
            if (set == startedAfterCopy || !sdOk)
            {
                drawFailedScreen(set, set == startedAfterCopy ? "It could not be copied into flash."
                                                              : "Its files could not be read.");
                state = State::Failed;
                return;
            }
            const int r = writeStore(set, v);
            if (r != FS_OK)
            {
                drawFailedScreen(set, r == FS_FILES ? "Its files could not be read."
                                                    : "It could not be copied into flash.");
                state = State::Failed;
                return;
            }
            FlashStore::restartToStart(set); // see pico_shared/flashstore.h
        }
        FlashSet f;
        FlashStore::parts(flashSet(f, set, v), parts, sizes);
    }
    arenaUsed = 0;
    tm_start((tm_set_id_t)set, v, parts, sizes, fastAlloc);
    startDips(set, v);
    tm_sound_reset();
    tm_render_begin();
    running = set;
    writeLastSet(set);
    printf("Started %s (%s) from %s in %lu ms; %lu bytes kept in SRAM\n", tm_variant_title((tm_set_id_t)set, v),
           tm_sets[set].variant_set[v], FlashStore::usePsram() ? "PSRAM" : "flash",
           (unsigned long)((Frens::time_us() - t0) / 1000), (unsigned long)tm_fast_bytes());
    tm_pads_reset(&pads);
    pads.xy_b3 = set == TM_SET_MIA; // M.I.A.'s third button: A and X (by role)
    state = State::Game;
}

static bool fromSplash = false; // the splash screen is still shown

static void enterChooser()
{
    running = -1;
    menuSetEmulatorOptions(nullptr, 0); // the DIP switches are those of a running set
    int sel = readLastSet();
    if (available[sel] < 0)
        for (int s = 0; s < TM_SET_COUNT; s++)
            if (available[s] >= 0)
                sel = s;
    tm_pads_reset(&pads);
    carouselBegin(carousel, sel);
    if (fromSplash)
        carouselReveal();
    fromSplash = false;
    state = State::Chooser;
}

// Where the board goes after booting, when a game is quit, or after a
// failure.
static void enterSets()
{
    if (!allProbed)
        probeSets();
    if (navailable == 0)
    {
        state = State::NoSets;
        drawNoSetsScreen();
    }
    else if (navailable == 1)
    {
        for (int s = 0; s < TM_SET_COUNT; s++)
            if (available[s] >= 0)
                startSet(s);
    }
    else
    {
#if FRENS_ATTRACT_APP
        // pico-bootLoader attract mode: a random set, which the carousel
        // runs to before it starts
        if (Frens::attractActive())
        {
            int pick = (int)(get_rand_32() % (uint32_t)navailable);
            for (int s = 0; s < TM_SET_COUNT; s++)
                if (available[s] >= 0 && pick-- == 0)
                {
                    printf("Attract mode: set %d\n", s);
                    enterChooser();
                    carouselAttract(carousel, s);
                    return;
                }
        }
#endif
        enterChooser();
    }
}

// ---------------------------------------------------------------------------
// Audio: one frame of stereo samples to whichever sink is active.
//
// See pico-galagino's main.cpp (from pico-mooncresta): the I2S ring keeps a
// cushion of AUDIO_CUSHION samples in front of each frame's burst, refilled
// with silence when the sink has drained, and a frame pushes one sample less
// or more when the level drifts; the HSTX data-island queue is clocked with
// the frames and only gets a small cushion when it has run dry. A frame's
// sound is pushed at the start of the next frame, right after the pace. Runs
// from SRAM.
// ---------------------------------------------------------------------------
#define AUDIO_CUSHION 512   // ~12 ms
#define AUDIO_TRIM_BAND 192 // drift tolerated before a frame is trimmed
#define HSTX_CUSHION 32     // ~0.7 ms, 8 packets

// Whether the HDMI queue has run dry, for HSTX_CUSHION. On a board whose sound goes only to
// the PWM output (the PicoPocket handhelds: an SPI LCD without an I2S DAC),
// hstx_di_queue_get_level() is always 0, and a cushion in every frame would leave a gap of
// silence in the sound each frame; there the PWM ring's own level stands in for it.
static inline bool hdmiQueueEmpty()
{
#if FRENS_LCD && !EXT_AUDIO_IS_ENABLED && PWM_AUDIO_IS_ENABLED
    return pwm_audio_queued_frames() == 0;
#else
    return hstx_di_queue_get_level() == 0;
#endif
}

static inline int16_t applyGain(int x, int gainQ8)
{
    int32_t v = (x * gainQ8) >> 8;
    if (v > 32767)
        v = 32767;
    else if (v < -32768)
        v = -32768;
    return (int16_t)v;
}

static inline int ringQueued()
{
#if EXT_AUDIO_IS_ENABLED
    return I2S_AUDIO_RING_SIZE - 1 - EXT_AUDIO_GET_FREE();
#else
    return 0;
#endif
}

static inline void ringPut(int16_t l, int16_t r)
{
#if EXT_AUDIO_IS_ENABLED
    EXT_AUDIO_ENQUEUE_SAMPLE(l, r);
#else
    (void)l;
    (void)r;
#endif
}

#if TM_FRAME_STATS
static uint64_t audioSq; // the pushed samples' energy, for the loudness in the stats
static uint32_t audioN;
static uint32_t diLevelMin = UINT32_MAX, diLevelMax; // the HDMI audio queue at a push
#endif

static void __noinline __not_in_flash_func(pushAudio)(const int16_t *buf, int n)
{
    const bool mute = !settings.flags.audioEnabled;
#if TM_FRAME_STATS
    for (int i = 0; i < 2 * n; i++)
        audioSq += (uint32_t)(buf[i] * buf[i]);
    audioN += (uint32_t)(2 * n);
#endif

#if EXT_AUDIO_IS_ENABLED
    const bool ext = settings.flags.useExtAudio || Frens::isHeadPhoneJackConnected();
#else
    const bool ext = false;
#endif

    if (!ext)
    {
#if TM_FRAME_STATS
        const uint32_t lvl = hstx_di_queue_get_level();
        if (lvl < diLevelMin)
            diLevelMin = lvl;
        if (lvl > diLevelMax)
            diLevelMax = lvl;
#endif
        if (hdmiQueueEmpty())
        {
            for (int i = 0; i < HSTX_CUSHION; i++)
                hstx_push_audio_sample(0, 0);
        }
        for (int i = 0; i < n; i++)
        {
            const int16_t l = mute ? 0 : buf[2 * i], r = mute ? 0 : buf[2 * i + 1];
#if ENABLE_VU_METER
            if (settings.flags.enableVUMeter)
                addSampleToVUMeter((int16_t)((l + r) / 2));
#endif
            hstx_push_audio_sample(applyGain(l, DVI_AUDIO_GAIN_Q8), applyGain(r, DVI_AUDIO_GAIN_Q8));
        }
        return;
    }

    // the cushion and the drift trim, see above
    const int queued = ringQueued();
    int repeat = 0;
    if (queued < AUDIO_CUSHION / 4)
    {
        for (int i = queued; i < AUDIO_CUSHION; i++)
            ringPut(0, 0);
    }
    else if (queued > AUDIO_CUSHION + AUDIO_TRIM_BAND)
    {
        n--;
    }
    else if (queued < AUDIO_CUSHION - AUDIO_TRIM_BAND)
    {
        repeat = 1;
    }

    int16_t l = 0, r = 0;
    for (int i = 0; i < n; i++)
    {
        l = mute ? 0 : buf[2 * i];
        r = mute ? 0 : buf[2 * i + 1];
#if ENABLE_VU_METER
        if (settings.flags.enableVUMeter)
            addSampleToVUMeter((int16_t)((l + r) / 2));
#endif
        ringPut(applyGain(l, EXT_AUDIO_GAIN_Q8), applyGain(r, EXT_AUDIO_GAIN_Q8));
    }
    if (repeat)
        ringPut(applyGain(l, EXT_AUDIO_GAIN_Q8), applyGain(r, EXT_AUDIO_GAIN_Q8));
}

// ---------------------------------------------------------------------------
// The sound board on core1, see "The sound board on core1" above.
//
// Frames are handed over through SOUND_SLOTS slots, frame i in slot i mod
// SOUND_SLOTS, with three counters: core0 copies a frame's events into its
// slot and raises `posted`; core1 makes the sound of each frame posted and
// raises `done`; core0 pushes the sound of the frames done and raises
// `pushed`. core0 posts frame k at the end of its own work on it (about 10 ms
// into the frame) and pushes frame k-1 at the start of frame k+2: core1 has
// nearly two frames for each frame, while it also serves the display's
// interrupts, so core0 never has to wait for it. A slot is only written by
// core1 between its post and its sound being done, and by core0 otherwise.
// ---------------------------------------------------------------------------
#define SOUND_SLOTS 3
static bool soundOnCore1 = false;
static tm_event_t core1Events[SOUND_SLOTS][TM_MAX_EVENTS];
static int core1Nevents[SOUND_SLOTS];
static int16_t core1Audio[SOUND_SLOTS][2 * SAMPLES_PER_FRAME];
static volatile uint32_t soundPosted = 0, soundDone = 0;
static uint32_t soundPushed = 0; // core0's own

#if TM_FRAME_STATS
static void statsStartCounter();
#endif

static void __not_in_flash_func(soundTask)()
{
#if TM_FRAME_STATS
    static bool counting = false; // the cycle counter is per core
    if (!counting)
    {
        statsStartCounter();
        counting = true;
    }
#endif
    const uint32_t done = soundDone;
    if (done == soundPosted)
        return;
    __dmb();
    const int slot = done % SOUND_SLOTS;
    tm_sound_frame(core1Events[slot], core1Nevents[slot], core1Audio[slot], SAMPLES_PER_FRAME);
    __dmb();
    soundDone = done + 1;
}

// Waits until core1 has made the sound of frames up to `frames`. A core1 that
// does not answer (it should within a frame) makes the sound go back to core0.
static void __not_in_flash_func(waitSoundDone)(uint32_t frames)
{
    const uint64_t t0 = Frens::time_us();
    while ((int32_t)(soundDone - frames) < 0)
    {
        if (Frens::time_us() - t0 > 100000)
        {
            printf("Sound on core1 does not answer: on core0 from now on\n");
            video_output_set_background_task(nullptr);
            soundOnCore1 = false;
            soundDone = soundPosted;
            break;
        }
        tight_loop_contents();
    }
    __dmb();
}

// core1 idle, nothing pending: before the sound board is reset or set up,
// and around the settings menu. The sound not pushed yet is dropped.
static void waitSound()
{
    if (!soundOnCore1)
        return;
    waitSoundDone(soundPosted);
    soundPushed = soundPosted;
}

static void __not_in_flash_func(postSound)(const tm_event_t *events, int n)
{
    if (soundPosted - soundPushed >= SOUND_SLOTS)
    {
        // the slot is still taken (not pushed yet): drop that frame's sound
        waitSoundDone(soundPushed + 1);
        soundPushed++;
    }
    const int slot = soundPosted % SOUND_SLOTS;
    tm_event_t *dst = core1Events[slot];
    for (int i = 0; i < n; i++)
        dst[i] = events[i];
    core1Nevents[slot] = n;
    __dmb();
    soundPosted = soundPosted + 1;
}

// The sound to push at the start of a frame: two frames before the one posted
// last, or nothing when there is none yet.
static const int16_t *__not_in_flash_func(core1SoundToPush)()
{
    if (soundPosted - soundPushed < SOUND_SLOTS)
        return nullptr;
    waitSoundDone(soundPushed + 1);
    if (!soundOnCore1)
        return nullptr;
    const int16_t *audio = core1Audio[soundPushed % SOUND_SLOTS];
    soundPushed++;
    return audio;
}

// The sound of the frame just run: made here, or handed to core1.
static void __not_in_flash_func(makeSound)()
{
    const tm_event_t *events;
    const int n = tm_take_events(&events);
    if (soundOnCore1)
    {
        postSound(events, n);
        return;
    }
    tm_sound_frame(events, n, audioBuf, SAMPLES_PER_FRAME);
    audioPending = true;
}

// At the start of a frame: the sound of an earlier frame to the audio sinks.
static void __not_in_flash_func(pushFrameSound)()
{
    if (soundOnCore1)
    {
        const int16_t *audio = core1SoundToPush();
        if (audio)
            pushAudio(audio, SAMPLES_PER_FRAME);
        return;
    }
    if (audioPending)
    {
        pushAudio(audioBuf, SAMPLES_PER_FRAME);
        audioPending = false;
    }
}

// ---------------------------------------------------------------------------
// Video: draw the picture from the machine's RAM as it is, plus the FPS
// digits. Called right after the frame pace returns, i.e. at the start of
// output VBLANK, before the next frame of the main CPU runs, so the
// single-buffered framebuffer is rewritten ahead of scan-out, band by band.
// The sprites and colours were prepared (tm_render_begin) at the end of the
// frame before, and an earlier frame's sound is pushed after the first band:
// nothing comes between the pace and the first rows, which the display
// reaches about 2 ms after the pace (the picture starts 8 rows down). The
// borders above and below the picture are painted only when they need it.
// ---------------------------------------------------------------------------
static bool bordersValid = false;
static bool fpsShown = false;
static bool skipDraw = false; // the last frame ran late: this one is not drawn

#if TM_FRAME_STATS
#include "hardware/structs/m33.h"
#include "hardware/clocks.h"

// tm_internal.h's profiling: cycles per part of a frame, from the DWT cycle
// counter
extern "C" uint32_t tm_prof[8];
extern "C" uint32_t __not_in_flash_func(tm_cycles)(void)
{
    return m33_hw->dwt_cyccnt;
}

static void statsStartCounter()
{
    m33_hw->demcr |= M33_DEMCR_TRCENA_BITS;
    m33_hw->dwt_ctrl |= M33_DWT_CTRL_CYCCNTENA_BITS;
}

// A window of 300 game frames. Its frame rates are measured against the
// clock: the game frames run, the pictures drawn and the frames the display
// showed, from the time the window took. The printout itself blocks core0 for
// about 30 ms (stdio on the UART); the pacing is set back on the display
// afterwards, so it does not show as a late frame in the next window.
static struct
{
    uint32_t frames, emu_sum, emu_max, draw_sum, draw_max;
    uint32_t idle_sum, idle_min, late, skipped; // paceFrame(): the wait for the display
    uint32_t dropped;                          // display frames the game did not run (lagging more than a frame)
    uint64_t t0;                               // the window's start
    uint32_t disp0;                            // the display's frame counter then
    uint32_t underruns0;                       // the HDMI audio underruns then
} stats = {0, 0, 0, 0, 0, 0, UINT32_MAX, 0, 0, 0, 0, 0};

static void paceFrame(bool init);
static inline uint32_t displayFrameCounter();

static void statsWindowStart()
{
    memset(&stats, 0, sizeof(stats));
    stats.idle_min = UINT32_MAX;
    stats.t0 = Frens::time_us();
    stats.disp0 = displayFrameCounter();
    stats.underruns0 = hstx_di_queue_get_underrun_count();
}

// x frames in us microseconds, as frames a second with two decimals
static void printRate(const char *what, uint32_t x, uint64_t us)
{
    const uint32_t r = us ? (uint32_t)(((uint64_t)x * 100000000ull + us / 2) / us) : 0;
    printf("%s %lu.%02lu", what, (unsigned long)(r / 100), (unsigned long)(r % 100));
}

static void statsAdd(uint32_t emu, uint32_t draw)
{
    if (stats.t0 == 0)
        statsWindowStart();
    stats.emu_sum += emu;
    stats.draw_sum += draw;
    if (emu > stats.emu_max)
        stats.emu_max = emu;
    if (draw > stats.draw_max)
        stats.draw_max = draw;
    if (++stats.frames == 300)
    {
        const uint64_t us = Frens::time_us() - stats.t0;
        const uint32_t underrunsEnd = hstx_di_queue_get_underrun_count();
        const uint32_t disp = displayFrameCounter() - stats.disp0;
        printRate("frame rate: game", stats.frames, us);
        printRate(", drawn", stats.frames - stats.skipped, us);
        printRate(", display", disp, us);
        printf(" fps; %lu display frames dropped (%lu frames in %lu ms)\n", (unsigned long)stats.dropped,
               (unsigned long)stats.frames, (unsigned long)(us / 1000));
        printf("frame stats: emulate %lu us (max %lu), draw %lu us (max %lu)\n",
               (unsigned long)(stats.emu_sum / stats.frames), (unsigned long)stats.emu_max,
               (unsigned long)(stats.draw_sum / stats.frames), (unsigned long)stats.draw_max);
        const uint32_t mhz = clock_get_hz(clk_sys) / 1000000;
        printf("  idle us: avg %lu min %lu, late frames %lu, frames not drawn %lu\n",
               (unsigned long)(stats.idle_sum / stats.frames), (unsigned long)stats.idle_min,
               (unsigned long)stats.late, (unsigned long)stats.skipped);
        printf("  parts us: 68000 %lu, sound board %lu (YM2151 %lu, K007232+uPD7759+title %lu), draw %lu "
               "(sprites %lu)\n",
               (unsigned long)(tm_prof[0] / mhz / stats.frames), (unsigned long)(tm_prof[1] / mhz / stats.frames),
               (unsigned long)(tm_prof[2] / mhz / stats.frames), (unsigned long)(tm_prof[3] / mhz / stats.frames),
               (unsigned long)(tm_prof[4] / mhz / stats.frames), (unsigned long)(tm_prof[6] / mhz / stats.frames));
        memset(tm_prof, 0, sizeof(uint32_t) * 8);
        const tm_stats_t *st = tm_stats();
        printf("  machine: pc %06lx/%04lx, sprites %lu, latch writes %lu, sound events max %lu, spins %lu/%lu, "
               "audio rms %lu\n",
               (unsigned long)st->main_pc, (unsigned long)st->sound_pc, (unsigned long)st->sprites_drawn,
               (unsigned long)st->latch_writes, (unsigned long)st->max_events, (unsigned long)st->m68k_spins,
               (unsigned long)st->z80_spins,
               (unsigned long)(audioN ? (uint32_t)__builtin_sqrt((double)audioSq / audioN) : 0));
        // The HDMI audio: packets the display wanted when the queue was empty
        // (heard as a gap), counted over the window (the printout itself
        // holds core0 for about two frames, which the display then misses;
        // see statsWindowStart), and the queue's level at a push
        printf("  hdmi audio: %lu underruns, queue at a push min %lu max %lu\n",
               (unsigned long)(underrunsEnd - stats.underruns0), (unsigned long)diLevelMin,
               (unsigned long)diLevelMax);
        diLevelMin = UINT32_MAX;
        diLevelMax = 0;
        audioSq = 0;
        audioN = 0;
        paceFrame(true); // the printout took ~30 ms: not the game's lateness
        statsWindowStart();
    }
}
#endif

static uint32_t lastDrawUs = 0;

// The rows above and below the picture.
static void paintBorders()
{
    const uint16_t black = rgb(0, 0, 0);
    for (int y = 0; y < SCREENHEIGHT; y++)
    {
        if (y >= PIC_Y && y < PIC_Y + TM_H)
            continue;
        uint16_t *dst = fbLine(y);
        for (int x = 0; x < SCREENWIDTH; x++)
            dst[x] = black;
    }
}

// The frame rate and the HSTX auto-resyncs since boot, in the border above
// the picture (one row of text): "60 R0" ("R" and a digit, "R+" from 10 on;
// the serial log gives the exact total with each resync).
static void drawFps()
{
    char s[3] = {(char)('0' + (fps / 10) % 10), (char)('0' + fps % 10), 0};
    overlayText(1, 0, s, rgb(255, 255, 255), rgb(0, 0, 0));
#if FRENS_HDMI // the LCD (FRENS_LCD) has no resyncs
    const int n = get_video_output_resync_count();
    char r[3] = {'R', (char)(n < 10 ? '0' + n : '+'), 0};
    overlayText(4, 0, r, rgb(255, 255, 255), rgb(0, 0, 0));
#endif
}

static void __noinline __not_in_flash_func(presentFrame)()
{
    if (state != State::Game)
    {
        pushFrameSound(); // the silence of the menus
        return;
    }
    const uint64_t t0 = Frens::time_us();
    const bool showFps = settings.flags.displayFrameRate;

    if (!bordersValid || (fpsShown && !showFps))
    {
        paintBorders();
        bordersValid = true;
        skipDraw = false;
    }
    fpsShown = showFps;

    if (!skipDraw)
    {
        // In bands of rows, each complete (layers and sprites) before the
        // display, which started scanning the picture at the pace, reaches
        // it. After the first band: an earlier frame's sound.
        for (int y = 0; y < TM_H; y += DRAW_BAND)
        {
#if FRENS_LCD
            tm_render_rows(bandBuf, TM_W, y, y + DRAW_BAND);
            for (int i = 0; i < DRAW_BAND; i++)
                memcpy(fbLine(PIC_Y + y + i), bandBuf + i * TM_W, TM_W * sizeof(uint16_t));
#else
            tm_render_rows(fbLine(PIC_Y + y), SCREENWIDTH, y, y + DRAW_BAND);
#endif
            if (y == 0)
                pushFrameSound();
        }
    }
    else
    {
        pushFrameSound();
#if TM_FRAME_STATS
        stats.skipped++;
#endif
    }
    if (showFps)
        drawFps();
    lastDrawUs = (uint32_t)(Frens::time_us() - t0);
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

// One GPIO port's pad in io::GamePadState button bits; see pico-outrun's
// nespadGameBits() for why the pad type is read as "SNES or not".
static uint32_t nespadGameBits(uint16_t n, uint8_t type)
{
    typedef io::GamePadState::Button B;
    uint32_t b = 0;
    if (n & (1u << 2)) b |= B::SELECT;
    if (n & (1u << 3)) b |= B::START;
    if (n & (1u << 4)) b |= B::UP;
    if (n & (1u << 5)) b |= B::DOWN;
    if (n & (1u << 6)) b |= B::LEFT;
    if (n & (1u << 7)) b |= B::RIGHT;
    if (type != NESPAD_TYPE_SNES)
    {
        if (n & (1u << 0)) b |= B::A;
        if (n & (1u << 1)) b |= B::B;
    }
    else
    {
        if (n & (1u << 0)) b |= B::B;
        if (n & (1u << 1)) b |= B::Y;
        if (n & (1u << 8)) b |= B::A;
        if (n & (1u << 9)) b |= B::X;
    }
    return b;
}

// io::GamePadState buttons to tm_input.h's pad bits.
static uint32_t padBits(uint32_t b)
{
    typedef io::GamePadState::Button B;
    uint32_t p = 0;
    if (b & B::A) p |= TM_PAD_A;
    if (b & B::B) p |= TM_PAD_B;
    if (b & B::X) p |= TM_PAD_X;
    if (b & B::Y) p |= TM_PAD_Y;
    if (b & B::SELECT) p |= TM_PAD_SELECT;
    if (b & B::START) p |= TM_PAD_START;
    if (b & B::UP) p |= TM_PAD_UP;
    if (b & B::DOWN) p |= TM_PAD_DOWN;
    if (b & B::LEFT) p |= TM_PAD_LEFT;
    if (b & B::RIGHT) p |= TM_PAD_RIGHT;
    return p;
}

// The two players' controllers: *p1 and *p2 the pads' own buttons (coin,
// start, the menu), *g1 and *g2 by role, which the game plays (tm_pads_roles():
// the Button Layout setting applies to the pads with four face buttons).
// Player 1: the first USB pad, the first GPIO pad and the Wii pad; player 2:
// the second USB pad and the second GPIO pad.
static void readPads(uint16_t wii, uint32_t *p1, uint32_t *p2, uint32_t *g1, uint32_t *g2)
{
    typedef io::GamePadState::Button B;
    const int snesLayout = settings.flags.snesButtonLayout;
    uint32_t a = 0, b = 0, ga = 0, gb = 0;
    // One pad: its buttons, and the same by role.
    auto add = [snesLayout](uint32_t &p, uint32_t &g, uint32_t buttons, bool fourFaceButtons) {
        const uint32_t bits = padBits(buttons);
        p |= bits;
        g |= tm_pads_roles(bits, snesLayout && fourFaceButtons);
    };
    auto &gp = io::getCurrentGamePadState(0);
    if (gp.connected)
        add(a, ga, gp.buttons, gp.snesFaceButtons);
    auto &gp2 = io::getCurrentGamePadState(1);
    if (gp2.connected)
        add(b, gb, gp2.buttons, gp2.snesFaceButtons);
#if NES_PIN_CLK != -1
    add(a, ga, nespadGameBits(nespad_states_ext[0], nespad_padtype[0]), nespad_padtype[0] == NESPAD_TYPE_SNES);
#endif
#if NES_PIN_CLK_1 != -1
    add(b, gb, nespadGameBits(nespad_states_ext[1], nespad_padtype[1]), nespad_padtype[1] == NESPAD_TYPE_SNES);
#endif
    // The handheld's own buttons (HW_CONFIG 20, FRENS_GPIO_GAMEPAD): player 1, with two face
    // buttons, as a NES pad. 0 on a board without them.
    add(a, ga, io::readGpioGamePad(), false);
    uint32_t w = 0;
    if (wii & (1u << 0)) w |= B::A;
    if (wii & (1u << 1)) w |= B::B;
    if (wii & (1u << 2)) w |= B::SELECT;
    if (wii & (1u << 3)) w |= B::START;
    if (wii & (1u << 4)) w |= B::UP;
    if (wii & (1u << 5)) w |= B::DOWN;
    if (wii & (1u << 6)) w |= B::LEFT;
    if (wii & (1u << 7)) w |= B::RIGHT;
    if (wii & (1u << 8)) w |= B::X;
    if (wii & (1u << 9)) w |= B::Y;
    add(a, ga, w, true); // the Wii Classic controller has four, as pico-infonesPlus takes it
    *p1 = a;
    *p2 = b;
    *g1 = ga;
    *g2 = gb;
}

// ---------------------------------------------------------------------------
// Wii Classic controller (I2C): started here before the game and retried
// about once a second while no pad answers. From pico-mooncresta.
// ---------------------------------------------------------------------------
#if WII_PIN_SDA >= 0 and WII_PIN_SCL >= 0
static void wiipadPoll()
{
    static int frames = 0;
    if (wiipad_is_connected() || ++frames < 60)
        return;
    frames = 0;
    wiipad_begin();
}
#endif

// ---------------------------------------------------------------------------
// Frame pacing: one game frame per displayed frame, from the display's frame
// counter (see pico-galagino's main.cpp). A frame that overruns a displayed
// frame is caught up by starting the next one at once, so no sound is lost,
// and the next picture is not drawn, which gives the time back; one more than
// a frame behind, the missed frames are dropped.
// ---------------------------------------------------------------------------
static inline uint32_t displayFrameCounter()
{
    return hstx_getframecounter();
}

static void paceFrame(bool init)
{
    static uint32_t target = 0;
    if (init)
    {
        target = displayFrameCounter();
        skipDraw = false;
        return;
    }
    target++;
    const int32_t lag = (int32_t)(displayFrameCounter() - target);
#if TM_FRAME_STATS
    const uint64_t w0 = Frens::time_us();
#endif
    skipDraw = false;
    if (lag < 0)
    {
        while ((int32_t)(displayFrameCounter() - target) < 0)
            __compiler_memory_barrier(); // the counter is advanced by core1
    }
    else if (lag > 0)
    {
        target = displayFrameCounter();
        skipDraw = true;
#if TM_FRAME_STATS
        stats.late++;
        stats.dropped += (uint32_t)lag; // display frames without a game frame of their own
#endif
    }
#if TM_FRAME_STATS
    const uint32_t idle = (uint32_t)(Frens::time_us() - w0);
    stats.idle_sum += idle;
    if (idle < stats.idle_min)
        stats.idle_min = idle;
#endif
}

// ---------------------------------------------------------------------------
// Once per frame
// ---------------------------------------------------------------------------
static void processPerFrame()
{
    paceFrame(false);

    presentFrame(); // and, after its first band, the sound of an earlier frame
    if (state == State::Chooser)
        carouselRender(carousel); // ahead of the scan-out

    Frens::pollHeadPhoneJack();

#if ENABLE_VU_METER
    // Fruit Jam Button 2 toggles the VU meter, as in the sibling emulators.
    if (isVUMeterToggleButtonPressed())
    {
        settings.flags.enableVUMeter = !settings.flags.enableVUMeter;
        FrensSettings::savesettings();
        turnOffAllLeds();
    }
#endif

    nespad_read_start();
    Frens::blinkLed((displayFrameCounter() >> 5) & 1);
    nespad_read_finish();

    tuh_task();
    uint16_t wii = 0;
#if WII_PIN_SDA >= 0 and WII_PIN_SCL >= 0
    wiipadPoll();
    wii = wiipad_read(); // boards without the Wii port do not link wiipad at all
#endif

    uint32_t p1 = 0, p2 = 0, g1 = 0, g2 = 0;
    readPads(wii, &p1, &p2, &g1, &g2);
    int settingsCombo = 0, fpsToggle = 0;
    const uint32_t in = tm_pads_map(&pads, p1, p2, g1, g2, settings.flags.rapidFireOnB, &settingsCombo, &fpsToggle);
    if (fpsToggle)
        settings.flags.displayFrameRate = !settings.flags.displayFrameRate;
    // Outside a game SELECT pressed and let go alone, a coin in a game, opens
    // the settings menu too: as in the other emulators' lists
    if (settingsCombo || (state != State::Game && (in & (TM_IN_COIN1 | TM_IN_COIN2))))
        showSettings = true;

    if (showSettings)
    {
        showSettings = false;
        waitSound(); // core1 idle: Reset Game resets the sound board from here
        audioPending = false;
        g_settings_visibility = state != State::Game             ? visibilityList
                                : navailable > 1 || !allProbed ? visibilityQuit
                                                               : visibilityOnly;
        int rval = showSettingsMenu(true);

        // menu.cpp saves only down the SAVE path; `settings` only ever holds
        // committed values, so writing again can never persist a cancelled edit.
        FrensSettings::savesettings();
        scaleMode8_7_ = Frens::applyScreenMode(settings.screenMode);
        Frens::setVolume(settings.volumeLevel);

        // Without a set there is nothing to return to. Reboot, so a set just
        // copied onto the card in USB drive mode is picked up.
        if (state == State::NoSets)
        {
            printf("Rebooting to look for the ROM sets again...\n");
            watchdog_reboot(0, 0, 0);
            while (true)
                tight_loop_contents();
        }
        if (state == State::Game)
        {
            const bool newDips = dipsChanged;
            dipsChanged = false;
            if (newDips)
                tm_set_dips(dipPorts);
            if (rval == 3 && (navailable > 1 || !allProbed)) // Quit game: back to the set menu
            {
                if (!allProbed)
                    probeSets(); // started after its copy: the list is made now
                if (navailable > 1)
                    enterChooser();
            }
            else if (rval == 5 || newDips) // Reset Game, or the DIP switches changed
            {
                tm_reset();
                tm_sound_reset();
                tm_render_begin();
            }
        }
        else if (state == State::Chooser)
        {
            carouselRedraw();
        }
        else if (state == State::Failed)
        {
            enterSets();
        }
        tm_pads_reset(&pads);
        bordersValid = false; // the menu drew over the whole screen
        paceFrame(true);
        lastFrameUs = Frens::time_us();
        return;
    }

    switch (state)
    {
    case State::Game:
    {
        const uint64_t t0 = Frens::time_us();
        tm_run_frame(in);
        makeSound();
        tm_render_begin(); // the next draw's sprites and colours, from this frame
#if TM_FRAME_STATS
        statsAdd((uint32_t)(Frens::time_us() - t0), lastDrawUs);
#else
        (void)t0;
#endif
        break;
    }
    case State::Chooser:
    {
        // silence: pushed as audioBuf, core1 making nothing
        memset(audioBuf, 0, sizeof(audioBuf));
        if (!soundOnCore1)
            audioPending = true;
        const int set = carouselFrame(carousel, carouselButtons(p1));
        if (set >= 0)
        {
            startSet(set);
            bordersValid = false;
            paceFrame(true);
        }
        break;
    }
    case State::Failed:
#if FRENS_ATTRACT_APP
        // Attract mode: the reason on screen for a few seconds, then the
        // loader's next application
        {
            static int attractFailedFrames = 0;
            if (Frens::attractActive() && ++attractFailedFrames >= 5 * 60)
                Frens::attractNext();
        }
#endif
        if (p1 & TM_PAD_START)
        {
            enterSets();
            bordersValid = false;
        }
        else
            ArcadeUi::settingsLine();
        break;
    case State::NoSets:
#if FRENS_ATTRACT_APP
        if (Frens::attractActive())
            Frens::attractNext(); // nothing to show
#endif
        ArcadeUi::settingsLine(NO_SETS_MORE);
        break;
    }

    if (settings.flags.displayFrameRate)
    {
        uint64_t now = Frens::time_us();
        uint64_t dt = now - lastFrameUs;
        lastFrameUs = now;
        if (dt > 0)
            fps = (uint32_t)((1000000 + dt / 2) / dt);
    }
}

int main()
{
    // The clock is fixed (see TM_CLOCKFREQ_KHZ): with the two limits equal
    // there is nothing to choose; initAll() reconciles the setting with
    // FlashParams.
    Frens::setOverclockLimits(TM_CLOCKFREQ_KHZ, TM_CLOCKFREQ_KHZ, TM_VOLTAGE, TM_VOLTAGE);
    Frens::setClocksAndStartStdio(TM_CLOCKFREQ_KHZ, TM_VOLTAGE);

    printf("==========================================================================================\n");
    printf("picoTMNT %s\n", SWVERSION);
    printf("Build date: %s %s\n", __DATE__, __TIME__);
    printf("HW_CONFIG=%d  HSTX=%d  CPU freq: %lu kHz\n", HW_CONFIG, HSTX, (unsigned long)(clock_get_hz(clk_sys) / 1000));
    printf("==========================================================================================\n");

#if TM_FRAME_STATS
    statsStartCounter();
#endif
    FrensSettings::initSettings(FrensSettings::ARCADE);
    tm_init(TM_FMT_RGB555, SAMPLERATE);

    // No ROM is ever selected through the browser; the sets are read below.
    char dummyRom[FF_MAX_LFN];
    dummyRom[0] = 0;
    clearRestartMark();
    sdOk = Frens::initAll(dummyRom, TM_CLOCKFREQ_KHZ, 0, 0, AUDIOBUFFERSIZE, false, true);

    if (sdOk)
    {
        // loadsettings() inside initAll resets every setting when
        // settings.currentDir does not exist. There is no ROM browser to
        // create it, so make it (FR_EXIST later on is fine) and load again.
        f_mkdir("/roms");
        f_mkdir(ROMROOT);
        f_mkdir(ROMROOT "/TMNT");
        f_mkdir(ROMROOT "/MIA");
        FrensSettings::loadsettings();
    }
    // All arcade games share /settings_ARC.dat and with it currentDir. Keep it
    // at /roms/arcade, which every arcade game creates.
    strcpy(settings.currentDir, ROMROOT);
    g_settings_visibility = visibilityList;
    g_available_screen_modes = g_available_screen_modes_ct;
    if (!g_available_screen_modes[static_cast<int>(settings.screenMode)])
        settings.screenMode = ScreenMode::NOSCANLINE_1_1;
    scaleMode8_7_ = Frens::applyScreenMode(settings.screenMode);
    // The saved volume, on the DAC or the PWM output (initAll() sets it as well).
    Frens::setVolume(settings.volumeLevel);

#if WII_PIN_SDA >= 0 and WII_PIN_SCL >= 0
    // after initAll(), so after the DAC: see wiipadPoll()
    if (!wiipad_is_connected())
        wiipad_begin();
#endif

    video_output_set_background_task(soundTask);
    soundOnCore1 = true;
    printf("Sound board on core1\n");

    printf("PSRAM: %s\n", Frens::isPsramEnabled()
                               ? (FlashStore::usePsram() ? "yes" : "yes, not used (FRENS_FLASH_STORE_TEST)")
                               : "no: the games run from flash");
    FlashStore::open();
    startedAfterCopy = FlashStore::takeRestartStart();
    if (startedAfterCopy >= TM_SET_COUNT)
        startedAfterCopy = -1;
    const int copied = startedAfterCopy >= 0 ? storeVariant(startedAfterCopy) : -1;
    if (copied >= 0)
    {
        // the set just copied starts at once, from flash: the card is read
        // for the others when the list is needed (enterSets, Quit game)
        for (int s = 0; s < TM_SET_COUNT; s++)
            available[s] = -1;
        available[startedAfterCopy] = copied;
        navailable = 1;
        flashRoomKB = FlashStore::room() / 1024;
        startSet(startedAfterCopy);
    }
    else
    {
        probeSets();
        if (startedAfterCopy >= 0 && available[startedAfterCopy] >= 0)
            startSet(startedAfterCopy);
        else
        {
            if (startedAfterCopy < 0)
                fromSplash = ArcadeUi::splash();
            enterSets();
        }
    }

    paceFrame(true);
    lastFrameUs = Frens::time_us();
    while (true)
        processPerFrame();
}
