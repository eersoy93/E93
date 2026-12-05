/* DESCRIPTION: E93 User-Mode GUI Library Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef GUI_H
#define GUI_H

#include <stddef.h>
#include <stdint.h>

#include "gfx.h"

// A graphical user interface for the applications, on the graphics
// library (user/gfx.h) and the mouse (e93_mouse() of user/e93.h), which
// looks like that of Windows 95: gray windows with raised and sunken
// edges on a desktop, a blue title bar on the active one, menus, a
// taskbar, and the controls below.
//
// An application has the screen to itself, so the windows are its own:
// it keeps a struct e93_gui_window for each and a struct e93_gui_control
// for each control (the library has no memory of its own for them, and
// the texts and the lists that they are given must stay where they are),
// shows the windows and then takes the events one at a time:
//
//     static struct e93_gui_window window;
//     static struct e93_gui_control button;
//     struct e93_gui_event event;
//
//     e93_gui_init();
//     e93_gui_window(&window, "Hello", E93_GUI_CENTERED, E93_GUI_CENTERED, 200, 80, 0);
//     e93_gui_button(&window, &button, 1, 60, 24, 80, 24, "Close");
//     e93_gui_show(&window);
//
//     while (e93_gui_get_event(&event) != E93_GUI_EVENT_CLOSE && event.control != &button)
//     {
//     }
//
// E93 cannot read the screen, so everything is drawn again where it
// shows: the library keeps the rectangles that changed and draws the
// desktop, the windows and the pointer in them, from the back to the
// front, before it waits for the next event.
//
// Without a mouse the keys do everything but move a window: Tab and the
// arrow keys go from control to control, Space and Enter press, F1 opens
// the menu bar, F2 the menu of the taskbar, F3 goes to the next window
// and F4 closes the window.

// The windows that are shown at a time
#define E93_GUI_WINDOWS_MAX 16

// The colors of Windows 95 in the 16 console colors
#define E93_GUI_COLOR_DESKTOP       E93_COLOR_CYAN
#define E93_GUI_COLOR_FACE          E93_COLOR_LIGHT_GRAY
#define E93_GUI_COLOR_LIGHT         E93_COLOR_WHITE
#define E93_GUI_COLOR_SHADOW        E93_COLOR_DARK_GRAY
#define E93_GUI_COLOR_DARK          E93_COLOR_BLACK
#define E93_GUI_COLOR_TEXT          E93_COLOR_BLACK
#define E93_GUI_COLOR_FIELD         E93_COLOR_WHITE
#define E93_GUI_COLOR_SELECTED      E93_COLOR_BLUE
#define E93_GUI_COLOR_SELECTED_TEXT E93_COLOR_WHITE
#define E93_GUI_COLOR_TITLE         E93_COLOR_BLUE
#define E93_GUI_COLOR_TITLE_TEXT    E93_COLOR_WHITE
#define E93_GUI_COLOR_INACTIVE      E93_COLOR_DARK_GRAY
#define E93_GUI_COLOR_INACTIVE_TEXT E93_COLOR_LIGHT_GRAY

// The kinds of controls
enum
{
    E93_GUI_LABEL,       // A text, of several lines with '\n'
    E93_GUI_BUTTON,
    E93_GUI_CHECKBOX,
    E93_GUI_RADIO,       // One of the radio buttons of a group is checked
    E93_GUI_TEXTBOX,     // A line of text that the user types
    E93_GUI_LISTBOX,     // A list of texts, one of which is chosen
    E93_GUI_SCROLLBAR,
    E93_GUI_PROGRESS,    // A bar that fills up
    E93_GUI_GROUPBOX,    // A frame with a text around other controls
    E93_GUI_CANVAS       // An area that the application draws itself
};

// The flags of a control
#define E93_GUI_DISABLED   0x0001   // Gray, and not used by the mouse or the keys
#define E93_GUI_HIDDEN     0x0002
#define E93_GUI_CHECKED    0x0004   // A check box or a radio button
#define E93_GUI_DEFAULT    0x0008   // The button that Enter presses
#define E93_GUI_CANCEL     0x0010   // The button that Esc presses
#define E93_GUI_CENTER     0x0020   // A label: the text is in the middle
#define E93_GUI_RIGHT      0x0040   // A label: the text is at the right
#define E93_GUI_SUNKEN     0x0080   // A label or a canvas: in a sunken frame
#define E93_GUI_HORIZONTAL 0x0100   // A scroll bar from left to right

// The flags of a window
#define E93_GUI_WINDOW_MINIMIZED   0x0001   // Only on the taskbar
#define E93_GUI_WINDOW_NO_CLOSE    0x0002   // Without the close button
#define E93_GUI_WINDOW_NO_MINIMIZE 0x0004   // Without the minimize button
#define E93_GUI_WINDOW_NO_TASK     0x0008   // Not on the taskbar (a dialog)

// A place of e93_gui_window() or e93_gui_move() that is the middle of
// the desktop
#define E93_GUI_CENTERED (-32768)

struct e93_gui_window;

struct e93_gui_control
{
    int kind;
    int id;                          // The application's number of it
    int x;                           // In the client area of the window
    int y;
    int width;
    int height;
    uint32_t flags;
    const char * text;

    // A scroll bar is at value of 0 to maximum, and shows page of them
    // at a time; a progress bar is filled to value of maximum; a list box
    // has chosen the item value (-1: none)
    int value;
    int maximum;
    int page;

    char * buffer;                   // A text box: its text, NUL-terminated
    int capacity;                    // The bytes of buffer
    const char * const * items;      // A list box: its count texts
    int count;
    int group;                       // A radio button: its group
    void (* paint)(struct e93_gui_control * control, const struct e93_rect * area);
    void * user;                     // For the application

    // Kept by the library
    struct e93_gui_window * window;
    struct e93_gui_control * next;
    int top;                         // The first item or character shown
    int cursor;                      // A text box: where the next character goes
    int pressed;                     // The part that the mouse holds
    int grab;                        // Where the mouse holds a scroll bar's thumb
};

// A menu of the menu bar, or of the taskbar's button
#define E93_GUI_MENU_DISABLED  0x01
#define E93_GUI_MENU_CHECKED   0x02
#define E93_GUI_MENU_SEPARATOR 0x04   // A line between the items, without a text

struct e93_gui_menu_item
{
    const char * text;
    int id;                          // The id of the E93_GUI_EVENT_COMMAND
    uint32_t flags;
};

struct e93_gui_menu
{
    const char * title;
    struct e93_gui_menu_item * items;
    int count;
};

struct e93_gui_window
{
    int x;                           // The frame on the screen
    int y;
    int client_width;                // The area of the controls
    int client_height;
    uint32_t flags;
    const char * title;
    struct e93_gui_menu * menus;     // The menu bar, or NULL
    int menu_count;
    void * user;                     // For the application

    // Kept by the library
    struct e93_gui_control * controls;
    struct e93_gui_control * focus;  // The control that gets the keys
};

// The events
enum
{
    E93_GUI_EVENT_NONE,
    E93_GUI_EVENT_COMMAND,     // A button was pressed, a menu item chosen (control is NULL; window too for
                               // the taskbar's menu), or Enter pressed in a text box or a list box
    E93_GUI_EVENT_CHANGE,      // A check box, radio button, list box, scroll bar or text box changed
    E93_GUI_EVENT_CLOSE,       // The close button of the window, or F4
    E93_GUI_EVENT_KEY,         // A key that nothing used
    E93_GUI_EVENT_MOUSE_DOWN,  // The left button on a canvas: x and y are in its area
    E93_GUI_EVENT_MOUSE_MOVE,  // The mouse moved with the button held since then
    E93_GUI_EVENT_MOUSE_UP
};

struct e93_gui_event
{
    int type;
    struct e93_gui_window * window;
    struct e93_gui_control * control;
    int id;                          // The id of the control or of the menu item
    int value;                       // The value of the control
    int key;                         // E93_GUI_EVENT_KEY: the character or E93_KEY_ (syscalls.h)
    int x;
    int y;
};

// Starts the GUI in the current graphics mode, or from a text mode in the
// default graphics mode of the display, and draws the desktop. Returns
// 0, or -1 if the display has no graphics mode.
int e93_gui_init(void);

// The mode (the screen's and the characters' sizes), 1 if a mouse is
// used, and the part of the screen above the taskbar
const struct e93_gfx_info * e93_gui_info(void);
int e93_gui_has_mouse(void);
void e93_gui_get_desktop(struct e93_rect * area);

// The color of the desktop, and the taskbar: a bar at the bottom with a
// button for each window (which shows it, or minimizes the active one)
// and with the button start_text at its left, which opens the menu (not
// with NULL). The id of an item of this menu comes in an
// E93_GUI_EVENT_COMMAND without a window.
void e93_gui_set_desktop(int color);
void e93_gui_set_taskbar(const char * start_text, struct e93_gui_menu * menu);

// Sets a window up with a client area of a size and without controls;
// e93_gui_show() shows it in front of the others and makes it the active
// one (not if E93_GUI_WINDOWS_MAX are shown), e93_gui_hide() takes it
// off the screen. The frame is drawn around the client area: a title
// bar, and a menu bar after e93_gui_set_menu().
void e93_gui_window(struct e93_gui_window * window, const char * title, int x, int y, int client_width,
                    int client_height, uint32_t flags);
void e93_gui_set_menu(struct e93_gui_window * window, struct e93_gui_menu * menus, int count);
void e93_gui_show(struct e93_gui_window * window);
void e93_gui_hide(struct e93_gui_window * window);
int e93_gui_is_shown(const struct e93_gui_window * window);
void e93_gui_activate(struct e93_gui_window * window);
void e93_gui_minimize(struct e93_gui_window * window);
void e93_gui_move(struct e93_gui_window * window, int x, int y);
void e93_gui_set_title(struct e93_gui_window * window, const char * title);
void e93_gui_get_frame(const struct e93_gui_window * window, struct e93_rect * frame);
void e93_gui_get_client(const struct e93_gui_window * window, struct e93_rect * client);

// While a window is modal, the others and the taskbar are not used
// (NULL: none is)
void e93_gui_set_modal(struct e93_gui_window * window);

// The controls: each function sets one up at a place in the client area
// of a window and adds it to the window. A control that is added later
// is drawn over the earlier ones, so a group box comes before the
// controls in it.
void e93_gui_label(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                   int width, int height, const char * text);
void e93_gui_button(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                    int width, int height, const char * text);
void e93_gui_checkbox(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                      int width, int height, const char * text);
void e93_gui_radio(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                   int width, int height, const char * text, int group);
void e93_gui_textbox(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                     int width, int height, char * buffer, int capacity);
void e93_gui_listbox(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                     int width, int height, const char * const * items, int count);
void e93_gui_scrollbar(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                       int width, int height, int maximum, int page);
void e93_gui_progress(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                      int width, int height, int maximum);
void e93_gui_groupbox(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                      int width, int height, const char * text);
void e93_gui_canvas(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                    int width, int height,
                    void (* paint)(struct e93_gui_control * control, const struct e93_rect * area));

// Changes a control, which is drawn again. A flag is set (on) or
// cleared; checking a radio button clears the others of its group.
// e93_gui_redraw() draws a control again whose text, buffer or picture
// the application changed itself, e93_gui_redraw_window() a whole window.
void e93_gui_set_text(struct e93_gui_control * control, const char * text);
void e93_gui_set_value(struct e93_gui_control * control, int value);
void e93_gui_set_range(struct e93_gui_control * control, int maximum, int page);
void e93_gui_set_flag(struct e93_gui_control * control, uint32_t flag, int on);
void e93_gui_set_items(struct e93_gui_control * control, const char * const * items, int count);
void e93_gui_set_focus(struct e93_gui_control * control);
void e93_gui_redraw(struct e93_gui_control * control);
void e93_gui_redraw_window(struct e93_gui_window * window);

// The area of a canvas on the screen (inside its frame)
void e93_gui_get_canvas(const struct e93_gui_control * control, struct e93_rect * area);

// Draws what changed, then waits for the next event, writes it and
// returns its type. e93_gui_update() only draws what changed, for an
// application that works for long between two events.
int e93_gui_get_event(struct e93_gui_event * event);
void e93_gui_update(void);

// The edges of Windows 95, two pixels wide (one for the thin ones)
// inside a rectangle, for what the application draws itself
enum
{
    E93_GUI_EDGE_WINDOW,       // The raised edge of a window or a menu
    E93_GUI_EDGE_RAISED,       // That of a button
    E93_GUI_EDGE_SUNKEN,       // The edge of a text box or a list
    E93_GUI_EDGE_PRESSED,      // A button that is held down
    E93_GUI_EDGE_ETCHED,       // The line of a group box
    E93_GUI_EDGE_THIN_SUNKEN,
    E93_GUI_EDGE_THIN_RAISED
};

void e93_gui_draw_edge(int x, int y, int width, int height, int style);

// The dialogs (gui_dialog.c): a window in the middle of the desktop that
// must be answered before the others are used again. e93_gui_message_box()
// shows a text (of several lines with '\n') with the buttons of
// E93_GUI_BUTTONS_ and returns the E93_GUI_ID_ of the button that was
// pressed (closing the window is E93_GUI_ID_CANCEL, or E93_GUI_ID_OK when
// OK is the only button). e93_gui_input_box() asks for a line of text in
// the capacity bytes of buffer, which has the text that is shown first,
// and returns 1 for OK and 0 for Cancel. The events of other windows that
// come meanwhile are dropped.
#define E93_GUI_BUTTONS_OK            0
#define E93_GUI_BUTTONS_OK_CANCEL     1
#define E93_GUI_BUTTONS_YES_NO        2
#define E93_GUI_BUTTONS_YES_NO_CANCEL 3

#define E93_GUI_ID_OK     1
#define E93_GUI_ID_CANCEL 2
#define E93_GUI_ID_YES    3
#define E93_GUI_ID_NO     4

int e93_gui_message_box(const char * title, const char * text, int buttons);
int e93_gui_input_box(const char * title, const char * prompt, char * buffer, int capacity);

#endif
