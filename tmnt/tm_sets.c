/*
 * The ROM sets, from MAME's konami/tmnt.cpp. The files are found by size and
 * CRC32 (romload.c), so their names are only for messages.
 *
 * Teenage Mutant Ninja Turtles: MAME's tmnt (World, 4 players) and twelve
 * of its clones, which differ only in the four program ROMs of the 68000:
 * the four-player versions tmntu, tmntua, tmntub, tmntuc (US), tmht, tmhta
 * (UK, Teenage Mutant Hero Turtles) and tmntj (Japan), and the two-player
 * versions tmht2p, tmht2pa (UK), tmnt2pj (Japan) and tmnt2po (Oceania). Not
 * offered: tmnta and tmhtb, whose versions are unknown (the loader's mask of
 * files has room for 64), and the bootleg tmntucbl. The priority PROM, which
 * the board does not use, is not needed.
 *
 * M.I.A. - Missing in Action: MAME's mia (version T) and mia2 (version S).
 *
 * A file that versions share is listed once, for all of them: the loader
 * matches by CRC and would otherwise find the same file twice. MAME's merged
 * zips hold every version (the clones in subfolders); a split or non-merged
 * set holds one.
 *
 * The DIP switches start at MAME's defaults. A menu offers all of them but
 * flip screen (the flipped picture is not emulated) and the unused ones.
 */
#include "tm.h"

#define N(a) (uint8_t)(sizeof(a) / sizeof((a)[0]))

#define V0 0x001
#define V1 0x002
#define V2 0x004
#define V3 0x008
#define V4 0x010
#define V5 0x020
#define V6 0x040
#define V7 0x080
#define V8 0x100
#define V9 0x200
#define V10 0x400
#define V11 0x800

/* Generated from MAME's ROM_START blocks: ROM_LOAD16_BYTE files go to the
 * even or odd region at half their offset, ROM_LOAD32_WORD and
 * ROM_LOAD32_BYTE files to the region of their lane (A the lowest bytes of
 * each 32-bit word) at their offset within it. */
