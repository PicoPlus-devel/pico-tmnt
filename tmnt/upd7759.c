/*
 * NEC uPD7759 ADPCM speech processor; see upd7759.h. The state machine,
 * tables and timings are MAME's (upd775x_device::advance_state and
 * sound_stream_update), in stand-alone mode.
 */
#include "upd7759.h"

#include "tm_port.h"

#include <string.h>

#define FRAC_BITS 20
#define FRAC_ONE (1u << FRAC_BITS)

enum
{
    STATE_IDLE,
    STATE_DROP_DRQ,
    STATE_START,
    STATE_FIRST_REQ,
    STATE_LAST_SAMPLE,
    STATE_DUMMY1,
    STATE_ADDR_MSB,
    STATE_ADDR_LSB,
    STATE_DUMMY2,
    STATE_BLOCK_HEADER,
    STATE_NIBBLE_COUNT,
    STATE_NIBBLE_MSN,
    STATE_NIBBLE_LSN
};

static const int16_t TM_RAM_CONST step_table[16][16] = {
    {0, 0, 1, 2, 3, 5, 7, 10, 0, 0, -1, -2, -3, -5, -7, -10},
    {0, 1, 2, 3, 4, 6, 8, 13, 0, -1, -2, -3, -4, -6, -8, -13},
    {0, 1, 2, 4, 5, 7, 10, 15, 0, -1, -2, -4, -5, -7, -10, -15},
    {0, 1, 3, 4, 6, 9, 13, 19, 0, -1, -3, -4, -6, -9, -13, -19},
    {0, 2, 3, 5, 8, 11, 15, 23, 0, -2, -3, -5, -8, -11, -15, -23},
    {0, 2, 4, 7, 10, 14, 19, 29, 0, -2, -4, -7, -10, -14, -19, -29},
    {0, 3, 5, 8, 12, 16, 22, 33, 0, -3, -5, -8, -12, -16, -22, -33},
    {1, 4, 7, 10, 15, 20, 29, 43, -1, -4, -7, -10, -15, -20, -29, -43},
    {1, 4, 8, 13, 18, 25, 35, 53, -1, -4, -8, -13, -18, -25, -35, -53},
    {1, 6, 10, 16, 22, 31, 43, 64, -1, -6, -10, -16, -22, -31, -43, -64},
    {2, 7, 12, 19, 27, 37, 51, 76, -2, -7, -12, -19, -27, -37, -51, -76},
    {2, 9, 16, 24, 34, 46, 64, 96, -2, -9, -16, -24, -34, -46, -64, -96},
    {3, 11, 19, 29, 41, 57, 79, 117, -3, -11, -19, -29, -41, -57, -79, -117},
    {4, 13, 24, 36, 50, 69, 96, 143, -4, -13, -24, -36, -50, -69, -96, -143},
    {4, 16, 29, 44, 62, 85, 118, 175, -4, -16, -29, -44, -62, -85, -118, -175},
    {6, 20, 36, 54, 76, 104, 144, 214, -6, -20, -36, -54, -76, -104, -144, -214},
};

static const int8_t TM_RAM_CONST state_table[16] = {-1, -1, 0, 0, 1, 2, 2, 3, -1, -1, 0, 0, 1, 2, 2, 3};

void upd7759_init(upd7759_t *u, const uint8_t *rom, uint32_t rom_size, uint32_t clock, uint32_t samplerate)
{
    memset(u, 0, sizeof(*u));
    u->rom = rom;
    u->rom_mask = rom_size - 1;
    u->step = (uint32_t)(((uint64_t)clock << FRAC_BITS) / samplerate);
    u->reset = 1;
    u->start = 1;
    upd7759_reset(u);
}

void upd7759_reset(upd7759_t *u)
{
    u->pos = 0;
    u->state = STATE_IDLE;
    u->clocks_left = 0;
    u->nibbles_left = 0;
    u->repeat_count = 0;
    u->post_drq_state = STATE_IDLE;
    u->post_drq_clocks = 0;
    u->req_sample = 0;
    u->last_sample = 0;
    u->block_header = 0;
    u->sample_rate = 0;
    u->first_valid_header = 0;
    u->offset = 0;
    u->repeat_offset = 0;
    u->adpcm_state = 0;
    u->adpcm_data = 0;
    u->sample = 0;
    u->drq = 0;
}

static inline uint8_t TM_HOT(rd)(const upd7759_t *u, uint32_t offset)
{
    return u->rom ? u->rom[offset & u->rom_mask] : 0;
}

static inline void TM_HOT(update_adpcm)(upd7759_t *u, int data)
{
    u->sample = (int16_t)(u->sample + step_table[u->adpcm_state][data]);
    u->adpcm_state = (int8_t)(u->adpcm_state + state_table[data]);
    if (u->adpcm_state < 0)
        u->adpcm_state = 0;
    else if (u->adpcm_state > 15)
        u->adpcm_state = 15;
}

