/* DESCRIPTION: E93 Display Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef DISPLAY_H
#define DISPLAY_H

#include "video_decode.h"
#include "../libc/boolean.h"

#include <stdint.h>

// The video modes of all devices (VGA, Super VGA, 8514/A and XGA, or an
// MCGA, EGA, CGA or MDA without a VGA) under one numbering, and the console drawing of the current mode. The screen
// driver (screen.h) uses it; the VIDMODE command lists the modes.

struct display_device
{
    boolean found;
    char * name;            // "VGA", "Super VGA", "8514/A", "XGA", "EGA", "CGA", "MDA", "PGC" or "MCGA"
    char summary[64];       // Such as "VBE 3.0, 16 MB", or why it was not looked for
    char details[64];       // Such as "OEM: ...", or empty
};

// Looks for the devices and makes the mode list. The primary device is
// the card that the BIOS uses: VIDEO_DEVICE_VGA (with which the Super VGA,
// 8514/A and XGA are looked for), VIDEO_DEVICE_MCGA, _EGA, _CGA or _MDA, or
// VIDEO_DEVICE_COUNT for none. A VGA with a monochrome display
// (mono_display) gets the grays of the console colors in its color modes.
// The video BIOS is called (Super VGA, the Micro Channel check and the
// EGA), so the Multiboot information must have been read before.
void display_init(uint8_t primary_device, boolean mono_display);

const struct video_mode_list * display_get_modes(void);
const struct display_device * display_get_device(uint8_t device);
boolean display_mono(void);

// The mode to start with: 80x25 text, or 80x25 monochrome text on a
// monochrome display (also on an MDA and on an MCGA or EGA with one)
uint16_t display_default_mode(void);

// Returns the mode with the number, or NULL
const struct video_mode * display_find_mode(int32_t number);

// Sets a mode and clears the screen. On FALSE (the BIOS failed to set a
// Super VGA, MCGA, EGA, CGA or MDA mode), the default mode is set instead.
boolean display_set_mode(uint16_t number);

// The current mode number, or -1 before the first display_set_mode()
int32_t display_current_mode(void);

// The text memory of text modes, also before the first mode (where the
// BIOS data area tells which one the BIOS uses)
volatile uint8_t * display_text_memory(void);

// The index port of the CRT controller of text modes (3D4h or 3B4h)
uint16_t display_crtc_port(void);

// Sets the first and the last scan line of the text mode cursor
void display_set_cursor_shape(uint8_t start, uint8_t end);

// Draws a cell of the console in a graphics mode; the cursor is one of
// VGA_CURSOR_ (vga.h)
void display_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor);
void display_fill(uint8_t color);

// The graphics mode that applications get when they ask for one in a text
// mode: 640x480 of the primary device if it has it (mode 12h on a VGA, or
// mode 11h with a monochrome display), otherwise its first graphics mode;
// -1 if it has none
int32_t display_default_graphics_mode(void);

// How many of the console colors the current graphics mode shows apart
// (2, 4 or 16); the others are drawn in the nearest of them
uint8_t display_color_count(void);

// Fills a rectangle of the current graphics mode with a console color
// (0-15); the rectangle must be on the screen
void display_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint8_t color);

// Moves the picture up by one text row if the device can do it quickly
// (VGA latches, the 8514/A engine); returns FALSE otherwise, and the
// console draws the cells that change instead
boolean display_scroll_up(void);

#endif