static const tm_romfile_t files_tmnt[] = {
    {"963e20.g13", 0x1692a6d6, 0x8000, TM_R_SOUND, 1, 0x00000, 0},
    {"963a28.h27", 0xdb4769a8, 0x80000, TM_R_TILES_A, 1, 0x00000, 0},
    {"963a29.k27", 0x8069cd2e, 0x80000, TM_R_TILES_B, 1, 0x00000, 0},
    {"963a17.h4", 0xb5239a44, 0x80000, TM_R_SPRITES_A, 1, 0x00000, 0},
    {"963a15.k4", 0x1f324eed, 0x80000, TM_R_SPRITES_B, 1, 0x00000, 0},
    {"963a18.h6", 0xdd51adef, 0x80000, TM_R_SPRITES_A, 1, 0x80000, 0},
    {"963a16.k6", 0xd4bd9984, 0x80000, TM_R_SPRITES_B, 1, 0x80000, 0},
    {"963a30.g7", 0xabd82680, 0x100, TM_R_PROMS, 1, 0x00000, 0},
    {"963a26.c13", 0xe2ac3063, 0x20000, TM_R_K007232, 1, 0x00000, 0},
    {"963a27.d18", 0x2dfd674b, 0x20000, TM_R_UPD, 1, 0x00000, 0},
    {"963a25.d5", 0xfca078c7, 0x80000, TM_R_TITLE, 1, 0x00000, 0},
    {"963-x23.j17", 0xa9549004, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V0},
    {"963-x24.k17", 0xe5cc9067, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V0},
    {"963-x21.j15", 0x5789cf92, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V0},
    {"963-x22.k15", 0x0a74e277, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V0},
    {"963-r23.j17", 0xa7f61195, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V1},
    {"963-r24.k17", 0x661e056a, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V1},
    {"963-r21.j15", 0xde047bb6, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V1},
    {"963-r22.k15", 0xd86a0888, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V1},
    {"963-n23.j17", 0x388c333f, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V2},
    {"963-n24.k17", 0xaf3efd63, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V2},
    {"963-j21.j15", 0x7bee9fe8, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V2 | V3},
    {"963-j22.k15", 0x2efed09f, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V2 | V3},
    {"963-j23.j17", 0xf77314e2, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V3},
    {"963-j24.k17", 0x47f662d3, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V3},
    {"963-h23.j17", 0x718086e1, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V4},
    {"963-h24.k17", 0x2f7d66e1, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V4},
    {"963-h21.j15", 0x1944641e, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V4},
    {"963-h22.k15", 0x50ce5512, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V4},
    {"963-f23.j17", 0x9cb5e461, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V5},
    {"963-f24.k17", 0x2d902fab, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V5},
    {"963-f21.j15", 0x9fa25378, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V5},
    {"963-f22.k15", 0x2127ee53, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V5},
    {"963-s23.j17", 0xb5af7eee, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V6},
    {"963-s24.k17", 0xbcb8ce8b, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V6},
    {"963-s21.j15", 0x0b88bfa6, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V6},
    {"963-s22.k15", 0x44ce6d4b, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V6},
    {"963_223.j17", 0x0d34a5ff, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V7},
    {"963_224.k17", 0x2fd453f2, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V7},
    {"963_221.j15", 0xfa8e25fd, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V7},
    {"963_222.k15", 0xca437a4f, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V7},
    {"963-u23.j17", 0x58bec748, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V8},
    {"963-u24.k17", 0xdce87c8d, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V8},
    {"963-u21.j15", 0xabce5ead, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V8},
    {"963-u22.k15", 0x4ecc8d6b, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V8},
    {"963-_23.j17", 0x8698061a, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V9},
    {"963-_24.k17", 0x4036c075, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V9},
    {"963-_21.j15", 0xddcc979c, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V9},
    {"963-_22.k15", 0x71a38d27, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V9},
    {"963-123.j17", 0x6a3527c9, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V10},
    {"963-124.k17", 0x2c4bfa15, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V10},
    {"963-121.j15", 0x4181b733, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V10},
    {"963-122.k15", 0xc64eb5ff, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V10},
    {"tmnt123.j17", 0x2d905183, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V11},
    {"tmnt124.k17", 0xe0125352, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V11},
    {"tmnt21.j15", 0x12deeafb, 0x10000, TM_R_MAIN_EVEN, 1, 0x20000, V11},
    {"tmnt22.k15", 0xaec4f1c3, 0x10000, TM_R_MAIN_ODD, 1, 0x20000, V11},
}; /* 58 files */
static const tm_romfile_t files_mia[] = {
    {"808e03.f4", 0x3d93a7cd, 0x8000, TM_R_SOUND, 1, 0x00000, 0},
    {"808e12.f28", 0xd62f1fde, 0x10000, TM_R_TILES_A, 1, 0x00000, 0},
    {"808e13.h28", 0x1fa708f4, 0x10000, TM_R_TILES_B, 1, 0x00000, 0},
    {"808e22.i28", 0x73d758f6, 0x10000, TM_R_TILES_C, 1, 0x00000, 0},
    {"808e23.k28", 0x8ff08b21, 0x10000, TM_R_TILES_D, 1, 0x00000, 0},
    {"808d17.j4", 0xd1299082, 0x80000, TM_R_SPRITES_A, 1, 0x00000, 0},
    {"808d15.h4", 0x2b22a6b6, 0x80000, TM_R_SPRITES_B, 1, 0x00000, 0},
    {"808d01.d4", 0xfd4d37c0, 0x20000, TM_R_K007232, 1, 0x00000, 0},
    {"808t20.h17", 0x6f0acb1d, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V0},
    {"808t21.j17", 0x42a30416, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V0},
    {"808s20.h17", 0xcaa2897f, 0x20000, TM_R_MAIN_EVEN, 1, 0x00000, V1},
    {"808s21.j17", 0x3d892ffb, 0x20000, TM_R_MAIN_ODD, 1, 0x00000, V1},
}; /* 13 files */

