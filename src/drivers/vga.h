/* DESCRIPTION: E93 VGA Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VGA_H
#define VGA_H

#include <stdint.h>

// The mode GRUB boots into when its command line has no vga_mode parameter
#define VGA_MODE_DEFAULT 1  // 80x25 text

// The largest text console of all modes (90x60 text)
#define VGA_CONSOLE_COLS_LIMIT 90
#define VGA_CONSOLE_ROWS_LIMIT 60

// How the CPU sees the video memory of a mode
enum vga_memory_model {
    VGA_MEMORY_TEXT = 0,       // Character and attribute pairs at 0xB8000
    VGA_MEMORY_PLANAR_4 = 1,   // 4 bit planes at 0xA0000, 8 pixels per byte (mode 12h)
    VGA_MEMORY_LINEAR_8 = 2,   // One byte per pixel at 0xA0000 (mode 13h)
    VGA_MEMORY_UNCHAINED_8 = 3 // One byte per pixel, 4 pixels per address (Mode X and Y)
};

// The values written to the VGA registers to set a mode
struct vga_registers {
    uint8_t misc_output;
    uint8_t sequencer[5];      // Register 0 (reset) is written by the driver
    uint8_t crtc[25];
    uint8_t graphics[9];
    uint8_t attribute_mode;    // Attribute controller register 10h
    uint8_t attribute_panning; // Attribute controller register 13h
};

struct vga_mode {
    char * name;               // Such as "80x25 text" or "640x480x4"
    char * note;               // Such as "mode 03h", or "" for none
    uint8_t memory_model;      // One of vga_memory_model
    uint16_t width;            // Pixels in graphics modes, columns in text modes
    uint16_t height;           // Pixels in graphics modes, rows in text modes
    uint8_t cols;              // Size of the text console
    uint8_t rows;
    uint8_t char_height;       // Scan lines of a character: 8 or 16
    const struct vga_registers * registers;
};

uint8_t vga_get_mode_count(void);
const struct vga_mode * vga_get_mode(uint8_t index);

// Programs the VGA registers for the mode and clears the video memory.
// Returns 0 if there is no such mode.
uint8_t vga_set_mode(uint8_t index);

// Drawing for the text console in graphics modes; the character is a
// Unicode code point
// The cursor of vga_draw_char()
#define VGA_CURSOR_NONE      0
#define VGA_CURSOR_UNDERLINE 1  // On the last scan line
#define VGA_CURSOR_BLOCK     2  // The whole cell in reverse

void vga_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor);
void vga_fill_screen(uint8_t color);
void vga_scroll_up(void);

#endif
