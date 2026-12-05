/* DESCRIPTION: E93 Application Graphics Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef GRAPHICS_H
#define GRAPHICS_H

#include <stdint.h>

#include "../libc/boolean.h"
#include "../user/syscalls.h"

// The drawing of the applications (the E93_SYS_GFX_ system calls) on any
// display device: rectangles and text in the console colors, clipped to
// the screen.

// The application loader calls these around an application: when it has
// used graphics, the mode that it found is set again at its end, which
// also draws the console's text again
void graphics_program_start(void);
void graphics_program_end(void);

void graphics_info(struct e93_gfx_info * info);

// Whether the current mode is a graphics mode
boolean graphics_active(void);

// Sets a mode (E93_GFX_DEFAULT_MODE: the default graphics mode); returns
// its number, or -1
int32_t graphics_set_mode(uint32_t number);

// Keeps what the application draws from now on (rectangles and text)
// within a rectangle, or on the whole screen again when the width or the
// height is 0; a new mode and a new application start without it. FALSE
// in a text mode.
boolean graphics_set_clip(int32_t x, int32_t y, int32_t width, int32_t height);

// FALSE in a text mode
boolean graphics_fill_rect(int32_t x, int32_t y, int32_t width, int32_t height, uint8_t color);
boolean graphics_draw_text(int32_t x, int32_t y, const char * text, uint8_t foreground, uint8_t background,
                           boolean transparent);

#endif
