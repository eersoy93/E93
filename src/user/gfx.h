/* DESCRIPTION: E93 User-Mode Graphics Library Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef GFX_H
#define GFX_H

#include <stdint.h>

#include "syscalls.h"

// Graphics for the applications, on any display device that E93 has: the
// kernel fills rectangles and draws text (E93_SYS_GFX_ calls), and this
// library draws points, lines, rectangles, circles, ellipses and arcs
// with them.
//
// The colors are the 16 console colors below; a mode with fewer colors
// (e93_gfx_info's colors) draws the nearest one. Coordinates are pixels
// from the top left corner, and what is off the screen is not drawn.
// When the application ends, the kernel sets the mode that it found
// again, and the console's text is shown again.

#define E93_COLOR_BLACK         0
#define E93_COLOR_BLUE          1
#define E93_COLOR_GREEN         2
#define E93_COLOR_CYAN          3
#define E93_COLOR_RED           4
#define E93_COLOR_MAGENTA       5
#define E93_COLOR_BROWN         6
#define E93_COLOR_LIGHT_GRAY    7
#define E93_COLOR_DARK_GRAY     8
#define E93_COLOR_LIGHT_BLUE    9
#define E93_COLOR_LIGHT_GREEN   10
#define E93_COLOR_LIGHT_CYAN    11
#define E93_COLOR_LIGHT_RED     12
#define E93_COLOR_LIGHT_MAGENTA 13
#define E93_COLOR_YELLOW        14
#define E93_COLOR_WHITE         15

// The background of e93_gfx_text() that is not drawn
#define E93_GFX_NO_BACKGROUND (-1)

// The current mode (struct e93_gfx_info of syscalls.h); 0, or -1
int e93_gfx_info(struct e93_gfx_info * info);

// Sets a video mode (a VIDMODE number), or with E93_GFX_DEFAULT_MODE the
// default graphics mode of the display. Returns the mode number, or -1.
int e93_gfx_set_mode(uint32_t mode);

// The drawing functions return 0, or -1 in a text mode
int e93_gfx_clear(int color);
int e93_gfx_pixel(int x, int y, int color);
int e93_gfx_fill_rect(int x, int y, int width, int height, int color);
int e93_gfx_rect(int x, int y, int width, int height, int color);
int e93_gfx_hline(int x, int y, int width, int color);
int e93_gfx_vline(int x, int y, int height, int color);
int e93_gfx_line(int x0, int y0, int x1, int y1, int color);

// Circles and ellipses around a center, with their radii
int e93_gfx_circle(int cx, int cy, int radius, int color);
int e93_gfx_fill_circle(int cx, int cy, int radius, int color);
int e93_gfx_ellipse(int cx, int cy, int rx, int ry, int color);
int e93_gfx_fill_ellipse(int cx, int cy, int rx, int ry, int color);

// Arcs of a circle or an ellipse, counterclockwise from the start angle to
// the end angle, in degrees: 0 is to the right of the center, 90 above
// it. The angle of a pixel is that of the line from the center to it; an
// end angle 360 or more past the start draws the whole curve.
int e93_gfx_arc(int cx, int cy, int radius, int start_angle, int end_angle, int color);
int e93_gfx_ellipse_arc(int cx, int cy, int rx, int ry, int start_angle, int end_angle, int color);

// Draws UTF-8 text with the console's font (char_width x char_height of
// e93_gfx_info per character) with its top left corner at x, y; the
// background is not drawn with E93_GFX_NO_BACKGROUND
int e93_gfx_text(int x, int y, const char * text, int foreground, int background);

#endif
