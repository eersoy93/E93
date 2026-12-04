/* DESCRIPTION: E93 IBM Professional Graphics Controller Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PGC_H
#define PGC_H

#include "video_decode.h"
#include "../libc/boolean.h"

#include <stdint.h>

// The IBM Professional Graphics Controller (PGC): a 640x480 screen with
// 256 colors that is drawn with commands, which the host writes into the
// shared memory at 0xC6000. It also has a CGA emulation; while a PGC mode
// is set, the PGC's own screen is shown.

struct pgc_info
{
    uint8_t version_major;     // The firmware version of the shared memory
    uint8_t version_minor;
};

// Looks for a PGC: its firmware answers a warm restart of the shared
// memory. FALSE without a PGC.
boolean pgc_detect(struct pgc_info * info);

// Shows the PGC's own screen, loads the console colors and clears it.
// FALSE if the PGC does not take the commands.
boolean pgc_set_mode(const struct video_mode * mode);

// Shows the screen of the CGA emulation again
void pgc_leave(void);

// The cursor is one of VGA_CURSOR_ (vga.h)
void pgc_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor);
void pgc_fill(uint8_t color);

// Fills a rectangle, which is on the screen, with a palette index
void pgc_fill_rect(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint8_t color);

#endif
