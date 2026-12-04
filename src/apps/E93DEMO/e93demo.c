/* DESCRIPTION: E93 Graphics Demo Application Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// An application of E93 that shows the graphics library (user/gfx.h) in
// the shell's video mode: RUN \APPS\E93DEMO. In a text mode it uses the
// default graphics mode of the display. A key ends it, and the kernel
// sets the shell's mode again.

#include "../../user/e93.h"
#include "../../user/gfx.h"

// The panels of the demo: 3 columns and 2 rows
#define PANEL_COLUMNS 3
#define PANEL_ROWS    2

struct panel
{
    int x;
    int y;
    int width;
    int height;
};

static int minimum(int first, int second)
{
    return (first < second) ? first : second;
}

// Appends a number to text
static void add_number(char * text, int * length, int number)
{
    char digits[12];
    int count = 0;

    do
    {
        digits[count++] = (char) ('0' + number % 10);
        number /= 10;
    } while (number > 0);

    while (count > 0)
    {
        text[(*length)++] = digits[--count];
    }

    text[*length] = '\0';
}

static void add_text(char * text, int * length, const char * part)
{
    while (*part != '\0')
    {
        text[(*length)++] = *part++;
    }

    text[*length] = '\0';
}

static int text_width(const char * text, const struct e93_gfx_info * info)
{
    int count = 0;

    while (text[count] != '\0')
    {
        count++;
    }

    return count * info->char_width;
}

static void centered_text(int center_x, int y, const char * text, int color, const struct e93_gfx_info * info)
{
    e93_gfx_text(center_x - text_width(text, info) / 2, y, text, color, E93_GFX_NO_BACKGROUND);
}

// Points in all colors, scattered by a linear congruential generator
static void draw_points(const struct panel * area)
{
    uint32_t seed = 93;

    for (int i = 0; i < 300; i++)
    {
        seed = seed * 1103515245u + 12345u;
        int x = area->x + (int) ((seed >> 8) % (uint32_t) area->width);
        seed = seed * 1103515245u + 12345u;
        int y = area->y + (int) ((seed >> 8) % (uint32_t) area->height);

        e93_gfx_pixel(x, y, 1 + i % 15);
    }
}

// Lines from the bottom left corner to the top and right edges
static void draw_lines(const struct panel * area)
{
    int left = area->x;
    int bottom = area->y + area->height - 1;
    int right = area->x + area->width - 1;
    int color = 9;

    for (int x = left; x <= right; x += 8)
    {
        e93_gfx_line(left, bottom, x, area->y, color);
        color = (color == 15) ? 9 : color + 1;
    }

    for (int y = area->y; y <= bottom; y += 8)
    {
        e93_gfx_line(left, bottom, right, y, color);
        color = (color == 15) ? 9 : color + 1;
    }
}

// Rectangles within one another, and a filled one in the middle
static void draw_rectangles(const struct panel * area)
{
    int color = 1;
    int step = 4;
    int inset = 0;

    while (area->width - 2 * inset > 4 * step && area->height - 2 * inset > 4 * step)
    {
        e93_gfx_rect(area->x + inset, area->y + inset, area->width - 2 * inset, area->height - 2 * inset, color);
        color = (color == 15) ? 1 : color + 1;
        inset += step;
    }

    e93_gfx_fill_rect(area->x + inset, area->y + inset, area->width - 2 * inset, area->height - 2 * inset,
                      E93_COLOR_YELLOW);
}

// Circles around one center, and a filled one in the middle
static void draw_circles(const struct panel * area)
{
    int cx = area->x + area->width / 2;
    int cy = area->y + area->height / 2;
    int radius = minimum(area->width, area->height) / 2 - 1;
    int color = 10;

    for (int r = radius; r > radius / 3; r -= 4)
    {
        e93_gfx_circle(cx, cy, r, color);
        color = (color == 15) ? 10 : color + 1;
    }

    e93_gfx_fill_circle(cx, cy, radius / 3, E93_COLOR_LIGHT_RED);
}

// An ellipse, a filled one within it, and a tall one across them
static void draw_ellipses(const struct panel * area)
{
    int cx = area->x + area->width / 2;
    int cy = area->y + area->height / 2;
    int rx = area->width / 2 - 1;
    int ry = area->height / 2 - 1;

    e93_gfx_ellipse(cx, cy, rx, ry, E93_COLOR_LIGHT_CYAN);
    e93_gfx_fill_ellipse(cx, cy, rx * 2 / 3, ry / 2, E93_COLOR_MAGENTA);
    e93_gfx_ellipse(cx, cy, rx / 4, ry, E93_COLOR_YELLOW);
}

// Arcs of circles and of an ellipse, and a circle with a slice left out
static void draw_arcs(const struct panel * area)
{
    int cx = area->x + area->width / 2;
    int cy = area->y + area->height / 2;
    int radius = minimum(area->width, area->height) / 2 - 1;
    int mouth = radius / 3;

    // A quarter of a circle in each direction, in four colors
    e93_gfx_arc(cx, cy, radius, 0, 90, E93_COLOR_LIGHT_GREEN);
    e93_gfx_arc(cx, cy, radius, 90, 180, E93_COLOR_LIGHT_BLUE);
    e93_gfx_arc(cx, cy, radius, 180, 270, E93_COLOR_LIGHT_RED);
    e93_gfx_arc(cx, cy, radius, 270, 360, E93_COLOR_YELLOW);

    // Half of an ellipse, the top one
    e93_gfx_ellipse_arc(cx, cy, radius * 3 / 4, radius / 2, 0, 180, E93_COLOR_WHITE);

    // A circle open on its right, with the two lines of the opening
    e93_gfx_arc(cx, cy, mouth, 30, 330, E93_COLOR_YELLOW);
    e93_gfx_line(cx, cy, cx + mouth * 7 / 8, cy - mouth / 2, E93_COLOR_YELLOW);
    e93_gfx_line(cx, cy, cx + mouth * 7 / 8, cy + mouth / 2, E93_COLOR_YELLOW);
}

int main(void)
{
    struct e93_gfx_info info;

    if (e93_gfx_info(&info) < 0)
    {
        e93_print("E93DEMO: the video mode is not known.\n", ERROR_COLOR);
        return 1;
    }

    if (!info.graphics)
    {
        if (e93_gfx_set_mode(E93_GFX_DEFAULT_MODE) < 0 || e93_gfx_info(&info) < 0 || !info.graphics)
        {
            e93_print("E93DEMO: the display has no graphics mode.\n", ERROR_COLOR);
            return 1;
        }
    }

    int width = info.width;
    int height = info.height;
    int line = info.char_height;
    char text[80];
    int length = 0;

    e93_gfx_clear(E93_COLOR_BLACK);

    // The title and the mode
    // With two colors the blue bar is white: the title is black on it
    int title_color = (info.colors == 2) ? E93_COLOR_BLACK : E93_COLOR_WHITE;

    e93_gfx_fill_rect(0, 0, width, line + 4, E93_COLOR_BLUE);
    centered_text(width / 2, 2, "E93 Graphics Demo", title_color, &info);

    add_text(text, &length, "Mode ");
    add_number(text, &length, info.mode);
    add_text(text, &length, ": ");
    add_number(text, &length, width);
    add_text(text, &length, "x");
    add_number(text, &length, height);
    add_text(text, &length, ", ");
    add_number(text, &length, info.colors);
    add_text(text, &length, " colors");
    centered_text(width / 2, line + 6, text, E93_COLOR_LIGHT_GRAY, &info);

    // The 16 colors at the bottom, and the line that ends the demo
    int bar_height = line;
    int bar_y = height - line - 2 - bar_height - 2;

    for (int color = 0; color < 16; color++)
    {
        int left = width * color / 16;

        e93_gfx_fill_rect(left, bar_y, width * (color + 1) / 16 - left, bar_height, color);
    }

    e93_gfx_rect(0, bar_y - 1, width, bar_height + 2, E93_COLOR_DARK_GRAY);
    centered_text(width / 2, height - line - 1, "Press any key to return to the shell", E93_COLOR_YELLOW, &info);

    // The panels between them, each with its name above it
    static const char * const names[PANEL_COLUMNS * PANEL_ROWS] = {
        "Points", "Lines", "Rectangles", "Circles", "Ellipses", "Arcs"
    };
    static void (* const drawings[PANEL_COLUMNS * PANEL_ROWS])(const struct panel *) = {
        draw_points, draw_lines, draw_rectangles, draw_circles, draw_ellipses, draw_arcs
    };

    int top = 2 * line + 10;
    int panel_height = (bar_y - 4 - top) / PANEL_ROWS;
    int panel_width = width / PANEL_COLUMNS;

    for (int i = 0; i < PANEL_COLUMNS * PANEL_ROWS; i++)
    {
        int x = (i % PANEL_COLUMNS) * panel_width;
        int y = top + (i / PANEL_COLUMNS) * panel_height;
        struct panel area = {x + 4, y + line + 2, panel_width - 8, panel_height - line - 6};

        e93_gfx_rect(x + 1, y, panel_width - 2, panel_height - 2, E93_COLOR_DARK_GRAY);
        centered_text(x + panel_width / 2, y + 1, names[i], E93_COLOR_WHITE, &info);

        if (area.width > 8 && area.height > 8)
        {
            drawings[i](&area);
        }
    }

    e93_read_char();
    return 0;
}