#define DIP_HELP(text) text ". Saving restarts game"
#define DIP(label, text, port, mask, names, values) {label, DIP_HELP(text), port, mask, N(values), names, values}

/* The four-player cabinets: one coinage for every slot */
static const char *const coinage4_names[] = {
    "1 coin, 1 credit",  "1 coin, 2 credits", "1 coin, 3 credits", "1 coin, 4 credits",
    "1 coin, 5 credits", "1 coin, 6 credits", "1 coin, 7 credits", "2 coins, 1 credit",
    "2 coins, 3 credits", "2 coins, 5 credits", "3 coins, 1 credit", "3 coins, 2 credits",
    "3 coins, 4 credits", "4 coins, 1 credit", "4 coins, 3 credits", "5 coins, 1 credit"};
static const uint8_t coinage4_values[] = {0x0f, 0x0e, 0x0d, 0x0c, 0x0b, 0x0a, 0x09, 0x08,
                                          0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x00};

/* KONAMI_COINAGE_LOC: coin A in the low nibble, coin B in the high one; the
 * value 0 is free play in slot A and no credit in slot B */
static const char *const coin_a_names[] = {
    "1 coin, 1 credit",  "1 coin, 2 credits", "1 coin, 3 credits", "1 coin, 4 credits",
    "1 coin, 5 credits", "1 coin, 6 credits", "1 coin, 7 credits", "2 coins, 1 credit",
    "2 coins, 3 credits", "2 coins, 5 credits", "3 coins, 1 credit", "3 coins, 2 credits",
    "3 coins, 4 credits", "4 coins, 1 credit", "4 coins, 3 credits", "Free play"};
static const uint8_t coin_a_values[] = {0x0f, 0x0e, 0x0d, 0x0c, 0x0b, 0x0a, 0x09, 0x08,
                                        0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x00};
static const char *const coin_b_names[] = {
    "1 coin, 1 credit",  "1 coin, 2 credits", "1 coin, 3 credits", "1 coin, 4 credits",
    "1 coin, 5 credits", "1 coin, 6 credits", "1 coin, 7 credits", "2 coins, 1 credit",
    "2 coins, 3 credits", "2 coins, 5 credits", "3 coins, 1 credit", "3 coins, 2 credits",
    "3 coins, 4 credits", "4 coins, 1 credit", "4 coins, 3 credits", "No credit"};
static const uint8_t coin_b_values[] = {0xf0, 0xe0, 0xd0, 0xc0, 0xb0, 0xa0, 0x90, 0x80,
                                        0x70, 0x60, 0x50, 0x40, 0x30, 0x20, 0x10, 0x00};

static const char *const difficulty_names[] = {"Easy", "Normal", "Difficult", "Very difficult"};
static const uint8_t difficulty_values[] = {0x60, 0x40, 0x20, 0x00};

static const char *const tmnt_lives_names[] = {"1", "2", "3", "5"};
static const uint8_t tmnt_lives_values[] = {0x03, 0x02, 0x01, 0x00};

static const char *const mia_lives_names[] = {"2", "3", "5", "7"};
static const uint8_t mia_lives_values[] = {0x03, 0x02, 0x01, 0x00};

static const char *const mia_bonus_names[] = {"30k, every 80k", "50k, every 100k", "50k only", "100k only"};
static const uint8_t mia_bonus_values[] = {0x18, 0x10, 0x08, 0x00};

static const char *const off_on_names[] = {"OFF", "ON"};
static const uint8_t demo_values[] = {0x80, 0x00};
static const uint8_t service_values[] = {0x04, 0x00};

