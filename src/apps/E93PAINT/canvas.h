/* DESCRIPTION: E93PAINT Canvas Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CANVAS_H
#define CANVAS_H

#include <stdint.h>

// The picture of E93PAINT in memory: the 16 console colors, two pixels a
// byte (the left one in the high four bits, as in a 4-bit BMP file). The
// application draws here first and then puts what changed on the screen,
// as E93 has no call that reads the screen. It has no hardware access and
// is tested on the host (tests/test_libc.c).

// The largest picture: the top left 640x480 of a larger mode
#define CANVAS_MAX_WIDTH  640
#define CANVAS_MAX_HEIGHT 480
#define CANVAS_BYTES      (CANVAS_MAX_WIDTH / 2 * CANVAS_MAX_HEIGHT)

struct canvas_rect
{
    int x;
    int y;
    int width;
    int height;
};

struct canvas_point
{
    int16_t x;
    int16_t y;
};

struct canvas
{
    uint8_t * pixels;
    int width;
    int height;
    int stride;                 // Bytes a row
    struct canvas_rect clip;    // Only this part is drawn
    // The part changed since canvas_take_changes(): from x0, y0 up to x1,
    // y1 (not included); empty when x1 is not past x0
    int changed_x0;
    int changed_y0;
    int changed_x1;
    int changed_y1;
};

// A canvas of width x height (at most CANVAS_MAX_) on the pixels, which
// must have room for it; all of it black and drawn
void canvas_init(struct canvas * canvas, uint8_t * pixels, int width, int height);

// The part that the drawing functions below change (cut to the canvas)
void canvas_set_clip(struct canvas * canvas, int x, int y, int width, int height);

// The color of a pixel; 0 outside the canvas
uint8_t canvas_get(const struct canvas * canvas, int x, int y);

void canvas_point(struct canvas * canvas, int x, int y, uint8_t color);
void canvas_fill_rect(struct canvas * canvas, int x, int y, int width, int height, uint8_t color);
void canvas_line(struct canvas * canvas, int x0, int y0, int x1, int y1, uint8_t color);

// The outline of the rectangle with the corners x0, y0 and x1, y1
void canvas_rect(struct canvas * canvas, int x0, int y0, int x1, int y1, uint8_t color);

// The outline of a circle around cx, cy
void canvas_circle(struct canvas * canvas, int cx, int cy, int radius, uint8_t color);

// The distance between two points, rounded down
int canvas_distance(int x0, int y0, int x1, int y1);

// Fills the pixels of the color of x, y that are joined to it (left,
// right, up or down) in the clip with the color. stack has room for
// stack_size points that wait. Returns 1, or 0 if the stack was too small
// and a part may have been left.
int canvas_flood_fill(struct canvas * canvas, int x, int y, uint8_t color, struct canvas_point * stack,
                      int stack_size);

// The part changed since the last call, in rect; returns 0 if nothing
// changed
int canvas_take_changes(struct canvas * canvas, struct canvas_rect * rect);

// A 4-bit BMP file of the part area of the canvas: the header and the
// palette (CANVAS_BMP_HEADER_SIZE bytes), then the rows from the bottom
// up, each canvas_bmp_row_size() bytes
#define CANVAS_BMP_HEADER_SIZE 118

uint32_t canvas_bmp_row_size(int width);

// Writes the header and the palette; returns the size of the file
uint32_t canvas_bmp_header(uint8_t * header, int width, int height);

// Writes the row of the area that is row rows above its bottom
void canvas_bmp_row(const struct canvas * canvas, const struct canvas_rect * area, int row, uint8_t * bytes);

#endif
