/*
 * NEC uPD7759 ADPCM speech processor, after MAME's sound/upd7759.cpp
 * (license BSD-3-Clause, copyright-holders Juergen Buchmueller, Mike
 * Balfour, Howie Cohen, Olivier Galibert, Aaron Giles), in its master
 * (stand-alone) mode only: the chip plays the samples of its own ROM (128 KB
 * at most) by number. Slave mode, where the host CPU feeds the data, is left
 * out: TMNT does not use it.
 *
 * MAME's chip makes a stream at clock / 4 and resamples it; here the state
 * machine runs at the output rate, which holds the chip's sample between its
 * steps as MAME's stream does.
 */
#ifndef UPD7759_H
#define UPD7759_H

#include <stdint.h>

typedef struct
{
    const uint8_t *rom;
    uint32_t rom_mask;

    /* the clock against the output rate: 12.20 clocks per output sample */
    uint32_t pos, step;

    uint8_t fifo_in;   /* the data port */
    uint8_t reset;     /* /RESET, 1 = running */
    uint8_t start;     /* /ST */
    uint8_t state;
    int32_t clocks_left;
    uint16_t nibbles_left;
    uint8_t repeat_count;
    int8_t post_drq_state;
    int32_t post_drq_clocks;
    uint8_t req_sample, last_sample;
    uint8_t block_header, sample_rate;
    uint8_t first_valid_header;
    uint8_t drq;
    uint32_t offset, repeat_offset;
    int8_t adpcm_state;
    uint8_t adpcm_data;
    int16_t sample; /* 9 bits and a sign: MAME's full scale is 256 */
} upd7759_t;

void upd7759_init(upd7759_t *u, const uint8_t *rom, uint32_t rom_size, uint32_t clock, uint32_t samplerate);

/* The chip's reset (MAME's device_reset); the pins keep their levels. */
void upd7759_reset(upd7759_t *u);

/* The pins: /RESET (low resets the chip), /ST (a falling edge starts the
 * sample on the data port), the data port. */
void upd7759_reset_w(upd7759_t *u, int state);
void upd7759_start_w(upd7759_t *u, int state);
void upd7759_port_w(upd7759_t *u, uint8_t data);

/* /BUSY: 1 when the chip is idle. */
int upd7759_busy_r(const upd7759_t *u);

/* n output samples of the chip's own scale (+-256 at most), added to out. */
void upd7759_render(upd7759_t *u, int32_t *out, int n);

#endif
