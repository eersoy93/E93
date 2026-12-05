/* DESCRIPTION: E93 User-Mode Graphics Library Shapes Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The shapes and the pictures of the graphics library that are drawn
// with its rectangles and lines (gfx.c): polygons, thick lines, rounded
// rectangles, curves, patterns and pictures.

#include "gfx.h"

// The parts that a Bezier curve is drawn in, a power of two
#define BEZIER_STEPS 32
#define BEZIER_SHIFT 15   // BEZIER_STEPS cubed is 1 << BEZIER_SHIFT

static int minimum(int first, int second)
{
    return (first < second) ? first : second;
}

static int maximum(int first, int second)
{
    return (first > second) ? first : second;
}

// The largest number whose square is not more than the value
static uint32_t square_root(uint32_t value)
{
    uint32_t low = 0;
    uint32_t high = 65535;

    while (low < high)
    {
        uint32_t middle = (low + high + 1) / 2;

        if (middle * middle <= value)
        {
            low = middle;
        }
        else
        {
            high = middle - 1;
        }
    }

    return low;
}

// The rows from first to last (the columns too, with the names changed)
// that the clip rectangle has, so that nothing is worked out for the others
static void clip_range(int * first, int * last, int clip_start, int clip_size)
{
    *first = maximum(*first, clip_start);
    *last = minimum(*last, clip_start + clip_size - 1);
}

int e93_gfx_polyline(const struct e93_point * points, int count, int color)
{
    int result = 0;

    if (count == 1)
    {
        return e93_gfx_pixel(points[0].x, points[0].y, color);
    }

    for (int i = 0; i + 1 < count; i++)
    {
        result = e93_gfx_line(points[i].x, points[i].y, points[i + 1].x, points[i + 1].y, color);
    }

    return result;
}

int e93_gfx_polygon(const struct e93_point * points, int count, int color)
{
    int result = e93_gfx_polyline(points, count, color);

    if (count > 2)
    {
        result = e93_gfx_line(points[count - 1].x, points[count - 1].y, points[0].x, points[0].y, color);
    }

    return result;
}

int e93_gfx_fill_polygon(const struct e93_point * points, int count, int color)
{
    if (count < 3 || count > E93_GFX_POLYGON_POINTS)
    {
        return (count > 0 && count < 3) ? e93_gfx_polyline(points, count, color) : -1;
    }

    int top = points[0].y;
    int bottom = points[0].y;
    struct e93_rect clip;

    for (int i = 1; i < count; i++)
    {
        top = minimum(top, points[i].y);
        bottom = maximum(bottom, points[i].y);
    }

    e93_gfx_get_clip(&clip);
    clip_range(&top, &bottom, clip.y, clip.height);

    for (int y = top; y <= bottom; y++)
    {
        // Where the edges cross the row: an edge has its upper end and
        // not its lower one, so that a corner between two edges counts
        // once when they go on, and twice or not at all when they turn
        int crossings[E93_GFX_POLYGON_POINTS];
        int crossing_count = 0;

        for (int i = 0; i < count; i++)
        {
            const struct e93_point * upper = &points[i];
            const struct e93_point * lower = &points[(i + 1) % count];

            if (upper->y > lower->y)
            {
                const struct e93_point * other = upper;

                upper = lower;
                lower = other;
            }

            if (y < upper->y || y >= lower->y)
            {
                continue;
            }

            int height = lower->y - upper->y;
            int along = (y - upper->y) * (lower->x - upper->x);

            // Rounded to the nearest pixel, on either side of zero
            int x = upper->x + ((along >= 0) ? (along + height / 2) / height : -((-along + height / 2) / height));
            int place = crossing_count++;

            // Kept in order from the left
            while (place > 0 && crossings[place - 1] > x)
            {
                crossings[place] = crossings[place - 1];
                place--;
            }

            crossings[place] = x;
        }

        for (int i = 0; i + 1 < crossing_count; i += 2)
        {
            e93_gfx_hline(crossings[i], y, crossings[i + 1] - crossings[i] + 1, color);
        }
    }

    // The edges themselves, so that the shape is that of e93_gfx_polygon()
    return e93_gfx_polygon(points, count, color);
}

int e93_gfx_triangle(int x0, int y0, int x1, int y1, int x2, int y2, int color)
{
    struct e93_point points[3] = {{x0, y0}, {x1, y1}, {x2, y2}};

    return e93_gfx_polygon(points, 3, color);
}

int e93_gfx_fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2, int color)
{
    struct e93_point points[3] = {{x0, y0}, {x1, y1}, {x2, y2}};

    return e93_gfx_fill_polygon(points, 3, color);
}

int e93_gfx_thick_line(int x0, int y0, int x1, int y1, int thickness, int color)
{
    int dx = x1 - x0;
    int dy = y1 - y0;

    if (thickness <= 1)
    {
        return e93_gfx_line(x0, y0, x1, y1, color);
    }

    if (dx == 0 || dy == 0)
    {
        // A rectangle around the line
        int before = (thickness - 1) / 2;

        return e93_gfx_fill_rect(minimum(x0, x1) - ((dx == 0) ? before : 0),
                                 minimum(y0, y1) - ((dx == 0 && dy != 0) ? 0 : before),
                                 (dx == 0) ? thickness : maximum(dx, -dx) + 1,
                                 (dx == 0 && dy != 0) ? maximum(dy, -dy) + 1 : thickness, color);
    }

    // The four corners are half of the thickness from the ends, across
    // the line: (-dy, dx) is across it, and as long as the line is
    int length = (int) square_root((uint32_t) dx * (uint32_t) dx + (uint32_t) dy * (uint32_t) dy);
    int before = thickness / 2;
    int after = thickness - 1 - before;
    struct e93_point points[4] = {
        {x0 - (-dy * before) / length, y0 - (dx * before) / length},
        {x1 - (-dy * before) / length, y1 - (dx * before) / length},
        {x1 + (-dy * after) / length, y1 + (dx * after) / length},
        {x0 + (-dy * after) / length, y0 + (dx * after) / length},
    };

    return e93_gfx_fill_polygon(points, 4, color);
}

// How far the row of a rounded corner starts from the side: row 0 is the
// outermost one of the radius rows of the corner
static int corner_inset(int radius, int row)
{
    // The row is this many half pixels from the center of the circle
    uint32_t halves = (uint32_t) (2 * (radius - row) - 1);
    uint32_t across = square_root(4 * (uint32_t) radius * (uint32_t) radius - halves * halves);

    return radius - (int) ((across + 1) / 2);
}

static int fit_radius(int width, int height, int radius)
{
    radius = minimum(radius, minimum(width, height) / 2);
    return minimum(maximum(radius, 0), 16383);
}

int e93_gfx_fill_round_rect(int x, int y, int width, int height, int radius, int color)
{
    if (width <= 0 || height <= 0)
    {
        return e93_gfx_fill_rect(x, y, width, height, color);
    }

    radius = fit_radius(width, height, radius);

    for (int row = 0; row < radius; row++)
    {
        int inset = corner_inset(radius, row);

        e93_gfx_hline(x + inset, y + row, width - 2 * inset, color);
        e93_gfx_hline(x + inset, y + height - 1 - row, width - 2 * inset, color);
    }

    return e93_gfx_fill_rect(x, y + radius, width, height - 2 * radius, color);
}

int e93_gfx_round_rect(int x, int y, int width, int height, int radius, int color)
{
    if (width <= 2 || height <= 2)
    {
        return e93_gfx_fill_rect(x, y, width, height, color);
    }

    radius = fit_radius(width, height, radius);

    // A row of a corner goes from where it starts to where the row
    // outside it started, so that the rows touch
    int outside = radius;

    for (int row = 0; row < radius; row++)
    {
        int inset = corner_inset(radius, row);
        int length = (row == 0) ? radius - inset : maximum(outside - inset, 1);
        int top = y + row;
        int bottom = y + height - 1 - row;

        e93_gfx_hline(x + inset, top, length, color);
        e93_gfx_hline(x + width - inset - length, top, length, color);
        e93_gfx_hline(x + inset, bottom, length, color);
        e93_gfx_hline(x + width - inset - length, bottom, length, color);
        outside = inset;
    }

    // The straight sides between the corners
    e93_gfx_hline(x + radius, y, width - 2 * radius, color);
    e93_gfx_hline(x + radius, y + height - 1, width - 2 * radius, color);
    e93_gfx_vline(x, y + radius, height - 2 * radius, color);
    return e93_gfx_vline(x + width - 1, y + radius, height - 2 * radius, color);
}

// Every other pixel of a row or a column, those whose x + y is even
static void dotted_run(int x, int y, int length, int down, int color)
{
    for (int i = (x + y) & 1; i < length; i += 2)
    {
        e93_gfx_pixel(down ? x : x + i, down ? y + i : y, color);
    }
}

int e93_gfx_dotted_rect(int x, int y, int width, int height, int color)
{
    if (width <= 0 || height <= 0)
    {
        return e93_gfx_fill_rect(x, y, width, height, color);
    }

    dotted_run(x, y, width, 0, color);
    dotted_run(x, y + height - 1, width, 0, color);
    dotted_run(x, y, height, 1, color);
    dotted_run(x + width - 1, y, height, 1, color);

    // The pixels above are drawn only if the mode is a graphics mode
    return e93_gfx_fill_rect(x, y, 0, 0, color);
}

int e93_gfx_bezier(const struct e93_point * points, int color)
{
    int last_x = points[0].x;
    int last_y = points[0].y;
    int result = 0;

    for (int step = 1; step <= BEZIER_STEPS; step++)
    {
        // The weights of the four points at step / BEZIER_STEPS of the
        // way (the terms of ((1 - t) + t) cubed), which add up to
        // BEZIER_STEPS cubed
        int64_t left = BEZIER_STEPS - step;
        int64_t weights[4] = {left * left * left, 3 * left * left * step, 3 * left * step * step,
                              (int64_t) step * step * step};
        int64_t x = (int64_t) 1 << (BEZIER_SHIFT - 1);
        int64_t y = (int64_t) 1 << (BEZIER_SHIFT - 1);

        for (int i = 0; i < 4; i++)
        {
            x += weights[i] * points[i].x;
            y += weights[i] * points[i].y;
        }

        int next_x = (int) (x >> BEZIER_SHIFT);
        int next_y = (int) (y >> BEZIER_SHIFT);

        result = e93_gfx_line(last_x, last_y, next_x, next_y, color);
        last_x = next_x;
        last_y = next_y;
    }

    return result;
}

// What a picture is drawn from: a row of it gives the color of a pixel,
// or E93_GFX_NO_COLOR for one that is not drawn
struct picture
{
    const uint8_t * data;
    int x;
    int y;
    int row_bytes;
    int foreground;
    int background;
    int kind;
};

enum
{
    PICTURE_PATTERN,
    PICTURE_BITS,
    PICTURE_BYTES
};

static int picture_color(const struct picture * picture, int x, int y)
{
    switch (picture->kind)
    {
        case PICTURE_PATTERN:
            return (picture->data[y & 7] & (0x80 >> (x & 7))) ? picture->foreground : picture->background;

        case PICTURE_BITS:
        {
            int column = x - picture->x;
            uint8_t byte = picture->data[(y - picture->y) * picture->row_bytes + column / 8];

            return (byte & (0x80 >> (column % 8))) ? picture->foreground : picture->background;
        }

        default:
        {
            int pixel = picture->data[(y - picture->y) * picture->row_bytes + (x - picture->x)];

            return (pixel == picture->background) ? E93_GFX_NO_COLOR : pixel;
        }
    }
}

// Draws the part of the picture that the clip rectangle has, the pixels
// of one color that follow one another in a row with one call
static int draw_picture(const struct picture * picture, int width, int height)
{
    struct e93_rect clip;
    int left = picture->x;
    int right = picture->x + width - 1;
    int top = picture->y;
    int bottom = picture->y + height - 1;

    e93_gfx_get_clip(&clip);
    clip_range(&left, &right, clip.x, clip.width);
    clip_range(&top, &bottom, clip.y, clip.height);

    for (int y = top; y <= bottom; y++)
    {
        int run = left;
        int run_color = E93_GFX_NO_COLOR;

        for (int x = left; x <= right + 1; x++)
        {
            int color = (x <= right) ? picture_color(picture, x, y) : E93_GFX_NO_COLOR;

            if (x <= right && color == run_color)
            {
                continue;
            }

            if (run_color != E93_GFX_NO_COLOR)
            {
                e93_gfx_fill_rect(run, y, x - run, 1, run_color);
            }

            run = x;
            run_color = color;
        }
    }

    // Whether the mode is a graphics mode
    return e93_gfx_fill_rect(picture->x, picture->y, 0, 0, 0);
}

int e93_gfx_pattern_rect(int x, int y, int width, int height, const uint8_t * pattern, int foreground,
                         int background)
{
    struct picture picture = {pattern, x, y, 1, foreground, background, PICTURE_PATTERN};

    return draw_picture(&picture, width, height);
}

int e93_gfx_bitmap(int x, int y, int width, int height, const uint8_t * bits, int foreground, int background)
{
    struct picture picture = {bits, x, y, (width + 7) / 8, foreground, background, PICTURE_BITS};

    return draw_picture(&picture, width, height);
}

int e93_gfx_image(int x, int y, int width, int height, const uint8_t * pixels, int transparent)
{
    struct picture picture = {pixels, x, y, width, 0, transparent, PICTURE_BYTES};

    return draw_picture(&picture, width, height);
}
