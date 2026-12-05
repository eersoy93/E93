/* DESCRIPTION: E93 User-Mode GUI Library Dialogs Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The dialogs of the GUI library: a message with buttons, and a
// question that is answered with a line of text.

#include "gui_internal.h"

#define BUTTONS_MAX 3

// The id of the text box of e93_gui_input_box()
#define ID_TEXT 100

static struct e93_gui_window dialog;
static struct e93_gui_control label;
static struct e93_gui_control textbox;
static struct e93_gui_control buttons[BUTTONS_MAX];
static int dialog_open;

struct button
{
    const char * text;
    int id;
};

// The buttons of each E93_GUI_BUTTONS_: the first one is the default
// button, and Esc presses the one that says no the most
static const struct button button_sets[][BUTTONS_MAX] = {
    {{"OK", E93_GUI_ID_OK}, {NULL, 0}, {NULL, 0}},
    {{"OK", E93_GUI_ID_OK}, {"Cancel", E93_GUI_ID_CANCEL}, {NULL, 0}},
    {{"Yes", E93_GUI_ID_YES}, {"No", E93_GUI_ID_NO}, {NULL, 0}},
    {{"Yes", E93_GUI_ID_YES}, {"No", E93_GUI_ID_NO}, {"Cancel", E93_GUI_ID_CANCEL}},
};

static int maximum(int first, int second)
{
    return (first > second) ? first : second;
}

// The size of a text in characters: its longest line, and its lines
static void measure(const char * text, int * columns, int * lines)
{
    int column = 0;

    *columns = 0;
    *lines = 1;

    for (; text != NULL && *text != '\0'; text++)
    {
        uint8_t byte = (uint8_t) *text;

        if (byte == '\n')
        {
            (*lines)++;
            column = 0;
        }
        else if (byte >= 0x20 && (byte & 0xC0) != 0x80)
        {
            column++;
            *columns = maximum(*columns, column);
        }
    }
}

// Shows a dialog with a text, a text box if it has a buffer, and a row
// of buttons, and waits for its answer: the id of a button
static int run_dialog(const char * title, const char * text, int set, char * buffer, int capacity)
{
    const struct button * set_buttons = button_sets[set];
    struct e93_gui_window * modal_before = gui.modal;
    struct e93_gui_event event;
    struct e93_rect desktop;
    int columns;
    int lines;
    int count = 0;

    if (!gui.started || dialog_open)
    {
        return E93_GUI_ID_CANCEL;
    }

    while (count < BUTTONS_MAX && set_buttons[count].text != NULL)
    {
        count++;
    }

    // The sizes follow the characters': a button is ten of them wide
    int unit = gui.char_width;
    int line = gui.char_height;
    int button_width = 10 * unit;
    int button_height = line + 8;
    int buttons_width = count * button_width + (count - 1) * unit;

    measure(text, &columns, &lines);
    e93_gui_get_desktop(&desktop);

    int width = maximum(columns * unit, buttons_width) + 4 * unit;

    width = maximum(width, (buffer != NULL) ? 34 * unit : 0);

    if (width > desktop.width - 2 * gui.border)
    {
        width = desktop.width - 2 * gui.border;
    }

    int text_height = lines * line;
    int box_height = (buffer != NULL) ? line + 8 : 0;
    int y = line;

    e93_gui_window(&dialog, title, 0, 0, width,
                   y + text_height + line + ((buffer != NULL) ? box_height + line : 0) + button_height + line / 2,
                   E93_GUI_WINDOW_NO_TASK);
    e93_gui_move(&dialog, E93_GUI_CENTERED, E93_GUI_CENTERED);
    e93_gui_label(&dialog, &label, 0, 2 * unit, y, width - 4 * unit, text_height, text);
    y += text_height + line;

    if (buffer != NULL)
    {
        e93_gui_textbox(&dialog, &textbox, ID_TEXT, 2 * unit, y - line / 2, width - 4 * unit, box_height, buffer,
                        capacity);
        y += box_height + line / 2;
    }
    else
    {
        label.flags |= E93_GUI_CENTER;
    }

    for (int i = 0; i < count; i++)
    {
        e93_gui_button(&dialog, &buttons[i], set_buttons[i].id,
                       (width - buttons_width) / 2 + i * (button_width + unit), y, button_width, button_height,
                       set_buttons[i].text);
    }

    buttons[0].flags |= E93_GUI_DEFAULT;
    buttons[count - 1].flags |= E93_GUI_CANCEL;

    // The id that closing the window gives
    int closed = (count == 1) ? set_buttons[0].id : E93_GUI_ID_CANCEL;
    int answer = 0;

    dialog_open = 1;
    e93_gui_show(&dialog);
    e93_gui_set_modal(&dialog);

    while (answer == 0)
    {
        int type = e93_gui_get_event(&event);

        if (event.window != &dialog)
        {
            continue;
        }

        if (type == E93_GUI_EVENT_CLOSE)
        {
            answer = closed;
        }
        else if (type == E93_GUI_EVENT_COMMAND && event.control != NULL)
        {
            // Enter in the text box is the first button
            answer = (event.control == &textbox) ? set_buttons[0].id : event.id;
        }
    }

    e93_gui_hide(&dialog);
    e93_gui_set_modal(modal_before);
    dialog_open = 0;
    return answer;
}

int e93_gui_message_box(const char * title, const char * text, int buttons_set)
{
    if (buttons_set < E93_GUI_BUTTONS_OK || buttons_set > E93_GUI_BUTTONS_YES_NO_CANCEL)
    {
        buttons_set = E93_GUI_BUTTONS_OK;
    }

    return run_dialog(title, text, buttons_set, NULL, 0);
}

int e93_gui_input_box(const char * title, const char * prompt, char * buffer, int capacity)
{
    if (buffer == NULL || capacity < 2)
    {
        return 0;
    }

    return run_dialog(title, prompt, E93_GUI_BUTTONS_OK_CANCEL, buffer, capacity) == E93_GUI_ID_OK;
}