#define TMNT_DIPS                                                                                          \
    DIP("Lives", "Lives at start", TM_DIP_DSW2, 0x03, tmnt_lives_names, tmnt_lives_values),                \
        DIP("Difficulty", "Game difficulty", TM_DIP_DSW2, 0x60, difficulty_names, difficulty_values),      \
        DIP("Demo sounds", "Sound in attract", TM_DIP_DSW2, 0x80, off_on_names, demo_values),     \
        DIP("Service mode", "Board test mode", TM_DIP_DSW3, 0x04, off_on_names, service_values)

static const tm_dip_t dips_tmnt4[] = {
    DIP("Coinage", "Coins per credit", TM_DIP_DSW1, 0x0f, coinage4_names, coinage4_values),
    TMNT_DIPS,
};

static const tm_dip_t dips_tmnt2[] = {
    DIP("Coin A", "Coin slot 1", TM_DIP_DSW1, 0x0f, coin_a_names, coin_a_values),
    DIP("Coin B", "Coin slot 2", TM_DIP_DSW1, 0xf0, coin_b_names, coin_b_values),
    TMNT_DIPS,
};

static const tm_dip_t dips_mia[] = {
    DIP("Coin A", "Coin slot 1", TM_DIP_DSW1, 0x0f, coin_a_names, coin_a_values),
    /* without "No credit": in M.I.A. it turns both slots off */
    {"Coin B", DIP_HELP("Coin slot 2"), TM_DIP_DSW1, 0xf0, 15, coin_b_names, coin_b_values},
    DIP("Lives", "Lives at start", TM_DIP_DSW2, 0x03, mia_lives_names, mia_lives_values),
    DIP("Bonus life", "Extra lives", TM_DIP_DSW2, 0x18, mia_bonus_names, mia_bonus_values),
    DIP("Difficulty", "Game difficulty", TM_DIP_DSW2, 0x60, difficulty_names, difficulty_values),
    DIP("Demo sounds", "Sound in attract", TM_DIP_DSW2, 0x80, off_on_names, demo_values),
    DIP("Service mode", "Board test mode", TM_DIP_DSW3, 0x04, off_on_names, service_values),
};

const tm_set_info_t tm_sets[TM_SET_COUNT] = {
    [TM_SET_TMNT] =
        {
            .title = "Teenage Mutant Ninja Turtles",
            .folder = "TMNT",
            .mameset = "tmnt",
            .variant_set = {"tmnt", "tmntu", "tmntua", "tmntub", "tmntuc", "tmht", "tmhta", "tmntj", "tmht2p",
                            "tmht2pa", "tmnt2pj", "tmnt2po"},
            .variant_name = {"World 4 Players, version X", "US 4 Players, version R", "US 4 Players, version N",
                             "US 4 Players, version J", "US 4 Players, version H", "UK 4 Players, version F",
                             "UK 4 Players, version S", "Japan 4 Players, version 2", "UK 2 Players, version U",
                             "UK 2 Players", "Japan 2 Players, version 1", "Oceania 2 Players"},
            .nvariants = 12,
            .files = files_tmnt,
            .nfiles = N(files_tmnt),
            .region_size =
                {
                    [TM_R_MAIN_EVEN] = 0x30000,
                    [TM_R_MAIN_ODD] = 0x30000,
                    [TM_R_SOUND] = 0x8000,
                    [TM_R_TILES_A] = 0x80000,
                    [TM_R_TILES_B] = 0x80000,
                    [TM_R_SPRITES_A] = 0x100000,
                    [TM_R_SPRITES_B] = 0x100000,
                    [TM_R_PROMS] = 0x100,
                    [TM_R_K007232] = 0x20000,
                    [TM_R_UPD] = 0x20000,
                    [TM_R_TITLE] = 0x80000,
                },
            /* 1 coin 1 credit; 2 lives, normal, demo sounds on; flip and
             * service off. Bits not defined read 0, the unused switches 1. */
            .dsw = {0xff, 0x5e, 0xff},
        },
    [TM_SET_MIA] =
        {
            .title = "M.I.A. - Missing in Action",
            .folder = "MIA",
            .mameset = "mia",
            .variant_set = {"mia", "mia2"},
            .variant_name = {"version T", "version S"},
            .nvariants = 2,
            .files = files_mia,
            .nfiles = N(files_mia),
            .region_size =
                {
                    [TM_R_MAIN_EVEN] = 0x20000,
                    [TM_R_MAIN_ODD] = 0x20000,
                    [TM_R_SOUND] = 0x8000,
                    [TM_R_TILES_A] = 0x10000,
                    [TM_R_TILES_B] = 0x10000,
                    [TM_R_TILES_C] = 0x10000,
                    [TM_R_TILES_D] = 0x10000,
                    [TM_R_SPRITES_A] = 0x80000,
                    [TM_R_SPRITES_B] = 0x80000,
                    [TM_R_K007232] = 0x20000,
                },
            /* 1 coin 1 credit in both slots; 3 lives, bonus at 50k only,
             * difficult (the US factory settings), demo sounds on; flip,
             * the VRAM check and service off */
            .dsw = {0xff, 0x2e, 0x0f},
        },
};