/* MAME's upd775x_device::advance_state, stand-alone */
static void TM_HOT(advance_state)(upd7759_t *u)
{
    switch (u->state)
    {
    case STATE_IDLE:
        u->clocks_left = 4;
        break;

    case STATE_DROP_DRQ:
        u->drq = 0;
        u->clocks_left = u->post_drq_clocks;
        u->state = (uint8_t)u->post_drq_state;
        break;

    case STATE_START:
        u->req_sample = u->fifo_in;
        u->clocks_left = 70;
        u->state = STATE_FIRST_REQ;
        break;

    case STATE_FIRST_REQ:
        u->drq = 1;
        u->clocks_left = 44;
        u->state = STATE_LAST_SAMPLE;
        break;

    case STATE_LAST_SAMPLE:
        u->last_sample = rd(u, 0);
        u->drq = 1;
        u->clocks_left = 28;
        u->state = (u->req_sample > u->last_sample) ? STATE_IDLE : STATE_DUMMY1;
        break;

    case STATE_DUMMY1:
        u->drq = 1;
        u->clocks_left = 32;
        u->state = STATE_ADDR_MSB;
        break;

    case STATE_ADDR_MSB:
        /* the uPD7759's sample offsets are in words */
        u->offset = (uint32_t)rd(u, u->req_sample * 2 + 5) << 9;
        u->drq = 1;
        u->clocks_left = 44;
        u->state = STATE_ADDR_LSB;
        break;

    case STATE_ADDR_LSB:
        u->offset |= (uint32_t)rd(u, u->req_sample * 2 + 6) << 1;
        u->drq = 1;
        u->clocks_left = 36;
        u->state = STATE_DUMMY2;
        break;

    case STATE_DUMMY2:
        u->offset++;
        u->first_valid_header = 0;
        u->drq = 1;
        u->clocks_left = 36;
        u->state = STATE_BLOCK_HEADER;
        break;

    case STATE_BLOCK_HEADER:
        if (u->repeat_count)
        {
            u->repeat_count--;
            u->offset = u->repeat_offset;
        }
        u->block_header = rd(u, u->offset++);
        u->drq = 1;
        switch (u->block_header & 0xc0)
        {
        case 0x00: /* silence */
            u->clocks_left = 1024 * ((u->block_header & 0x3f) + 1);
            u->state = (u->block_header == 0 && u->first_valid_header) ? STATE_IDLE : STATE_BLOCK_HEADER;
            u->sample = 0;
            u->adpcm_state = 0;
            break;
        case 0x40: /* 256 nibbles */
            u->sample_rate = (uint8_t)((u->block_header & 0x3f) + 1);
            u->nibbles_left = 256;
            u->clocks_left = 36;
            u->state = STATE_NIBBLE_MSN;
            break;
        case 0x80: /* n nibbles */
            u->sample_rate = (uint8_t)((u->block_header & 0x3f) + 1);
            u->clocks_left = 36;
            u->state = STATE_NIBBLE_COUNT;
            break;
        case 0xc0: /* repeat loop */
            u->repeat_count = (uint8_t)((u->block_header & 7) + 1);
            u->repeat_offset = u->offset;
            u->clocks_left = 36;
            u->state = STATE_BLOCK_HEADER;
            break;
        }
        if (u->block_header != 0)
            u->first_valid_header = 1;
        break;

    case STATE_NIBBLE_COUNT:
        u->nibbles_left = (uint16_t)(rd(u, u->offset++) + 1);
        u->drq = 1;
        u->clocks_left = 36;
        u->state = STATE_NIBBLE_MSN;
        break;

    case STATE_NIBBLE_MSN:
        u->adpcm_data = rd(u, u->offset++);
        update_adpcm(u, u->adpcm_data >> 4);
        u->drq = 1;
        u->clocks_left = u->sample_rate * 4;
        if (--u->nibbles_left == 0)
            u->state = STATE_BLOCK_HEADER;
        else
            u->state = STATE_NIBBLE_LSN;
        break;

    case STATE_NIBBLE_LSN:
        update_adpcm(u, u->adpcm_data & 15);
        u->clocks_left = u->sample_rate * 4;
        if (--u->nibbles_left == 0)
            u->state = STATE_BLOCK_HEADER;
        else
            u->state = STATE_NIBBLE_MSN;
        break;
    }

    if (u->drq)
    {
        u->post_drq_state = (int8_t)u->state;
        u->post_drq_clocks = u->clocks_left - 21;
        u->state = STATE_DROP_DRQ;
        u->clocks_left = 21;
    }
}

void upd7759_reset_w(upd7759_t *u, int state)
{
    const uint8_t oldreset = u->reset;
    u->reset = state != 0;
    if (oldreset && !u->reset)
        upd7759_reset(u);
}

void upd7759_start_w(upd7759_t *u, int state)
{
    const uint8_t oldstart = u->start;
    u->start = state != 0;
    if (u->state == STATE_IDLE && oldstart && !u->start && u->reset)
        u->state = STATE_START;
}

void upd7759_port_w(upd7759_t *u, uint8_t data)
{
    u->fifo_in = data;
}

int upd7759_busy_r(const upd7759_t *u)
{
    return u->state == STATE_IDLE;
}

/* MAME's sound_stream_update, a sample of the output at a time */
void TM_HOT(upd7759_render)(upd7759_t *u, int32_t *out, int n)
{
    if (u->state == STATE_IDLE)
        return; /* MAME's stream gives silence */
    int32_t clocks_left = u->clocks_left;
    uint32_t pos = u->pos;
    int32_t sample = u->sample;
    for (int i = 0; i < n; i++)
    {
        out[i] += sample;
        pos += u->step;
        while (pos >= FRAC_ONE)
        {
            int32_t clocks = (int32_t)(pos >> FRAC_BITS);
            if (clocks > clocks_left)
                clocks = clocks_left;
            pos -= (uint32_t)clocks * FRAC_ONE;
            clocks_left -= clocks;
            if (clocks_left == 0)
            {
                advance_state(u);
                if (u->state == STATE_IDLE)
                {
                    u->clocks_left = clocks_left;
                    u->pos = pos;
                    return;
                }
                clocks_left = u->clocks_left;
                sample = u->sample;
            }
        }
    }
    u->clocks_left = clocks_left;
    u->pos = pos;
}
