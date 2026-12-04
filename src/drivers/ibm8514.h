/* DESCRIPTION: E93 IBM 8514/A Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef IBM8514_H
#define IBM8514_H

#include "video_decode.h"
#include "../libc/boolean.h"

#include <stdint.h>

// The IBM 8514/A display adapter and its compatibles. It has no window
// into its video memory, so the console is drawn by its drawing engine.
// QEMU does not emulate it; this driver is not tested on real hardware.

// Looks for the adapter. Its ports (xxE8h) are left alone when a serial
// port of the BIOS data area is at 2E8h, which 10-bit ISA decoding
// mixes up with them, or when a PCI device has I/O ports in their 256
// byte blocks. On FALSE, reason says why it was not looked for, or is
// empty if it was not found.
boolean ibm8514_detect(struct ibm8514_info * info, char * reason, uint32_t reason_size);

// Sets a mode of ibm8514_build_modes() and clears the screen
boolean ibm8514_set_mode(const struct video_mode * mode, uint8_t palette_style);

// Gives the display back to the VGA
void ibm8514_leave(void);

// Drawing for the text console; the colors are palette indexes
void ibm8514_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor);
void ibm8514_fill(uint8_t color);

// Moves the picture up by one text row with a bit block transfer
void ibm8514_scroll_up(void);

// Fills a rectangle, which is on the screen, with a palette index
void ibm8514_fill_rect(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint8_t color);

#endif
