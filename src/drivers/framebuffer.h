/* DESCRIPTION: E93 Framebuffer Console Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <stdint.h>

// Draws the text console into packed pixel memory: a linear framebuffer
// (VBE), a window of 64 KB whose bank is chosen by set_bank (XGA), or the
// memory of a CGA, Hercules or Olivetti card, whose scan lines are in two
// or four banks 8 KB apart.
struct framebuffer
{
    volatile uint8_t * base;
    uint32_t pitch;              // Bytes per scan line
    uint8_t line_banks;          // Line y is in bank y % line_banks (1, 2 or 4), 8 KB apart
    uint16_t width;
    uint16_t height;
    uint8_t bpp;                 // 1, 2, 4, 8, 15, 16, 24 or 32
    uint8_t lsb_first;           // 1 and 4 bits: the first pixel in the low bits
    uint8_t char_height;
    uint32_t pixels[16];         // The pixel value of each console color
    void (* set_bank)(uint32_t bank);  // NULL for a linear framebuffer
};

// Starts drawing into the framebuffer; the structure must stay
void framebuffer_use(struct framebuffer * framebuffer);

// The cursor is one of VGA_CURSOR_ (vga.h)
void framebuffer_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor);
void framebuffer_fill(uint8_t color);

// Fills a rectangle, which is on the screen, with the pixel value (not a
// console color)
void framebuffer_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t value);

#endif
