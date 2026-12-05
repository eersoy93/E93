/* DESCRIPTION: E93 User-Mode Graphics Library Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "gfx.h"

// The largest coordinate that the calls carry (16 bits, signed)
#define COORDINATE_LIMIT 0x7FFF

static uint32_t system_call(uint32_t number, uint32_t first, uint32_t second, uint32_t third)
{
    uint32_t result;

    asm volatile("int $0x80"
                 : "=a" (result)
                 : "a" (number), "b" (first), "c" (second), "d" (third)
                 : "memory");

    return result;
}

// The clip rectangle, which the kernel has too: the rectangles are cut
// here, so that those outside it need no call, and the text by the kernel
static int clip_set;
static int clip_left;
static int clip_top;
static int clip_right;
static int clip_bottom;

static int call_result(uint32_t result)
{
    return (result == E93_SYS_ERROR) ? -1 : 0;
}

static int absolute(int value)
{
    return (value < 0) ? -value : value;
}

int e93_gfx_info(struct e93_gfx_info * info)
{
    return call_result(system_call(E93_SYS_GFX_INFO, (uint32_t) info, 0, 0));
}

int e93_gfx_set_mode(uint32_t mode)
{
    uint32_t result = system_call(E93_SYS_GFX_SET_MODE, mode, 0, 0);

    // A mode starts without a clip rectangle
    clip_set = 0;
    return (result == E93_SYS_ERROR) ? -1 : (int) result;
}

int e93_gfx_set_clip(int x, int y, int width, int height)
{
    int64_t right = (int64_t) x + width;
    int64_t bottom = (int64_t) y + height;

    // The part that is on the screen, as the calls carry 16 bits
    clip_left = (x > 0) ? x : 0;
    clip_top = (y > 0) ? y : 0;
    clip_right = (right < COORDINATE_LIMIT) ? (int) right : COORDINATE_LIMIT;
    clip_bottom = (bottom < COORDINATE_LIMIT) ? (int) bottom : COORDINATE_LIMIT;

    if (width <= 0 || height <= 0 || clip_right <= clip_left || clip_bottom <= clip_top)
    {
        // Nothing is drawn: the kernel is not asked
        clip_right = clip_left;
        clip_bottom = clip_top;
        clip_set = 1;
        return 0;
    }

    uint32_t result = system_call(E93_SYS_GFX_CLIP, (uint32_t) clip_left | ((uint32_t) clip_top << 16),
                                  (uint32_t) (clip_right - clip_left) | ((uint32_t) (clip_bottom - clip_top) << 16),
                                  0);

    clip_set = (result != E93_SYS_ERROR);
    return call_result(result);
}

int e93_gfx_reset_clip(void)
{
    clip_set = 0;
    return call_result(system_call(E93_SYS_GFX_CLIP, 0, 0, 0));
}

int e93_gfx_get_clip(struct e93_rect * clip)
{
    clip->x = clip_set ? clip_left : 0;
    clip->y = clip_set ? clip_top : 0;
    clip->width = clip_set ? clip_right - clip_left : COORDINATE_LIMIT;
    clip->height = clip_set ? clip_bottom - clip_top : COORDINATE_LIMIT;
    return clip_set;
}

int e93_gfx_fill_rect(int x, int y, int width, int height, int color)
{
    // Nothing left of the screen is drawn: the rectangle starts at 0 at
    // the least, and is cut where the 16 bits of the call end
    int64_t right = (int64_t) x + width;
    int64_t bottom = (int64_t) y + height;

    if (width <= 0 || height <= 0 || right <= 0 || bottom <= 0)
    {
        // Still tell a text mode apart
        return call_result(system_call(E93_SYS_GFX_FILL_RECT, 0, 0, (uint32_t) color));
    }

    if (x < 0)
    {
        x = 0;
    }

    if (y < 0)
    {
        y = 0;
    }

    if (x > COORDINATE_LIMIT)
    {
        x = COORDINATE_LIMIT;
    }

    if (y > COORDINATE_LIMIT)
    {
        y = COORDINATE_LIMIT;
    }

    if (right > COORDINATE_LIMIT)
    {
        right = COORDINATE_LIMIT;
    }

    if (bottom > COORDINATE_LIMIT)
    {
        bottom = COORDINATE_LIMIT;
    }

    if (clip_set)
    {
        // A clip rectangle is set in a graphics mode only: what is
        // outside it needs no call
        x = (x > clip_left) ? x : clip_left;
        y = (y > clip_top) ? y : clip_top;
        right = (right < clip_right) ? right : clip_right;
        bottom = (bottom < clip_bottom) ? bottom : clip_bottom;

        if (right <= x || bottom <= y)
        {
            return 0;
        }
    }

    width = (right > x) ? (int) (right - x) : 0;
    height = (bottom > y) ? (int) (bottom - y) : 0;

    return call_result(system_call(E93_SYS_GFX_FILL_RECT, (uint32_t) x | ((uint32_t) y << 16),
                                   (uint32_t) width | ((uint32_t) height << 16), (uint32_t) color));
}

int e93_gfx_clear(int color)
{
    return e93_gfx_fill_rect(0, 0, COORDINATE_LIMIT, COORDINATE_LIMIT, color);
}

int e93_gfx_pixel(int x, int y, int color)
{
    return e93_gfx_fill_rect(x, y, 1, 1, color);
}

int e93_gfx_hline(int x, int y, int width, int color)
{
    return e93_gfx_fill_rect(x, y, width, 1, color);
}

int e93_gfx_vline(int x, int y, int height, int color)
{
    return e93_gfx_fill_rect(x, y, 1, height, color);
}

int e93_gfx_rect(int x, int y, int width, int height, int color)
{
    if (width <= 2 || height <= 2)
    {
        return e93_gfx_fill_rect(x, y, width, height, color);
    }

    e93_gfx_hline(x, y, width, color);
    e93_gfx_hline(x, y + height - 1, width, color);
    e93_gfx_vline(x, y + 1, height - 2, color);
    return e93_gfx_vline(x + width - 1, y + 1, height - 2, color);
}

// The pixels from (x0, y0) to (x1, y1), which are in one row or column
static int fill_between(int x0, int y0, int x1, int y1, int color)
{
    int left = (x0 < x1) ? x0 : x1;
    int top = (y0 < y1) ? y0 : y1;

    return e93_gfx_fill_rect(left, top, absolute(x1 - x0) + 1, absolute(y1 - y0) + 1, color);
}

int e93_gfx_line(int x0, int y0, int x1, int y1, int color)
{
    int dx = absolute(x1 - x0);
    int dy = absolute(y1 - y0);
    int step_x = (x0 < x1) ? 1 : -1;
    int step_y = (y0 < y1) ? 1 : -1;
    int steep = dy > dx;

    // Bresenham's algorithm: error follows the distance of the pixels from
    // the line. The pixels that follow one another in a row (or in a
    // column, when the line is steep) are filled with one call.
    int error = dx - dy;
    int x = x0;
    int y = y0;
    int run_x = x0;
    int run_y = y0;
    int result = 0;

    while (x != x1 || y != y1)
    {
        int doubled = 2 * error;
        int next_x = x;
        int next_y = y;

        if (doubled > -dy)
        {
            error -= dy;
            next_x += step_x;
        }

        if (doubled < dx)
        {
            error += dx;
            next_y += step_y;
        }

        if (steep ? (next_x != x) : (next_y != y))
        {
            result = fill_between(run_x, run_y, x, y, color);
            run_x = next_x;
            run_y = next_y;
        }

        x = next_x;
        y = next_y;
    }

    return (fill_between(run_x, run_y, x, y, color) < 0 || result < 0) ? -1 : 0;
}

// The integer square root of a value, a bit of the root at a time
static uint32_t square_root(uint64_t value)
{
    uint64_t root = 0;
    uint64_t bit = (uint64_t) 1 << 62;

    while (bit > value)
    {
        bit >>= 2;
    }

    while (bit != 0)
    {
        if (value >= root + bit)
        {
            value -= root + bit;
            root = (root >> 1) + bit;
        }
        else
        {
            root >>= 1;
        }

        bit >>= 2;
    }

    return (uint32_t) root;
}

// The half width of an ellipse at the height of half_steps / 2 pixels from
// its center, rounded: rx * sqrt(1 - h^2 / ry^2) = rx * sqrt(4 ry^2 -
// half_steps^2) / (2 ry)
static int half_width(int rx, int ry, int half_steps)
{
    int64_t inside = 4 * (int64_t) ry * ry - (int64_t) half_steps * half_steps;

    if (ry == 0 || inside <= 0)
    {
        return 0;
    }

    uint32_t root = square_root((uint64_t) rx * (uint64_t) rx * (uint64_t) inside);

    return (int) ((root + (uint32_t) ry) / (2 * (uint32_t) ry));
}

// The tangents of 0.5, 1.5, ..., 44.5 degrees, times 4096
static const uint16_t half_degree_tangents[45] = {
    36, 107, 179, 251, 322, 394, 467, 539, 612, 685, 759, 833, 908, 983, 1059, 1136, 1213, 1291, 1371, 1450,
    1531, 1613, 1697, 1781, 1867, 1954, 2042, 2132, 2224, 2317, 2413, 2510, 2609, 2711, 2815, 2922, 3031, 3143,
    3258, 3376, 3498, 3624, 3753, 3887, 4025
};

// The angle (0-45 degrees, rounded) whose tangent is small / large
static int octant_angle(uint32_t small, uint32_t large)
{
    uint32_t tangent = small * 4096 / large;
    int angle = 0;

    while (angle < 45 && tangent >= half_degree_tangents[angle])
    {
        angle++;
    }

    return angle;
}

// The angle in degrees (0-359) of a pixel at dx to the right and up above
// the center, counterclockwise from the right
static int pixel_angle(int dx, int up)
{
    uint32_t across = (uint32_t) absolute(dx);
    uint32_t height = (uint32_t) absolute(up);

    if (across == 0 && height == 0)
    {
        return 0;
    }

    int angle = (height <= across) ? octant_angle(height, across) : 90 - octant_angle(across, height);

    if (dx < 0)
    {
        angle = 180 - angle;
    }

    if (up < 0)
    {
        angle = 360 - angle;
    }

    return angle % 360;
}

// What an ellipse draws: its outline, its inside too, or a part of its
// outline from start degrees on through sweep more
struct curve
{
    int cx;
    int cy;
    int color;
    int filled;
    int whole;
    int start;
    int sweep;
    int result;
};

static void curve_fill(struct curve * curve, int x, int y, int width)
{
    if (width > 0 && e93_gfx_fill_rect(x, y, width, 1, curve->color) < 0)
    {
        curve->result = -1;
    }
}

// Draws the pixels from left to right of a row that the curve has, the
// row's runs of them at a time for an arc
static void curve_span(struct curve * curve, int left, int right, int y)
{
    if (curve->whole)
    {
        curve_fill(curve, left, y, right - left + 1);
        return;
    }

    int run = left;

    for (int x = left; x <= right; x++)
    {
        int angle = pixel_angle(x - curve->cx, curve->cy - y);
        int inside = ((angle - curve->start + 360) % 360) <= curve->sweep;

        if (!inside)
        {
            curve_fill(curve, run, y, x - run);
            run = x + 1;
        }
    }

    curve_fill(curve, run, y, right + 1 - run);
}

// A row of the curve, the height above and below the center: the pixels
// from inner to outer from the center on both sides (or all from -outer
// to outer when inner is 0)
static void curve_row(struct curve * curve, int height, int inner, int outer)
{
    for (int side = 0; side < ((height == 0) ? 1 : 2); side++)
    {
        int y = (side == 0) ? curve->cy - height : curve->cy + height;

        if (curve->filled || inner == 0)
        {
            curve_span(curve, curve->cx - outer, curve->cx + outer, y);
        }
        else
        {
            curve_span(curve, curve->cx - outer, curve->cx - inner, y);
            curve_span(curve, curve->cx + inner, curve->cx + outer, y);
        }
    }
}

// Row y of an ellipse has the pixels whose distance from the center is
// between the half widths at the heights y + 1/2 and y - 1/2, where the
// curve goes through the row: the rows touch one another, also where the
// curve is steep.
static int draw_ellipse(struct curve * curve, int rx, int ry)
{
    if (rx < 0 || ry < 0)
    {
        return -1;
    }

    curve->result = 0;

    for (int y = 0; y <= ry; y++)
    {
        int outer = (y == 0) ? rx : half_width(rx, ry, 2 * y - 1);
        int inner = half_width(rx, ry, 2 * y + 1);

        // The pixels of the next row, and those within, are left out
        inner = (inner < outer) ? inner + 1 : outer;
        curve_row(curve, y, inner, outer);
    }

    return curve->result;
}

static int ellipse(int cx, int cy, int rx, int ry, int color, int filled)
{
    struct curve curve = {cx, cy, color, filled, 1, 0, 0, 0};

    return draw_ellipse(&curve, rx, ry);
}

int e93_gfx_ellipse(int cx, int cy, int rx, int ry, int color)
{
    return ellipse(cx, cy, rx, ry, color, 0);
}

int e93_gfx_fill_ellipse(int cx, int cy, int rx, int ry, int color)
{
    return ellipse(cx, cy, rx, ry, color, 1);
}

int e93_gfx_circle(int cx, int cy, int radius, int color)
{
    return ellipse(cx, cy, radius, radius, color, 0);
}

int e93_gfx_fill_circle(int cx, int cy, int radius, int color)
{
    return ellipse(cx, cy, radius, radius, color, 1);
}

int e93_gfx_fill_ellipse_pie(int cx, int cy, int rx, int ry, int start_angle, int end_angle, int color)
{
    struct curve curve = {cx, cy, color, 1, 0, 0, 0, 0};

    curve.start = ((start_angle % 360) + 360) % 360;
    curve.sweep = (((end_angle - start_angle) % 360) + 360) % 360;
    curve.whole = (end_angle - start_angle >= 360 || end_angle - start_angle <= -360);

    return draw_ellipse(&curve, rx, ry);
}

int e93_gfx_fill_pie(int cx, int cy, int radius, int start_angle, int end_angle, int color)
{
    return e93_gfx_fill_ellipse_pie(cx, cy, radius, radius, start_angle, end_angle, color);
}

int e93_gfx_ellipse_arc(int cx, int cy, int rx, int ry, int start_angle, int end_angle, int color)
{
    struct curve curve = {cx, cy, color, 0, 0, 0, 0, 0};

    curve.start = ((start_angle % 360) + 360) % 360;
    curve.sweep = (((end_angle - start_angle) % 360) + 360) % 360;
    curve.whole = (end_angle - start_angle >= 360 || end_angle - start_angle <= -360);

    return draw_ellipse(&curve, rx, ry);
}

int e93_gfx_arc(int cx, int cy, int radius, int start_angle, int end_angle, int color)
{
    return e93_gfx_ellipse_arc(cx, cy, radius, radius, start_angle, end_angle, color);
}

int e93_gfx_text_length(const char * text)
{
    int cells = 0;

    for (; *text != '\0'; text++)
    {
        uint8_t byte = (uint8_t) *text;

        // Not the control characters, and not the bytes that go on with
        // a character of UTF-8 (10xxxxxx)
        if (byte >= 0x20 && (byte & 0xC0) != 0x80)
        {
            cells++;
        }
    }

    return cells;
}

int e93_gfx_text(int x, int y, const char * text, int foreground, int background)
{
    uint32_t colors = (uint32_t) (foreground & 0xFF) | ((uint32_t) (background & 0xFF) << 8);

    if (background == E93_GFX_NO_BACKGROUND)
    {
        colors |= E93_GFX_TRANSPARENT;
    }

    if (x < -COORDINATE_LIMIT || x > COORDINATE_LIMIT || y < -COORDINATE_LIMIT || y > COORDINATE_LIMIT)
    {
        return 0;
    }

    // Below, or to the right of, the clip rectangle (or it is empty)
    if (clip_set && (clip_right <= clip_left || x >= clip_right || y >= clip_bottom))
    {
        return 0;
    }

    return call_result(system_call(E93_SYS_GFX_TEXT, ((uint32_t) x & 0xFFFF) | ((uint32_t) y << 16),
                                   (uint32_t) text, colors));
}
