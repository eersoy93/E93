/* DESCRIPTION: E93 VGA Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VGA_H
#define VGA_H

#include <stdint.h>

#include "video_decode.h"

// The mode GRUB boots into when its command line has no vga_mode parameter
#define VGA_MODE_DEFAULT 1       // 80x25 text
#define VGA_MODE_MONO_DEFAULT 9  // 80x25 monochrome text, for monochrome displays

// The values written to the VGA registers to set a mode
struct vga_registers {
    uint8_t misc_output;       // Bit 0 clear: CRT controller at 3B4h (monochrome)
    uint8_t sequencer[5];      // Register 0 (reset) is written by the driver
    uint8_t crtc[25];
    uint8_t graphics[9];
    uint8_t attribute_mode;    // Attribute controller register 10h
    uint8_t plane_enable;      // Attribute controller register 12h
    uint8_t attribute_panning; // Attribute controller register 13h
};

struct vga_mode {
    char * note;               // Such as "mode 03h", or "" for none
    uint8_t model;             // VIDEO_MODEL_TEXT, _PLANAR, _CHAIN4 or _UNCHAINED
    uint8_t flags;             // VIDEO_FLAG_MONO for the monochrome modes
    uint8_t bpp;               // 0 in text modes
    uint16_t width;            // Pixels in graphics modes, columns in text modes
    uint16_t height;           // Pixels in graphics modes, rows in text modes
    uint8_t cols;              // Size of the text console
    uint8_t rows;
    uint8_t char_height;       // Scan lines of a character: 8 or 16
    uint32_t address;          // The text memory, or the graphics window
    const struct vga_registers * registers;
};

uint8_t vga_get_mode_count(void);
const struct vga_mode * vga_get_mode(uint8_t index);

// Programs the VGA registers for the mode, clears the video memory and
// loads the palette in the style (VIDEO_PALETTE_ of video_decode.h).
// Returns 0 if there is no such mode.
uint8_t vga_set_mode(uint8_t index, uint8_t palette_style);

// The index port of the CRT controller: 3D4h, or 3B4h when the
// Miscellaneous Output Register selects the monochrome addresses
uint16_t vga_crtc_port(void);

// Loads the first 16 DAC entries in the style (VIDEO_PALETTE_)
void vga_load_palette(uint8_t style);

// Points the 16 palette registers to the first 16 DAC entries
void vga_set_identity_palette(void);

// Draws the console of a planar 4 or 1 bit graphics mode that the video
// BIOS has set (a Super VGA mode) with the VGA registers, as in mode 12h
void vga_use_planar_surface(uint16_t width, uint16_t height, uint32_t pitch, uint8_t char_height,
                            uint8_t rows);

// The same for a 16 color mode that the BIOS of an EGA has set (0Dh, 0Eh
// or 10h); no register is read
void vga_use_ega_surface(uint16_t width, uint16_t height, uint32_t pitch, uint8_t char_height, uint8_t rows);

// Drawing for the text console in graphics modes; the character is a
// Unicode code point, and the colors of the attribute are palette indexes
// The cursor of vga_draw_char()
#define VGA_CURSOR_NONE      0
#define VGA_CURSOR_UNDERLINE 1  // On the last scan line
#define VGA_CURSOR_BLOCK     2  // The whole cell in reverse

void vga_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor);
void vga_fill_screen(uint8_t color);
void vga_scroll_up(void);

// Fills a rectangle, which is on the screen, with a palette index
void vga_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint8_t color);

// The scan line of a character cell with the cursor (for the other drivers)
uint8_t vga_cell_line_bits(const uint8_t * glyph, uint8_t line, uint8_t height, uint8_t cursor);

#endif