const char *tm_variant_title(tm_set_id_t set, int variant)
{
    if (set == TM_SET_TMNT && (variant == 5 || variant == 6 || variant == 8 || variant == 9))
        return "Teenage Mutant Hero Turtles";
    return tm_sets[set].title;
}

int tm_variant_4p(tm_set_id_t set, int variant)
{
    return set == TM_SET_TMNT && variant < 8;
}

const tm_dip_t *tm_variant_dips(tm_set_id_t set, int variant, int *count)
{
    if (set == TM_SET_MIA)
    {
        *count = N(dips_mia);
        return dips_mia;
    }
    if (tm_variant_4p(set, variant))
    {
        *count = N(dips_tmnt4);
        return dips_tmnt4;
    }
    *count = N(dips_tmnt2);
    return dips_tmnt2;
}

void tm_dip_defaults(tm_set_id_t set, int variant, uint8_t *ports)
{
    (void)variant;
    for (int p = 0; p < TM_DIP_PORTS; p++)
        ports[p] = tm_sets[set].dsw[p];
}

int tm_dip_choice(const tm_dip_t *d, const uint8_t *ports)
{
    for (int c = 0; c < d->count; c++)
        if ((ports[d->port] & d->mask) == d->values[c])
            return c;
    return -1;
}

void tm_dip_select(const tm_dip_t *d, uint8_t *ports, int choice)
{
    ports[d->port] = (uint8_t)((ports[d->port] & ~d->mask) | d->values[choice]);
}

tm_files_t tm_variant_files(tm_set_id_t set, int v)
{
    const tm_set_info_t *s = &tm_sets[set];
    tm_files_t m = 0;
    for (int i = 0; i < s->nfiles; i++)
        if (!s->files[i].variants || (s->files[i].variants & (1u << v)))
            m |= (tm_files_t)1 << i;
    return m;
}

int tm_variant_found(tm_set_id_t set, tm_files_t found)
{
    for (int v = 0; v < tm_sets[set].nvariants; v++)
    {
        const tm_files_t need = tm_variant_files(set, v);
        if ((found & need) == need)
            return v;
    }
    return -1;
}

int tm_variant_nearest(tm_set_id_t set, tm_files_t found)
{
    int best = 0, best_missing = 1000;
    for (int v = 0; v < tm_sets[set].nvariants; v++)
    {
        const tm_files_t missing = tm_variant_files(set, v) & ~found;
        const int n = __builtin_popcountll(missing);
        if (n < best_missing)
        {
            best_missing = n;
            best = v;
        }
    }
    return best;
}
