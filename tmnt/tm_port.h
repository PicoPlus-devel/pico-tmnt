/*
 * Build glue shared by the TMNT core. The core has no Pico
 * dependencies, so the same sources build for the board and for the host
 * harness in hosttest/. On the board the hot paths go to SRAM.
 *
 * So do the tables they read: TM_RAM_DATA, the SDK's __not_in_flash (not
 * merely leaving out const: GCC puts a table that is never written in flash
 * all the same). Flash is read through the XIP cache, which the ROMs in PSRAM
 * and core1's sound code compete for; a table there misses all the time, and
 * each miss waits for the QSPI bus. The same goes for library calls (memset,
 * memcpy, 64-bit division), which live in flash: the hot paths use loops.
 *
 * From pico-contra's ct_port.h (from pico-ddragon's and pico-salamander's).
 */
#ifndef TM_PORT_H
#define TM_PORT_H

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico.h"
#define TM_HOT(f) __not_in_flash_func(f)
#define TM_RAM_DATA __not_in_flash("ra")
/* for const tables: a section of their own, as a read-only and a writable
 * object cannot share one */
#define TM_RAM_CONST __not_in_flash("raro")
#else
#define TM_HOT(f) f
#define TM_RAM_DATA
#define TM_RAM_CONST
#endif

/* The Z80 core (z80.c, 80 KB of code) runs from flash unless the build asks
 * for SRAM. */
#if TM_Z80_IN_SRAM
#define TM_Z80_HOT(f) TM_HOT(f)
#else
#define TM_Z80_HOT(f) f
#endif

#endif
