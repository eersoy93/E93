/* DESCRIPTION: E93 User-Mode GUI Library Internal Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef GUI_INTERNAL_H
#define GUI_INTERNAL_H

#include "e93.h"
#include "gui.h"

// What the files of the GUI library share: its state (gui.c), the
// controls (gui_control.c), and the menus and the taskbar (gui_menu.c).
// The applications use gui.h only.

// The longest line of text that is drawn, with its NUL
#define GUI_TEXT_SIZE 160

// The rectangles that wait to be drawn again, and the events that wait
// for the application
#define GUI_DAMAGE_MAX 8
#define GUI_EVENT_MAX  8

// A flag of gui_draw_text() next to E93_GUI_CENTER, _RIGHT and _DISABLED:
// the text is drawn twice, a pixel apart
#define GUI_TEXT_BOLD 0x10000

// The size of the pointer's picture
#define GUI_POINTER_WIDTH  11
#define GUI_POINTER_HEIGHT 17

// What holds the mouse while its left button is down
enum
{
    GUI_CAPTURE_NONE,
    GUI_CAPTURE_MOVE,           // The title bar: the window is moved
    GUI_CAPTURE_TITLE_BUTTON,   // A button of the title bar (capture_part)
    GUI_CAPTURE_CONTROL,
    GUI_CAPTURE_MENU
};

enum
{
    GUI_TITLE_CLOSE = 1,
    GUI_TITLE_MINIMIZE
};

struct gui_state
{
    int started;
    struct e93_gfx_info info;
    int width;                  // The screen
    int height;
    int char_width;
    int char_height;

    // The sizes of the parts, from the height of the characters
    int border;                 // The frame of a window
    int title_height;
    int menu_height;            // The menu bar
    int item_height;            // An item of a menu
    int taskbar_height;
    int scroll_size;            // The width of a scroll bar

    int desktop_color;

    // The windows from the back to the front, and those of the taskbar
    // in the order that they were shown in
    struct e93_gui_window * windows[E93_GUI_WINDOWS_MAX];
    int window_count;
    struct e93_gui_window * tasks[E93_GUI_WINDOWS_MAX];
    int task_count;
    struct e93_gui_window * modal;

    int taskbar;
    const char * start_text;
    struct e93_gui_menu * start_menu;

    // The menu that is open: of the menu bar of popup_window (its menu
    // popup_index), or the taskbar's (popup_window is NULL)
    struct e93_gui_menu * popup;
    struct e93_gui_window * popup_window;
    int popup_index;
    int popup_hot;              // The item under the mouse or the keys, or -1
    struct e93_rect popup_rect;

    struct e93_rect damage[GUI_DAMAGE_MAX];
    int damage_count;
    struct e93_gui_event events[GUI_EVENT_MAX];
    int event_count;

    int has_mouse;
    struct e93_mouse mouse;     // As the kernel gave it last
    int pointer_x;
    int pointer_y;
    int pointer_moved;
    int buttons;

    int capture;
    struct e93_gui_window * capture_window;
    struct e93_gui_control * capture_control;
    int capture_part;
    int capture_inside;         // The mouse is still on the title bar's button
    int grab_x;                 // From the window's corner to the mouse
    int grab_y;
    int outline;                // The frame of the window that is moved is shown
    struct e93_rect outline_rect;
};

extern struct gui_state e93_gui_state;

#define gui e93_gui_state

// gui.c
void gui_clear(void * memory, uint32_t size);
int gui_intersect(const struct e93_rect * first, const struct e93_rect * second, struct e93_rect * part);
int gui_contains(const struct e93_rect * outer, const struct e93_rect * inner);
int gui_inside(const struct e93_rect * rect, int x, int y);
void gui_invalidate(const struct e93_rect * rect);

// Keeps the drawing within a rectangle too (0: nothing of it shows, and
// the clip rectangle stays), and sets the saved clip rectangle again
int gui_clip(const struct e93_rect * rect, struct e93_rect * saved);
void gui_unclip(const struct e93_rect * saved);

void gui_fill(const struct e93_rect * rect, int color);
void gui_draw_text(const struct e93_rect * box, const char * text, int color, uint32_t flags);
struct e93_gui_event * gui_post(int type, struct e93_gui_window * window, struct e93_gui_control * control, int id,
                                int value);
struct e93_gui_window * gui_active(void);
void gui_title_rect(const struct e93_gui_window * window, struct e93_rect * rect);
void gui_menu_bar_rect(const struct e93_gui_window * window, struct e93_rect * rect);
void gui_invalidate_window(const struct e93_gui_window * window);

// gui_control.c
void gui_control_rect(const struct e93_gui_control * control, struct e93_rect * rect);
int gui_control_usable(const struct e93_gui_control * control);
int gui_control_takes_focus(const struct e93_gui_control * control);
int gui_control_opaque(const struct e93_gui_control * control);
void gui_control_paint(struct e93_gui_control * control);
void gui_draw_check(int x, int y, int color);
void gui_control_mouse_down(struct e93_gui_control * control, int x, int y);
void gui_control_mouse_move(struct e93_gui_control * control, int x, int y);
void gui_control_mouse_up(struct e93_gui_control * control, int x, int y);
int gui_control_key(struct e93_gui_control * control, int key);

// gui_menu.c
int gui_bar_hit(const struct e93_gui_window * window, int x, int y);
void gui_bar_paint(const struct e93_gui_window * window);
void gui_popup_open(struct e93_gui_window * window, int index);
void gui_popup_close(void);
void gui_popup_paint(const struct e93_rect * damage);
int gui_menu_mouse_down(int x, int y);
void gui_menu_mouse_move(int x, int y);
void gui_menu_mouse_up(int x, int y);
void gui_menu_key(int key);
void gui_taskbar_rect(struct e93_rect * rect);
void gui_taskbar_paint(const struct e93_rect * damage);
void gui_taskbar_mouse_down(int x, int y);
void gui_taskbar_invalidate(void);

#endif
