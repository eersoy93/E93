/* DESCRIPTION: E93 GUI Demo Application Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// An application of E93 that shows the GUI library (user/gui.h) and the
// shapes of the graphics library (user/gfx.h): RUN \APPS\E93GUI. It has
// a desktop with a taskbar and two windows: one with the controls, and
// one whose canvas is drawn with the polygons, the rounded rectangles,
// the curves, the patterns and the pictures. Exit of the menus ends it.

#include "../../user/e93.h"
#include "../../user/gui.h"

// The ids of the controls and of the menu items
enum
{
    ID_NAME = 1,
    ID_GREET,
    ID_COLOR,          // The three radio buttons from here on
    ID_SHAPES = ID_COLOR + 3,
    ID_LIST,
    ID_SCROLL,
    ID_ABOUT,
    ID_CONTROLS,
    ID_EXIT
};

#define NAME_SIZE   32
#define STATUS_SIZE 64
#define COLOR_COUNT 3
#define LEVEL_MAX   20

static struct e93_gui_window controls;
static struct e93_gui_window shapes;

static struct e93_gui_control name_label;
static struct e93_gui_control name_box;
static struct e93_gui_control greet_button;
static struct e93_gui_control color_group;
static struct e93_gui_control color_radios[COLOR_COUNT];
static struct e93_gui_control shapes_check;
static struct e93_gui_control list;
static struct e93_gui_control level_scroll;
static struct e93_gui_control level_bar;
static struct e93_gui_control about_button;
static struct e93_gui_control exit_button;
static struct e93_gui_control status;
static struct e93_gui_control canvas;

static char name[NAME_SIZE] = "E93";
static char status_text[STATUS_SIZE] = "Ready";

static const char * const color_names[COLOR_COUNT] = {"Teal", "Blue", "Green"};
static const int color_values[COLOR_COUNT] = {E93_COLOR_CYAN, E93_COLOR_BLUE, E93_COLOR_GREEN};

static const char * const list_items[] = {
    "Labels", "Buttons", "Check boxes", "Radio buttons", "Text boxes", "List boxes", "Scroll bars",
    "Progress bars", "Group boxes", "Canvases", "Menus", "Dialogs"
};

#define LIST_COUNT ((int) (sizeof(list_items) / sizeof(list_items[0])))

static struct e93_gui_menu_item file_items[] = {
    {"About...", ID_ABOUT, 0},
    {NULL, 0, E93_GUI_MENU_SEPARATOR},
    {"Exit", ID_EXIT, 0},
};

static struct e93_gui_menu_item view_items[] = {
    {"Shapes", ID_SHAPES, E93_GUI_MENU_CHECKED},
};

static struct e93_gui_menu menus[] = {
    {"File", file_items, 3},
    {"View", view_items, 1},
};

static struct e93_gui_menu_item start_items[] = {
    {"Controls", ID_CONTROLS, 0},
    {"Shapes", ID_SHAPES, 0},
    {"About...", ID_ABOUT, 0},
    {NULL, 0, E93_GUI_MENU_SEPARATOR},
    {"Exit", ID_EXIT, 0},
};

static struct e93_gui_menu start_menu = {"Start", start_items, 5};

// A face of 16x16 pixels, a bit each
static const uint8_t face_bits[32] = {
    0x07, 0xE0, 0x18, 0x18, 0x20, 0x04, 0x40, 0x02, 0x4C, 0x32, 0x8C, 0x31, 0x80, 0x01, 0x80, 0x01,
    0x80, 0x01, 0x90, 0x09, 0x88, 0x11, 0x47, 0xE2, 0x40, 0x02, 0x20, 0x04, 0x18, 0x18, 0x07, 0xE0
};

// Lines from the bottom left to the top right
static const uint8_t hatch_pattern[8] = {0x11, 0x22, 0x44, 0x88, 0x11, 0x22, 0x44, 0x88};

// Sets the text of the status line: a text, and a second one or a number
static void set_status(const char * first, const char * second, int number)
{
    int length = 0;
    char digits[12];
    int count = 0;

    for (; *first != '\0' && length < STATUS_SIZE - 1; first++)
    {
        status_text[length++] = *first;
    }

    for (; second != NULL && *second != '\0' && length < STATUS_SIZE - 1; second++)
    {
        status_text[length++] = *second;
    }

    if (second == NULL)
    {
        do
        {
            digits[count++] = (char) ('0' + number % 10);
            number /= 10;
        } while (number > 0);

        while (count > 0 && length < STATUS_SIZE - 1)
        {
            status_text[length++] = digits[--count];
        }
    }

    status_text[length] = '\0';
    e93_gui_redraw(&status);
}

// The canvas of the Shapes window: six shapes in three columns and two rows
static void paint_shapes(struct e93_gui_control * control, const struct e93_rect * area)
{
    int cell_width = area->width / 3;
    int cell_height = area->height / 2;
    int size = ((cell_width < cell_height) ? cell_width : cell_height) - 8;
    int half = size / 2;

    (void) control;
    e93_gfx_fill_rect(area->x, area->y, area->width, area->height, E93_COLOR_WHITE);

    if (size < 8)
    {
        return;
    }

    // The centers of the cells
    int left = area->x + cell_width / 2;
    int middle = left + cell_width;
    int right = middle + cell_width;
    int top = area->y + cell_height / 2;
    int bottom = top + cell_height;

    // A rounded rectangle with its outline
    e93_gfx_fill_round_rect(left - half, top - half * 2 / 3, size, size * 2 / 3, size / 5, E93_COLOR_LIGHT_CYAN);
    e93_gfx_round_rect(left - half, top - half * 2 / 3, size, size * 2 / 3, size / 5, E93_COLOR_BLUE);

    // A star of ten corners, every other one near the center
    static const int8_t star[10][2] = {
        {0, -100}, {22, -31}, {95, -31}, {36, 12}, {59, 81}, {0, 38}, {-59, 81}, {-36, 12}, {-95, -31}, {-22, -31}
    };
    struct e93_point points[10];

    for (int i = 0; i < 10; i++)
    {
        points[i].x = middle + star[i][0] * half / 100;
        points[i].y = top + star[i][1] * half / 100;
    }

    e93_gfx_fill_polygon(points, 10, E93_COLOR_YELLOW);
    e93_gfx_polygon(points, 10, E93_COLOR_RED);

    // Three slices of a circle
    e93_gfx_fill_pie(right, top, half, 0, 120, E93_COLOR_LIGHT_RED);
    e93_gfx_fill_pie(right, top, half, 120, 210, E93_COLOR_LIGHT_GREEN);
    e93_gfx_fill_pie(right, top, half, 210, 360, E93_COLOR_LIGHT_BLUE);
    e93_gfx_circle(right, top, half, E93_COLOR_BLACK);

    // A curve between its four points, and a thick line under it
    struct e93_point curve[4] = {
        {left - half, bottom + half / 2}, {left - half / 2, bottom - size}, {left + half / 2, bottom + size},
        {left + half, bottom - half / 2}
    };

    e93_gfx_thick_line(left - half, bottom + half, left + half, bottom + half * 2 / 3, 4, E93_COLOR_BROWN);
    e93_gfx_bezier(curve, E93_COLOR_MAGENTA);

    // A pattern in a triangle's frame
    e93_gfx_pattern_rect(middle - half, bottom - half, size, size, hatch_pattern, E93_COLOR_GREEN,
                         E93_COLOR_LIGHT_GRAY);
    e93_gfx_rect(middle - half, bottom - half, size, size, E93_COLOR_BLACK);
    e93_gfx_fill_triangle(middle, bottom - half / 2, middle - half / 2, bottom + half / 2, middle + half / 2,
                          bottom + half / 2, E93_COLOR_WHITE);
    e93_gfx_triangle(middle, bottom - half / 2, middle - half / 2, bottom + half / 2, middle + half / 2,
                     bottom + half / 2, E93_COLOR_BLACK);

    // A picture of one bit a pixel, on a circle
    e93_gfx_fill_circle(right, bottom, half, E93_COLOR_YELLOW);
    e93_gfx_dotted_rect(right - half, bottom - half, size + 1, size + 1, E93_COLOR_DARK_GRAY);
    e93_gfx_bitmap(right - 8, bottom - 8, 16, 16, face_bits, E93_COLOR_BLACK, E93_GFX_NO_BACKGROUND);
}

// Sets the windows and their controls up, with sizes from the characters'
static void build_windows(void)
{
    const struct e93_gfx_info * info = e93_gui_info();
    int unit = info->char_width;
    int line = info->char_height;
    int row = line + 8;
    int width = 46 * unit;
    int y = line / 2;

    e93_gui_window(&controls, "Controls", 3 * unit, line, width, 8 * row + 5 * line, 0);
    e93_gui_set_menu(&controls, menus, 2);

    e93_gui_label(&controls, &name_label, 0, 2 * unit, y, 6 * unit, row, "Name:");
    e93_gui_textbox(&controls, &name_box, ID_NAME, 8 * unit, y, 22 * unit, row, name, NAME_SIZE);
    e93_gui_button(&controls, &greet_button, ID_GREET, 32 * unit, y, 12 * unit, row, "Greet");
    greet_button.flags |= E93_GUI_DEFAULT;
    y += row + line / 2;

    // The colors of the desktop at the left, the list at the right
    e93_gui_groupbox(&controls, &color_group, 0, 2 * unit, y, 18 * unit, 3 * row + line + 4, "Desktop");

    for (int i = 0; i < COLOR_COUNT; i++)
    {
        e93_gui_radio(&controls, &color_radios[i], ID_COLOR + i, 4 * unit, y + line + i * row, 14 * unit, row,
                      color_names[i], 1);
    }

    color_radios[0].flags |= E93_GUI_CHECKED;
    e93_gui_listbox(&controls, &list, ID_LIST, 22 * unit, y + line / 2, 22 * unit, 3 * row + line / 2 + 4,
                    list_items, LIST_COUNT);
    y += 3 * row + 2 * line;

    e93_gui_checkbox(&controls, &shapes_check, ID_SHAPES, 2 * unit, y, 22 * unit, row, "Show the shapes");
    shapes_check.flags |= E93_GUI_CHECKED;
    e93_gui_button(&controls, &about_button, ID_ABOUT, 32 * unit, y, 12 * unit, row, "About...");
    y += row + line / 2;

    // The scroll bar sets the progress bar below it
    e93_gui_scrollbar(&controls, &level_scroll, ID_SCROLL, 2 * unit, y, 28 * unit, (line >= 14) ? 16 : 11,
                      LEVEL_MAX, 5);
    e93_gui_button(&controls, &exit_button, ID_EXIT, 32 * unit, y, 12 * unit, row, "Exit");
    exit_button.flags |= E93_GUI_CANCEL;
    y += row;
    e93_gui_progress(&controls, &level_bar, 0, 2 * unit, y, 28 * unit, line + 4, LEVEL_MAX);

    e93_gui_label(&controls, &status, 0, 0, controls.client_height - row + 2, width, row - 2, status_text);
    status.flags |= E93_GUI_SUNKEN;

    e93_gui_window(&shapes, "Shapes", 30 * unit, 6 * line, 36 * unit, 12 * line, 0);
    e93_gui_canvas(&shapes, &canvas, 0, 4, 4, shapes.client_width - 8, shapes.client_height - 8, paint_shapes);
    canvas.flags |= E93_GUI_SUNKEN;
}

// Shows or hides the Shapes window, and the marks that tell it
static void show_shapes(int show)
{
    if (show)
    {
        e93_gui_show(&shapes);
    }
    else
    {
        e93_gui_hide(&shapes);
    }

    e93_gui_set_flag(&shapes_check, E93_GUI_CHECKED, show);
    view_items[0].flags = show ? E93_GUI_MENU_CHECKED : 0;
}

// What a button or a menu item does. Returns 0 to end the application.
static int command(const struct e93_gui_event * event)
{
    switch (event->id)
    {
        case ID_NAME:
        case ID_GREET:
            set_status("Hello, ", name, 0);
            break;

        case ID_ABOUT:
            e93_gui_message_box("About", "E93 GUI Demo\nThe GUI library of E93", E93_GUI_BUTTONS_OK);
            break;

        case ID_CONTROLS:
            e93_gui_show(&controls);
            break;

        case ID_SHAPES:
            // The menus turn it over, as the check box did already
            show_shapes(!e93_gui_is_shown(&shapes));
            break;

        case ID_LIST:
            set_status("Chosen: ", list_items[event->value], 0);
            break;

        case ID_EXIT:
            return e93_gui_message_box("Exit", "End the demo?", E93_GUI_BUTTONS_YES_NO) != E93_GUI_ID_YES;

        default:
            break;
    }

    return 1;
}

static void change(const struct e93_gui_event * event)
{
    if (event->id >= ID_COLOR && event->id < ID_COLOR + COLOR_COUNT)
    {
        e93_gui_set_desktop(color_values[event->id - ID_COLOR]);
        set_status("Desktop: ", color_names[event->id - ID_COLOR], 0);
    }
    else if (event->id == ID_SHAPES)
    {
        show_shapes(event->value);
    }
    else if (event->id == ID_LIST)
    {
        set_status("List: ", list_items[event->value], 0);
    }
    else if (event->id == ID_SCROLL)
    {
        e93_gui_set_value(&level_bar, event->value);
        set_status("Level: ", NULL, event->value);
    }
}

int main(void)
{
    struct e93_gui_event event;
    int running = 1;

    if (e93_gui_init() < 0)
    {
        e93_print("E93GUI: the display has no graphics mode.\n", ERROR_COLOR);
        return 1;
    }

    e93_gui_set_taskbar("Start", &start_menu);
    build_windows();
    e93_gui_show(&shapes);
    e93_gui_show(&controls);

    while (running)
    {
        switch (e93_gui_get_event(&event))
        {
            case E93_GUI_EVENT_COMMAND:
                running = command(&event);
                break;

            case E93_GUI_EVENT_CHANGE:
                change(&event);
                break;

            case E93_GUI_EVENT_CLOSE:
                // The Controls window is the application
                if (event.window == &shapes)
                {
                    show_shapes(0);
                }
                else
                {
                    event.id = ID_EXIT;
                    running = command(&event);
                }

                break;

            default:
                break;
        }
    }

    return 0;
}
