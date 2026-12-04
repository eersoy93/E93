/* DESCRIPTION: E93PAINT Paint Application Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// A paint program for E93: RUN \APPS\E93PAINT [file]. It draws with the
// mouse (E93_SYS_MOUSE) in the default graphics mode: the pen, lines,
// rectangles, circles and the fill in the 16 console colors, and saves
// the picture as a 4-bit BMP file (PAINT.BMP without a file). Without a
// mouse, the arrow keys move the pointer, Space clicks and Enter holds the
// button down or lets it go.
//
// E93 has no call that reads the screen, so the picture, the tool bar and
// the palette are drawn into a canvas in memory first (canvas.c), and the
// parts that changed are put on the screen from it: the pointer is drawn
// on the screen only, and the canvas puts back what it hid.

#include "../../user/e93.h"
#include "../../user/gfx.h"
#include "canvas.h"

// The points that wait in a fill; more is needed only for very winding areas
#define FILL_STACK_SIZE 6144

// The pointer is a plus sign of POINTER_ARM pixels around its center
#define POINTER_ARM 5

// How far an arrow key moves the pointer
#define KEY_STEP 4

#define BAR_COLOR      E93_COLOR_LIGHT_GRAY
#define BORDER_COLOR   E93_COLOR_DARK_GRAY
#define TEXT_COLOR     E93_COLOR_BLACK
#define SELECTED_COLOR E93_COLOR_BLUE
#define SELECTED_TEXT  E93_COLOR_WHITE
#define PAPER_COLOR    E93_COLOR_WHITE

#define DEFAULT_FILE "PAINT.BMP"
#define STATUS_SIZE 48

enum action
{
    ACTION_PEN,
    ACTION_LINE,
    ACTION_RECT,
    ACTION_CIRCLE,
    ACTION_FILL,
    ACTION_CLEAR,
    ACTION_SAVE,
    ACTION_QUIT,
    ACTION_COUNT
};

struct button
{
    const char * label;
    const char * short_label;   // For screens narrower than 480 pixels
    int x;
    int width;
};

static struct button buttons[ACTION_COUNT] =
{
    {"Pen", "P", 0, 0},
    {"Line", "L", 0, 0},
    {"Rect", "R", 0, 0},
    {"Circle", "C", 0, 0},
    {"Fill", "F", 0, 0},
    {"Clear", "X", 0, 0},
    {"Save", "S", 0, 0},
    {"Quit", "Q", 0, 0},
};

static uint8_t pixels[CANVAS_BYTES];
static struct canvas_point fill_stack[FILL_STACK_SIZE];
static struct canvas canvas;
static struct e93_gfx_info info;

// The parts of the screen: the tool bar at the top, the palette at the
// bottom and the picture between them
static int short_labels;
static int bar_height;
static struct canvas_rect picture;
static int palette_y;
static int swatch_width;
static int color_box_x;
static int status_x;

static int tool = ACTION_PEN;
static uint8_t color = E93_COLOR_BLACK;
static char status[STATUS_SIZE];

// The pointer and the buttons held
static int pointer_x;
static int pointer_y;
static uint8_t held;
static int pointer_shown;
static int key_held;

// The pen draws from the last point while the button is held; the line,
// the rectangle and the circle take a first point and then a second one
static int pen_down;
static int pen_x;
static int pen_y;
static int anchor_set;
static int anchor_x;
static int anchor_y;

static char file_path[E93_ARGUMENTS_SIZE];

static int text_length(const char * text)
{
    int length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    return length;
}

// Appends text to buffer, which holds size bytes
static void append(char * buffer, int size, const char * text)
{
    int length = text_length(buffer);

    while (*text != '\0' && length < size - 1)
    {
        buffer[length++] = *text++;
    }

    buffer[length] = '\0';
}

static void set_status(const char * first, const char * second)
{
    status[0] = '\0';
    append(status, STATUS_SIZE, first);
    append(status, STATUS_SIZE, second);
}

static int overlaps(const struct canvas_rect * rect, int x, int y, int width, int height)
{
    return rect->x < x + width && x < rect->x + rect->width && rect->y < y + height && y < rect->y + rect->height;
}

static const char * button_label(int index)
{
    return short_labels ? buttons[index].short_label : buttons[index].label;
}

// The texts are drawn on the screen over the canvas, which has only their
// backgrounds: again whenever a part of them is put back
static void draw_texts(const struct canvas_rect * rect)
{
    for (int i = 0; i < ACTION_COUNT; i++)
    {
        const char * label = button_label(i);
        int x = buttons[i].x + info.char_width;

        if (overlaps(rect, x, 3, text_length(label) * info.char_width, info.char_height))
        {
            e93_gfx_text(x, 3, label, (i == tool) ? SELECTED_TEXT : TEXT_COLOR, E93_GFX_NO_BACKGROUND);
        }
    }

    if (status[0] != '\0' &&
        overlaps(rect, status_x, palette_y + 3, text_length(status) * info.char_width, info.char_height))
    {
        e93_gfx_text(status_x, palette_y + 3, status, TEXT_COLOR, E93_GFX_NO_BACKGROUND);
    }
}

// Puts a part of the canvas on the screen, a run of one color at a time
static void show(const struct canvas_rect * rect)
{
    for (int y = rect->y; y < rect->y + rect->height; y++)
    {
        int start = rect->x;

        while (start < rect->x + rect->width)
        {
            uint8_t run_color = canvas_get(&canvas, start, y);
            int end = start + 1;

            while (end < rect->x + rect->width && canvas_get(&canvas, end, y) == run_color)
            {
                end++;
            }

            e93_gfx_fill_rect(start, y, end - start, 1, run_color);
            start = end;
        }
    }

    draw_texts(rect);
}

static void show_changes(void)
{
    struct canvas_rect rect;

    if (canvas_take_changes(&canvas, &rect))
    {
        show(&rect);
    }
}

static void hide_pointer(void)
{
    if (!pointer_shown)
    {
        return;
    }

    struct canvas_rect row = {pointer_x - POINTER_ARM, pointer_y, 2 * POINTER_ARM + 1, 1};
    struct canvas_rect column = {pointer_x, pointer_y - POINTER_ARM, 1, 2 * POINTER_ARM + 1};

    // Only the part on the screen; what is right of or below the canvas
    // (in a mode larger than 640x480) is black
    if (row.x < 0)
    {
        row.width += row.x;
        row.x = 0;
    }

    if (row.x + row.width > info.width)
    {
        row.width = info.width - row.x;
    }

    if (column.y < 0)
    {
        column.height += column.y;
        column.y = 0;
    }

    if (column.y + column.height > info.height)
    {
        column.height = info.height - column.y;
    }

    show(&row);
    show(&column);
    pointer_shown = 0;
}

// White on the dark colors, black on the light ones
static void show_pointer(void)
{
    uint8_t under = canvas_get(&canvas, pointer_x, pointer_y);
    int light = (under == E93_COLOR_LIGHT_GRAY || under > E93_COLOR_DARK_GRAY);
    int pointer_color = light ? E93_COLOR_BLACK : E93_COLOR_WHITE;

    e93_gfx_fill_rect(pointer_x - POINTER_ARM, pointer_y, 2 * POINTER_ARM + 1, 1, pointer_color);
    e93_gfx_fill_rect(pointer_x, pointer_y - POINTER_ARM, 1, 2 * POINTER_ARM + 1, pointer_color);
    pointer_shown = 1;
}

// The tool bar and the palette are drawn into the canvas too, with the
// clip opened to the whole screen
static void open_clip(void)
{
    canvas_set_clip(&canvas, 0, 0, canvas.width, canvas.height);
}

static void close_clip(void)
{
    canvas_set_clip(&canvas, picture.x, picture.y, picture.width, picture.height);
}

static void draw_button(int index)
{
    open_clip();
    canvas_fill_rect(&canvas, buttons[index].x, 1, buttons[index].width, bar_height - 2,
                     (index == tool) ? SELECTED_COLOR : BAR_COLOR);
    canvas_rect(&canvas, buttons[index].x, 1, buttons[index].x + buttons[index].width - 1, bar_height - 2,
                BORDER_COLOR);
    close_clip();
    show_changes();
}

static void draw_color_box(void)
{
    open_clip();
    canvas_fill_rect(&canvas, color_box_x, palette_y + 3, 2 * swatch_width - 2, info.char_height, color);
    canvas_rect(&canvas, color_box_x, palette_y + 3, color_box_x + 2 * swatch_width - 3,
                palette_y + 2 + info.char_height, TEXT_COLOR);
    close_clip();
    show_changes();
}

static void draw_status(void)
{
    open_clip();
    canvas_fill_rect(&canvas, status_x, palette_y + 3, canvas.width - status_x, info.char_height, BAR_COLOR);
    close_clip();

    // The old text is covered even when nothing else changed
    struct canvas_rect rect;

    if (canvas_take_changes(&canvas, &rect))
    {
        show(&rect);
    }
}

static void change_status(const char * first, const char * second)
{
    set_status(first, second);
    draw_status();
}

static void draw_screen(void)
{
    open_clip();
    canvas_fill_rect(&canvas, 0, 0, canvas.width, bar_height, BAR_COLOR);
    canvas_fill_rect(&canvas, 0, palette_y, canvas.width, canvas.height - palette_y, BAR_COLOR);

    for (int i = 0; i < 16; i++)
    {
        int x = 4 + i * swatch_width;

        canvas_fill_rect(&canvas, x, palette_y + 3, swatch_width - 2, info.char_height, (uint8_t) i);
        canvas_rect(&canvas, x, palette_y + 3, x + swatch_width - 3, palette_y + 2 + info.char_height,
                    BORDER_COLOR);
    }

    canvas_fill_rect(&canvas, picture.x, picture.y, picture.width, picture.height, PAPER_COLOR);
    close_clip();
    show_changes();

    for (int i = 0; i < ACTION_COUNT; i++)
    {
        draw_button(i);
    }

    draw_color_box();
    draw_status();
}

static void layout(void)
{
    short_labels = canvas.width < 480;
    bar_height = info.char_height + 6;
    palette_y = canvas.height - bar_height;
    picture.x = 0;
    picture.y = bar_height;
    picture.width = canvas.width;
    picture.height = palette_y - bar_height;

    int x = 2;

    for (int i = 0; i < ACTION_COUNT; i++)
    {
        buttons[i].x = x;
        buttons[i].width = (text_length(button_label(i)) + 2) * info.char_width;
        x += buttons[i].width + 2;
    }

    // 16 swatches, the box of the current color (two swatches wide) and
    // the status text
    swatch_width = (canvas.width - 8) / 24;
    swatch_width = (swatch_width > 20) ? 20 : swatch_width;
    color_box_x = 4 + 16 * swatch_width + 4;
    status_x = color_box_x + 2 * swatch_width + 4;
}

static void select_tool(int new_tool)
{
    int old_tool = tool;

    tool = new_tool;
    anchor_set = 0;
    draw_button(old_tool);
    draw_button(tool);
    change_status("", "");
}

static void select_color(uint8_t new_color)
{
    color = new_color;
    draw_color_box();
}

// The text of an error of the file calls
static const char * error_text(uint32_t error)
{
    switch (error)
    {
        case E93_FILE_ERROR_READ_ONLY:
            return "Read-only drive.";
        case E93_FILE_ERROR_ACCESS_DENIED:
            return "Read-only file.";
        case E93_FILE_ERROR_DISK_FULL:
        case E93_FILE_ERROR_ROOT_FULL:
        case E93_FILE_ERROR_DIRECTORY_FULL:
            return "The disk is full.";
        case E93_FILE_ERROR_IN_USE:
        case E93_FILE_ERROR_BUSY:
            return "The file is in use.";
        case E93_FILE_ERROR_INVALID_NAME:
        case E93_FILE_ERROR_PATH_TOO_LONG:
        case E93_FILE_ERROR_NOT_FOUND:
        case E93_FILE_ERROR_IS_DIRECTORY:
            return "Invalid file name.";
        case E93_FILE_ERROR_INVALID_DRIVE:
        case E93_FILE_ERROR_NO_DRIVE:
            return "Invalid drive.";
        case E93_FILE_ERROR_NO_MEDIUM:
            return "No disk.";
        default:
            return "Disk error.";
    }
}

// Writes the picture to the file as a 4-bit BMP file, a few rows a call
static void save(void)
{
    static uint8_t buffer[2048];
    uint32_t row_size = canvas_bmp_row_size(picture.width);
    uint32_t handle = e93_open(file_path, E93_OPEN_CREATE | E93_OPEN_TRUNCATE);

    if (e93_is_error(handle))
    {
        change_status("Not saved: ", error_text(handle));
        return;
    }

    canvas_bmp_header(buffer, picture.width, picture.height);

    uint32_t used = CANVAS_BMP_HEADER_SIZE;
    uint32_t result = 0;

    for (int row = 0; row < picture.height && !e93_is_error(result); row++)
    {
        if (used + row_size > sizeof(buffer))
        {
            result = e93_file_write(handle, buffer, used);
            used = 0;
        }

        canvas_bmp_row(&canvas, &picture, row, buffer + used);
        used += row_size;
    }

    if (!e93_is_error(result) && used > 0)
    {
        result = e93_file_write(handle, buffer, used);
    }

    e93_close(handle);

    if (e93_is_error(result))
    {
        change_status("Not saved: ", error_text(result));
    }
    else
    {
        change_status("Saved ", file_path);
    }
}

// Returns 0 when the application ends
static int run_action(int action)
{
    switch (action)
    {
        case ACTION_CLEAR:
            canvas_fill_rect(&canvas, picture.x, picture.y, picture.width, picture.height, PAPER_COLOR);
            anchor_set = 0;
            show_changes();
            return 1;

        case ACTION_SAVE:
            save();
            return 1;

        case ACTION_QUIT:
            return 0;

        default:
            select_tool(action);
            return 1;
    }
}

// The first point of a line, a rectangle or a circle, and then the shape
static void shape_point(int x, int y)
{
    if (!anchor_set)
    {
        anchor_set = 1;
        anchor_x = x;
        anchor_y = y;
        change_status((tool == ACTION_CIRCLE) ? "Click the edge." : "Click the end.", "");
        return;
    }

    anchor_set = 0;

    if (tool == ACTION_LINE)
    {
        canvas_line(&canvas, anchor_x, anchor_y, x, y, color);
    }
    else if (tool == ACTION_RECT)
    {
        canvas_rect(&canvas, anchor_x, anchor_y, x, y, color);
    }
    else
    {
        canvas_circle(&canvas, anchor_x, anchor_y, canvas_distance(anchor_x, anchor_y, x, y), color);
    }

    show_changes();
    change_status("", "");
}

// The left button went down at the pointer. Returns 0 when the
// application ends.
static int press(int x, int y)
{
    if (y < bar_height)
    {
        for (int i = 0; i < ACTION_COUNT; i++)
        {
            if (x >= buttons[i].x && x < buttons[i].x + buttons[i].width)
            {
                return run_action(i);
            }
        }

        return 1;
    }

    if (y >= palette_y)
    {
        if (x >= 4 && x < 4 + 16 * swatch_width && y >= palette_y + 3 && y < palette_y + 3 + info.char_height)
        {
            select_color((uint8_t) ((x - 4) / swatch_width));
        }

        return 1;
    }

    switch (tool)
    {
        case ACTION_PEN:
            pen_down = 1;
            pen_x = x;
            pen_y = y;
            canvas_point(&canvas, x, y, color);
            show_changes();
            break;

        case ACTION_FILL:
            if (!canvas_flood_fill(&canvas, x, y, color, fill_stack, FILL_STACK_SIZE))
            {
                change_status("The area is too complex.", "");
            }

            show_changes();
            break;

        default:
            shape_point(x, y);
            break;
    }

    return 1;
}

// The pointer moved, or the buttons changed. Returns 0 when the
// application ends.
static int pointer_event(int x, int y, uint8_t buttons_now)
{
    uint8_t pressed = (uint8_t) (buttons_now & ~held);
    int going_on = 1;

    hide_pointer();

    if (pen_down && (buttons_now & E93_MOUSE_LEFT) && (x != pointer_x || y != pointer_y))
    {
        canvas_line(&canvas, pen_x, pen_y, x, y, color);
        pen_x = x;
        pen_y = y;
        show_changes();
    }

    pointer_x = x;
    pointer_y = y;
    held = buttons_now;

    if ((buttons_now & E93_MOUSE_LEFT) == 0)
    {
        pen_down = 0;
    }

    if (pressed & E93_MOUSE_LEFT)
    {
        going_on = press(x, y);
    }

    // The right button forgets the first point of a shape
    if ((pressed & E93_MOUSE_RIGHT) && anchor_set)
    {
        anchor_set = 0;
        change_status("", "");
    }

    if (going_on)
    {
        show_pointer();
    }

    return going_on;
}

static int key_buttons(void)
{
    return key_held ? E93_MOUSE_LEFT : 0;
}

static int clamp(int value, int limit)
{
    return (value < 0) ? 0 : (value >= limit) ? limit - 1 : value;
}

// Returns 0 when the application ends
static int key_event(char key, uint8_t mouse_buttons)
{
    int x = pointer_x;
    int y = pointer_y;

    switch (key)
    {
        case E93_KEY_ESCAPE:
        case E93_KEY_BREAK:
        case 'q':
        case 'Q':
            return 0;
        case 'p':
        case 'P':
            return run_action(ACTION_PEN);
        case 'l':
        case 'L':
            return run_action(ACTION_LINE);
        case 'r':
        case 'R':
            return run_action(ACTION_RECT);
        case 'c':
            return run_action(ACTION_CIRCLE);
        case 'f':
            return run_action(ACTION_FILL);
        case 'x':
        case 'X':
            return run_action(ACTION_CLEAR);
        case 's':
        case 'S':
            return run_action(ACTION_SAVE);
        case E93_KEY_LEFT:
            x -= KEY_STEP;
            break;
        case E93_KEY_RIGHT:
            x += KEY_STEP;
            break;
        case E93_KEY_UP:
            y -= KEY_STEP;
            break;
        case E93_KEY_DOWN:
            y += KEY_STEP;
            break;
        case ' ':
            // A click: down and up again
            if (!pointer_event(x, y, (uint8_t) (mouse_buttons | E93_MOUSE_LEFT)))
            {
                return 0;
            }

            return pointer_event(x, y, (uint8_t) (mouse_buttons | key_buttons()));
        case E93_KEY_ENTER:
            key_held = !key_held;
            return pointer_event(x, y, (uint8_t) (mouse_buttons | key_buttons()));
        default:
            // The hexadecimal digits choose the colors (C and F with
            // Shift, as c and f are tools)
            if (key >= '0' && key <= '9')
            {
                select_color((uint8_t) (key - '0'));
            }
            else if ((key >= 'A' && key <= 'F') || key == 'a' || key == 'b' || key == 'd' || key == 'e')
            {
                select_color((uint8_t) (10 + ((key >= 'a') ? key - 'a' : key - 'A')));
            }

            return 1;
    }

    return pointer_event(clamp(x, canvas.width), clamp(y, canvas.height), (uint8_t) (mouse_buttons | key_buttons()));
}

int main(void)
{
    if (e93_arguments(file_path, sizeof(file_path)) == 0)
    {
        append(file_path, sizeof(file_path), DEFAULT_FILE);
    }

    if (e93_gfx_set_mode(E93_GFX_DEFAULT_MODE) < 0 || e93_gfx_info(&info) < 0 || !info.graphics)
    {
        e93_print("E93PAINT needs a graphics mode.\n", 0x0C);
        return 1;
    }

    canvas_init(&canvas, pixels, info.width, info.height);
    layout();

    if (picture.height < 16 || swatch_width < 4)
    {
        e93_print("E93PAINT needs a larger graphics mode.\n", 0x0C);
        return 1;
    }

    draw_screen();

    struct e93_mouse mouse;

    mouse.sequence = 0;

    int has_mouse = e93_mouse(&mouse, 0) >= 0;

    if (has_mouse)
    {
        pointer_x = clamp(mouse.x, canvas.width);
        pointer_y = clamp(mouse.y, canvas.height);
    }
    else
    {
        pointer_x = picture.x + picture.width / 2;
        pointer_y = picture.y + picture.height / 2;
        change_status("No mouse: arrows, Space.", "");
    }

    show_pointer();

    for (;;)
    {
        int events = has_mouse ? e93_mouse(&mouse, 1) : E93_MOUSE_EVENT_KEY;

        if (events < 0)
        {
            events = E93_MOUSE_EVENT_KEY;
            has_mouse = 0;
        }

        uint8_t mouse_buttons = has_mouse ? mouse.buttons : 0;

        if ((events & E93_MOUSE_EVENT_MOUSE) &&
            !pointer_event(clamp(mouse.x, canvas.width), clamp(mouse.y, canvas.height),
                           (uint8_t) (mouse_buttons | key_buttons())))
        {
            break;
        }

        if ((events & E93_MOUSE_EVENT_KEY) && !key_event(e93_read_char(), mouse_buttons))
        {
            break;
        }
    }

    // The kernel sets the shell's video mode again
    return 0;
}
