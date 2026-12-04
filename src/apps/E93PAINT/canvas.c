/* DESCRIPTION: E93PAINT Canvas Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "canvas.h"

// The pixels per meter of the BMP file (72 dots per inch)
#define BMP_PIXELS_PER_METER 2835

static int absolute(int value)
{
    return (value < 0) ? -value : value;
}

static int smaller(int first, int second)
{
    return (first < second) ? first : second;
}

static int larger(int first, int second)
{
    return (first > second) ? first : second;
}

static int in_clip(const struct canvas * canvas, int x, int y)
{
    return x >= canvas->clip.x && x < canvas->clip.x + canvas->clip.width &&
           y >= canvas->clip.y && y < canvas->clip.y + canvas->clip.height;
}

static void mark_changed(struct canvas * canvas, int x0, int y0, int x1, int y1)
{
    if (canvas->changed_x1 <= canvas->changed_x0)
    {
        canvas->changed_x0 = x0;
        canvas->changed_y0 = y0;
        canvas->changed_x1 = x1;
        canvas->changed_y1 = y1;
        return;
    }

    canvas->changed_x0 = smaller(canvas->changed_x0, x0);
    canvas->changed_y0 = smaller(canvas->changed_y0, y0);
    canvas->changed_x1 = larger(canvas->changed_x1, x1);
    canvas->changed_y1 = larger(canvas->changed_y1, y1);
}

// Sets a pixel that is in the canvas, without marking it
static void put(struct canvas * canvas, int x, int y, uint8_t color)
{
    uint8_t * byte = &canvas->pixels[y * canvas->stride + x / 2];

    if (x & 1)
    {
        *byte = (uint8_t) ((*byte & 0xF0) | (color & 0x0F));
    }
    else
    {
        *byte = (uint8_t) ((*byte & 0x0F) | ((color & 0x0F) << 4));
    }
}

void canvas_set_clip(struct canvas * canvas, int x, int y, int width, int height)
{
    int x1 = smaller(x + width, canvas->width);
    int y1 = smaller(y + height, canvas->height);

    x = larger(x, 0);
    y = larger(y, 0);
    canvas->clip.x = x;
    canvas->clip.y = y;
    canvas->clip.width = larger(x1 - x, 0);
    canvas->clip.height = larger(y1 - y, 0);
}

void canvas_init(struct canvas * canvas, uint8_t * pixels, int width, int height)
{
    canvas->pixels = pixels;
    canvas->width = smaller(larger(width, 0), CANVAS_MAX_WIDTH);
    canvas->height = smaller(larger(height, 0), CANVAS_MAX_HEIGHT);
    canvas->stride = (canvas->width + 1) / 2;
    canvas->changed_x0 = 0;
    canvas->changed_x1 = 0;
    canvas->changed_y0 = 0;
    canvas->changed_y1 = 0;

    for (int i = 0; i < canvas->stride * canvas->height; i++)
    {
        pixels[i] = 0;
    }

    canvas_set_clip(canvas, 0, 0, canvas->width, canvas->height);
    mark_changed(canvas, 0, 0, canvas->width, canvas->height);
}

uint8_t canvas_get(const struct canvas * canvas, int x, int y)
{
    if (x < 0 || y < 0 || x >= canvas->width || y >= canvas->height)
    {
        return 0;
    }

    uint8_t byte = canvas->pixels[y * canvas->stride + x / 2];

    return (x & 1) ? (byte & 0x0F) : (byte >> 4);
}

void canvas_point(struct canvas * canvas, int x, int y, uint8_t color)
{
    if (in_clip(canvas, x, y))
    {
        put(canvas, x, y, color);
        mark_changed(canvas, x, y, x + 1, y + 1);
    }
}

void canvas_fill_rect(struct canvas * canvas, int x, int y, int width, int height, uint8_t color)
{
    int x0 = larger(x, canvas->clip.x);
    int y0 = larger(y, canvas->clip.y);
    int x1 = smaller(x + width, canvas->clip.x + canvas->clip.width);
    int y1 = smaller(y + height, canvas->clip.y + canvas->clip.height);

    if (x1 <= x0 || y1 <= y0)
    {
        return;
    }

    for (int row = y0; row < y1; row++)
    {
        for (int column = x0; column < x1; column++)
        {
            put(canvas, column, row, color);
        }
    }

    mark_changed(canvas, x0, y0, x1, y1);
}

void canvas_line(struct canvas * canvas, int x0, int y0, int x1, int y1, uint8_t color)
{
    // Bresenham's algorithm: the error term tells which of the two next
    // pixels is nearer to the line
    int dx = absolute(x1 - x0);
    int dy = absolute(y1 - y0);
    int step_x = (x0 < x1) ? 1 : -1;
    int step_y = (y0 < y1) ? 1 : -1;
    int error = dx - dy;

    for (;;)
    {
        canvas_point(canvas, x0, y0, color);

        if (x0 == x1 && y0 == y1)
        {
            break;
        }

        int twice = 2 * error;

        if (twice > -dy)
        {
            error -= dy;
            x0 += step_x;
        }

        if (twice < dx)
        {
            error += dx;
            y0 += step_y;
        }
    }
}

void canvas_rect(struct canvas * canvas, int x0, int y0, int x1, int y1, uint8_t color)
{
    int left = smaller(x0, x1);
    int top = smaller(y0, y1);
    int width = absolute(x1 - x0) + 1;
    int height = absolute(y1 - y0) + 1;

    canvas_fill_rect(canvas, left, top, width, 1, color);
    canvas_fill_rect(canvas, left, top + height - 1, width, 1, color);
    canvas_fill_rect(canvas, left, top, 1, height, color);
    canvas_fill_rect(canvas, left + width - 1, top, 1, height, color);
}

void canvas_circle(struct canvas * canvas, int cx, int cy, int radius, uint8_t color)
{
    // The midpoint algorithm: one eighth of the circle is followed from
    // its top (x = 0) while x <= y, and mirrored to the other seven
    int x = 0;
    int y = radius;
    int decision = 1 - radius;

    while (x <= y)
    {
        canvas_point(canvas, cx + x, cy + y, color);
        canvas_point(canvas, cx - x, cy + y, color);
        canvas_point(canvas, cx + x, cy - y, color);
        canvas_point(canvas, cx - x, cy - y, color);
        canvas_point(canvas, cx + y, cy + x, color);
        canvas_point(canvas, cx - y, cy + x, color);
        canvas_point(canvas, cx + y, cy - x, color);
        canvas_point(canvas, cx - y, cy - x, color);

        x++;

        if (decision < 0)
        {
            decision += 2 * x + 1;
        }
        else
        {
            y--;
            decision += 2 * (x - y) + 1;
        }
    }
}

int canvas_distance(int x0, int y0, int x1, int y1)
{
    uint32_t square = (uint32_t) ((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
    uint32_t root = 0;

    // The bits of the root from the highest one that fits
    for (uint32_t bit = 1u << 15; bit != 0; bit >>= 1)
    {
        uint32_t trial = root | bit;

        if (trial * trial <= square)
        {
            root = trial;
        }
    }

    return (int) root;
}

int canvas_flood_fill(struct canvas * canvas, int x, int y, uint8_t color, struct canvas_point * stack,
                      int stack_size)
{
    color &= 0x0F;

    if (!in_clip(canvas, x, y) || canvas_get(canvas, x, y) == color)
    {
        return 1;
    }

    uint8_t old = canvas_get(canvas, x, y);
    int clip_right = canvas->clip.x + canvas->clip.width;
    int clip_bottom = canvas->clip.y + canvas->clip.height;
    int count = 0;
    int complete = 1;

    // A waiting point is the start of a run of the old color; its run is
    // filled from end to end, and the runs of the old color right above
    // and below it wait in turn
    stack[count].x = (int16_t) x;
    stack[count].y = (int16_t) y;
    count++;

    while (count > 0)
    {
        count--;

        int seed_x = stack[count].x;
        int row = stack[count].y;

        if (canvas_get(canvas, seed_x, row) != old)
        {
            continue;
        }

        int left = seed_x;
        int right = seed_x;

        while (left > canvas->clip.x && canvas_get(canvas, left - 1, row) == old)
        {
            left--;
        }

        while (right + 1 < clip_right && canvas_get(canvas, right + 1, row) == old)
        {
            right++;
        }

        for (int column = left; column <= right; column++)
        {
            put(canvas, column, row, color);
        }

        mark_changed(canvas, left, row, right + 1, row + 1);

        for (int next = row - 1; next <= row + 1; next += 2)
        {
            if (next < canvas->clip.y || next >= clip_bottom)
            {
                continue;
            }

            int in_run = 0;

            for (int column = left; column <= right; column++)
            {
                if (canvas_get(canvas, column, next) != old)
                {
                    in_run = 0;
                }
                else if (!in_run)
                {
                    in_run = 1;

                    if (count < stack_size)
                    {
                        stack[count].x = (int16_t) column;
                        stack[count].y = (int16_t) next;
                        count++;
                    }
                    else
                    {
                        complete = 0;
                    }
                }
            }
        }
    }

    return complete;
}

int canvas_take_changes(struct canvas * canvas, struct canvas_rect * rect)
{
    if (canvas->changed_x1 <= canvas->changed_x0)
    {
        return 0;
    }

    rect->x = canvas->changed_x0;
    rect->y = canvas->changed_y0;
    rect->width = canvas->changed_x1 - canvas->changed_x0;
    rect->height = canvas->changed_y1 - canvas->changed_y0;
    canvas->changed_x0 = 0;
    canvas->changed_x1 = 0;
    return 1;
}

uint32_t canvas_bmp_row_size(int width)
{
    // Two pixels a byte, and each row is a number of 4-byte words
    return (((uint32_t) width + 1) / 2 + 3) & ~3u;
}

static void put_le16(uint8_t * bytes, uint32_t value)
{
    bytes[0] = (uint8_t) value;
    bytes[1] = (uint8_t) (value >> 8);
}

static void put_le32(uint8_t * bytes, uint32_t value)
{
    put_le16(bytes, value & 0xFFFF);
    put_le16(bytes + 2, value >> 16);
}

uint32_t canvas_bmp_header(uint8_t * header, int width, int height)
{
    uint32_t image_size = canvas_bmp_row_size(width) * (uint32_t) height;
    uint32_t file_size = CANVAS_BMP_HEADER_SIZE + image_size;

    for (int i = 0; i < CANVAS_BMP_HEADER_SIZE; i++)
    {
        header[i] = 0;
    }

    // The file header
    header[0] = 'B';
    header[1] = 'M';
    put_le32(header + 2, file_size);
    put_le32(header + 10, CANVAS_BMP_HEADER_SIZE);

    // BITMAPINFOHEADER: a positive height puts the bottom row first
    put_le32(header + 14, 40);
    put_le32(header + 18, (uint32_t) width);
    put_le32(header + 22, (uint32_t) height);
    put_le16(header + 26, 1);           // Planes
    put_le16(header + 28, 4);           // Bits a pixel
    put_le32(header + 30, 0);           // Not compressed
    put_le32(header + 34, image_size);
    put_le32(header + 38, BMP_PIXELS_PER_METER);
    put_le32(header + 42, BMP_PIXELS_PER_METER);
    put_le32(header + 46, 16);          // Colors in the palette
    put_le32(header + 50, 0);

    // The palette, blue, green, red and 0 each: the console colors, whose
    // bit 3 is the bright one (55h added) and whose dark yellow is brown
    for (int color = 0; color < 16; color++)
    {
        uint8_t bright = (color & 0x08) ? 0x55 : 0x00;
        uint8_t * entry = header + 54 + color * 4;

        entry[0] = (uint8_t) (((color & 0x01) ? 0xAA : 0x00) + bright);
        entry[1] = (uint8_t) ((color == 6) ? 0x55 : ((color & 0x02) ? 0xAA : 0x00) + bright);
        entry[2] = (uint8_t) (((color & 0x04) ? 0xAA : 0x00) + bright);
        entry[3] = 0;
    }

    return file_size;
}

void canvas_bmp_row(const struct canvas * canvas, const struct canvas_rect * area, int row, uint8_t * bytes)
{
    uint32_t size = canvas_bmp_row_size(area->width);
    int y = area->y + area->height - 1 - row;

    for (uint32_t i = 0; i < size; i++)
    {
        bytes[i] = 0;
    }

    for (int column = 0; column < area->width; column++)
    {
        uint8_t color = canvas_get(canvas, area->x + column, y);

        bytes[column / 2] |= (column & 1) ? color : (uint8_t) (color << 4);
    }
}
