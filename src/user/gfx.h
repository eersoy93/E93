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
// with them (gfx.c), and polygons, rounded rectangles, thick lines,
// curves, patterns and pictures (gfx_shape.c).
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

// A rectangle and a point of the screen
struct e93_rect
{
    int x;
    int y;
    int width;
    int height;
};

struct e93_point
{
    int x;
    int y;
};

// The clip rectangle: everything that is drawn after e93_gfx_set_clip()
// (text too, a part of a character if need be) stays within it, and
// nothing is drawn while it is empty. e93_gfx_reset_clip() gives the whole
// screen again, as a new mode does. e93_gfx_get_clip() writes the
// rectangle (a very large one without a clip) and returns 1 if one is set.
int e93_gfx_set_clip(int x, int y, int width, int height);
int e93_gfx_reset_clip(void);
int e93_gfx_get_clip(struct e93_rect * clip);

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

// The inside of an arc: the slice of a circle or an ellipse between the
// two angles and the center
int e93_gfx_fill_pie(int cx, int cy, int radius, int start_angle, int end_angle, int color);
int e93_gfx_fill_ellipse_pie(int cx, int cy, int rx, int ry, int start_angle, int end_angle, int color);

// Lines from each point to the next one, and with e93_gfx_polygon() from
// the last one back to the first. e93_gfx_fill_polygon() also fills what
// is inside them (inside an odd number of edges, where they cross); it
// takes at most E93_GFX_POLYGON_POINTS points.
#define E93_GFX_POLYGON_POINTS 32

int e93_gfx_polyline(const struct e93_point * points, int count, int color);
int e93_gfx_polygon(const struct e93_point * points, int count, int color);
int e93_gfx_fill_polygon(const struct e93_point * points, int count, int color);
int e93_gfx_triangle(int x0, int y0, int x1, int y1, int x2, int y2, int color);
int e93_gfx_fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2, int color);

// A line that is thickness pixels wide
int e93_gfx_thick_line(int x0, int y0, int x1, int y1, int thickness, int color);

// Rectangles whose corners are quarters of a circle with the radius
int e93_gfx_round_rect(int x, int y, int width, int height, int radius, int color);
int e93_gfx_fill_round_rect(int x, int y, int width, int height, int radius, int color);

// A rectangle of every other pixel (those whose x + y is even), as around
// what has the keyboard
int e93_gfx_dotted_rect(int x, int y, int width, int height, int color);

// A cubic Bezier curve from points[0] to points[3], which the points
// between them pull toward themselves
int e93_gfx_bezier(const struct e93_point * points, int color);

// Fills a rectangle with a pattern of 8x8 pixels, a byte for each row
// with the leftmost pixel in bit 7: the set bits in the foreground color,
// the others in the background color (not drawn with
// E93_GFX_NO_BACKGROUND). The pattern starts at the top left corner of
// the screen, so rectangles next to one another fit together.
int e93_gfx_pattern_rect(int x, int y, int width, int height, const uint8_t * pattern, int foreground,
                         int background);

// A picture of one bit a pixel: the rows from the top, each a whole
// number of bytes with the leftmost pixel in bit 7, drawn as the bits of
// e93_gfx_pattern_rect()
int e93_gfx_bitmap(int x, int y, int width, int height, const uint8_t * bits, int foreground, int background);

// A picture of one byte a pixel, each a color: the rows from the top.
// The pixels of the color transparent are not drawn (E93_GFX_NO_COLOR:
// all are).
#define E93_GFX_NO_COLOR (-1)

int e93_gfx_image(int x, int y, int width, int height, const uint8_t * pixels, int transparent);

// The number of cells that e93_gfx_text() draws for a text (its
// characters, not its bytes)
int e93_gfx_text_length(const char * text);

// Draws UTF-8 text with the console's font (char_width x char_height of
// e93_gfx_info per character) with its top left corner at x, y; the
// background is not drawn with E93_GFX_NO_BACKGROUND
int e93_gfx_text(int x, int y, const char * text, int foreground, int background);

#endif
