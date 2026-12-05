/* DESCRIPTION: E93 User-Mode GUI Library Menus Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The menus of the GUI library (the menu bar of a window, and the menu
// that opens from it or from the taskbar's button) and the taskbar.

#include "gui_internal.h"

// The widest button of a window on the taskbar
#define TASK_BUTTON_WIDTH 160

static int minimum(int first, int second)
{
    return (first < second) ? first : second;
}

static int maximum(int first, int second)
{
    return (first > second) ? first : second;
}

static int text_width(const char * text)
{
    return ((text != NULL) ? e93_gfx_text_length(text) : 0) * gui.char_width;
}

// The menu bar

// The title of a menu on the menu bar, with a character's room on both
// sides of its text
static void bar_title_rect(const struct e93_gui_window * window, int index, struct e93_rect * rect)
{
    gui_menu_bar_rect(window, rect);
    rect->height -= 1;

    for (int i = 0; i < index; i++)
    {
        rect->x += text_width(window->menus[i].title) + 2 * gui.char_width;
    }

    rect->width = text_width(window->menus[index].title) + 2 * gui.char_width;
}

int gui_bar_hit(const struct e93_gui_window * window, int x, int y)
{
    for (int i = 0; i < window->menu_count; i++)
    {
        struct e93_rect rect;

        bar_title_rect(window, i, &rect);

        if (gui_inside(&rect, x, y))
        {
            return i;
        }
    }

    return -1;
}

void gui_bar_paint(const struct e93_gui_window * window)
{
    struct e93_rect rect;

    gui_menu_bar_rect(window, &rect);
    gui_fill(&rect, E93_GUI_COLOR_FACE);

    for (int i = 0; i < window->menu_count; i++)
    {
        int open = (gui.popup != NULL && gui.popup_window == window && gui.popup_index == i);

        bar_title_rect(window, i, &rect);

        if (open)
        {
            e93_gui_draw_edge(rect.x, rect.y, rect.width, rect.height, E93_GUI_EDGE_THIN_SUNKEN);
            rect.x++;
            rect.y++;
        }

        gui_draw_text(&rect, window->menus[i].title, E93_GUI_COLOR_TEXT, E93_GUI_CENTER);
    }
}

// The open menu

static int selectable(const struct e93_gui_menu_item * item)
{
    return !(item->flags & (E93_GUI_MENU_DISABLED | E93_GUI_MENU_SEPARATOR));
}

static int item_height(const struct e93_gui_menu_item * item)
{
    return (item->flags & E93_GUI_MENU_SEPARATOR) ? gui.char_height / 2 : gui.item_height;
}

// An item of the open menu, inside the menu's edge
static void item_rect(int index, struct e93_rect * rect)
{
    rect->x = gui.popup_rect.x + 3;
    rect->y = gui.popup_rect.y + 3;
    rect->width = gui.popup_rect.width - 6;

    for (int i = 0; i < index; i++)
    {
        rect->y += item_height(&gui.popup->items[i]);
    }

    rect->height = item_height(&gui.popup->items[index]);
}

// The item at a point that can be chosen, or -1
static int item_at(int x, int y)
{
    for (int i = 0; i < gui.popup->count; i++)
    {
        struct e93_rect rect;

        item_rect(i, &rect);

        if (gui_inside(&rect, x, y))
        {
            return selectable(&gui.popup->items[i]) ? i : -1;
        }
    }

    return -1;
}

static void start_rect(struct e93_rect * rect)
{
    gui_taskbar_rect(rect);
    rect->x = 2;
    rect->y += 4;
    rect->width = text_width(gui.start_text) + 2 * gui.char_width;
    rect->height -= 6;
}

// What shows that a menu is open: its title on the menu bar, or the
// button of the taskbar
static void invalidate_owner(void)
{
    struct e93_rect rect;

    if (gui.popup_window != NULL)
    {
        gui_menu_bar_rect(gui.popup_window, &rect);
    }
    else
    {
        start_rect(&rect);
    }

    gui_invalidate(&rect);
}

void gui_popup_close(void)
{
    if (gui.popup == NULL)
    {
        return;
    }

    gui_invalidate(&gui.popup_rect);
    invalidate_owner();
    gui.popup = NULL;
    gui.popup_window = NULL;
    gui.popup_hot = -1;

    if (gui.capture == GUI_CAPTURE_MENU)
    {
        gui.capture = GUI_CAPTURE_NONE;
    }
}

void gui_popup_open(struct e93_gui_window * window, int index)
{
    struct e93_gui_menu * menu = (window != NULL) ? &window->menus[index] : gui.start_menu;
    struct e93_rect owner;
    int cells = 0;
    int height = 6;

    gui_popup_close();

    if (menu == NULL || menu->count <= 0)
    {
        return;
    }

    for (int i = 0; i < menu->count; i++)
    {
        const struct e93_gui_menu_item * item = &menu->items[i];

        cells = maximum(cells, (item->text != NULL) ? e93_gfx_text_length(item->text) : 0);
        height += item_height(item);
    }

    // Two characters' room for the check mark, and two after the text
    gui.popup_rect.width = (cells + 4) * gui.char_width + 6;
    gui.popup_rect.height = height;

    if (window != NULL)
    {
        // Below its title
        bar_title_rect(window, index, &owner);
        gui.popup_rect.x = owner.x;
        gui.popup_rect.y = owner.y + owner.height;
    }
    else
    {
        // Above the taskbar's button
        start_rect(&owner);
        gui.popup_rect.x = owner.x;
        gui.popup_rect.y = owner.y - 4 - height;
    }

    gui.popup_rect.x = maximum(minimum(gui.popup_rect.x, gui.width - gui.popup_rect.width), 0);
    gui.popup_rect.y = maximum(minimum(gui.popup_rect.y, gui.height - height), 0);
    gui.popup = menu;
    gui.popup_window = window;
    gui.popup_index = index;
    gui.popup_hot = -1;
    gui_invalidate(&gui.popup_rect);
    invalidate_owner();
}

void gui_popup_paint(const struct e93_rect * damage)
{
    const struct e93_rect * frame = &gui.popup_rect;

    e93_gui_draw_edge(frame->x, frame->y, frame->width, frame->height, E93_GUI_EDGE_WINDOW);
    e93_gfx_rect(frame->x + 2, frame->y + 2, frame->width - 4, frame->height - 4, E93_GUI_COLOR_FACE);

    for (int i = 0; i < gui.popup->count; i++)
    {
        const struct e93_gui_menu_item * item = &gui.popup->items[i];
        struct e93_rect rect;
        int hot = (i == gui.popup_hot && selectable(item));
        int color = hot ? E93_GUI_COLOR_SELECTED_TEXT : E93_GUI_COLOR_TEXT;

        item_rect(i, &rect);

        if (!gui_intersect(&rect, damage, NULL))
        {
            continue;
        }

        gui_fill(&rect, hot ? E93_GUI_COLOR_SELECTED : E93_GUI_COLOR_FACE);

        if (item->flags & E93_GUI_MENU_SEPARATOR)
        {
            // A line that is cut into the menu
            e93_gfx_hline(rect.x + 1, rect.y + rect.height / 2 - 1, rect.width - 2, E93_GUI_COLOR_SHADOW);
            e93_gfx_hline(rect.x + 1, rect.y + rect.height / 2, rect.width - 2, E93_GUI_COLOR_LIGHT);
            continue;
        }

        if (item->flags & E93_GUI_MENU_DISABLED)
        {
            color = E93_GUI_COLOR_SHADOW;
        }

        if (item->flags & E93_GUI_MENU_CHECKED)
        {
            gui_draw_check(rect.x + (2 * gui.char_width - 7) / 2, rect.y + (rect.height - 7) / 2, color);
        }

        rect.x += 2 * gui.char_width;
        rect.width -= 2 * gui.char_width;
        gui_draw_text(&rect, item->text, color, (item->flags & E93_GUI_MENU_DISABLED) ? E93_GUI_DISABLED : 0);
    }
}

static void set_hot(int index)
{
    struct e93_rect rect;

    if (index == gui.popup_hot)
    {
        return;
    }

    if (gui.popup_hot >= 0)
    {
        item_rect(gui.popup_hot, &rect);
        gui_invalidate(&rect);
    }

    gui.popup_hot = index;

    if (index >= 0)
    {
        item_rect(index, &rect);
        gui_invalidate(&rect);
    }
}

// Goes from the hot item to the next one that can be chosen, forward
// (1) or back (-1), around the ends of the menu
static void move_hot(int step)
{
    int count = gui.popup->count;
    int index = gui.popup_hot;

    if (index < 0)
    {
        index = (step > 0) ? -1 : count;
    }

    for (int tries = 0; tries < count; tries++)
    {
        index = (index + step + count) % count;

        if (selectable(&gui.popup->items[index]))
        {
            set_hot(index);
            return;
        }
    }
}

// Closes the menu and gives the application the item
static void choose(int index)
{
    struct e93_gui_window * window = gui.popup_window;
    int id = gui.popup->items[index].id;

    gui_popup_close();
    gui_post(E93_GUI_EVENT_COMMAND, window, NULL, id, 0);
}

int gui_menu_mouse_down(int x, int y)
{
    struct e93_rect rect;

    if (gui_inside(&gui.popup_rect, x, y))
    {
        gui.capture = GUI_CAPTURE_MENU;
        set_hot(item_at(x, y));
        return 1;
    }

    if (gui.popup_window != NULL)
    {
        struct e93_gui_window * window = gui.popup_window;
        int index = gui_bar_hit(window, x, y);

        if (index >= 0 && index == gui.popup_index)
        {
            // Its own title closes it
            gui_popup_close();
            return 1;
        }

        if (index >= 0)
        {
            gui_popup_open(window, index);
            gui.capture = GUI_CAPTURE_MENU;
            return 1;
        }
    }
    else
    {
        start_rect(&rect);

        if (gui_inside(&rect, x, y))
        {
            gui_popup_close();
            return 1;
        }
    }

    gui_popup_close();
    return 0;
}

void gui_menu_mouse_move(int x, int y)
{
    if (gui_inside(&gui.popup_rect, x, y))
    {
        set_hot(item_at(x, y));
        return;
    }

    if (gui.popup_window != NULL)
    {
        // Another title of the menu bar opens its menu
        struct e93_gui_window * window = gui.popup_window;
        int index = gui_bar_hit(window, x, y);
        int capture = gui.capture;

        if (index >= 0 && index != gui.popup_index)
        {
            gui_popup_open(window, index);
            gui.capture = capture;
        }
    }
}

void gui_menu_mouse_up(int x, int y)
{
    if (gui.popup != NULL && gui_inside(&gui.popup_rect, x, y))
    {
        int index = item_at(x, y);

        if (index >= 0)
        {
            choose(index);
        }
    }
}

void gui_menu_key(int key)
{
    struct e93_gui_window * window = gui.popup_window;

    switch (key)
    {
        case E93_KEY_UP:
            move_hot(-1);
            break;

        case E93_KEY_DOWN:
        case E93_KEY_TAB:
            move_hot(1);
            break;

        case E93_KEY_LEFT:
        case E93_KEY_RIGHT:
            // The menu next to this one on the menu bar
            if (window != NULL && window->menu_count > 1)
            {
                int step = (key == E93_KEY_RIGHT) ? 1 : window->menu_count - 1;

                gui_popup_open(window, (gui.popup_index + step) % window->menu_count);

                if (gui.popup != NULL)
                {
                    move_hot(1);
                }
            }

            break;

        case E93_KEY_ENTER:
        case ' ':
            if (gui.popup_hot >= 0)
            {
                choose(gui.popup_hot);
            }

            break;

        case E93_KEY_ESCAPE:
        case E93_KEY_F1:
        case E93_KEY_F2:
            gui_popup_close();
            break;

        default:
            break;
    }
}

// The taskbar

void gui_taskbar_rect(struct e93_rect * rect)
{
    rect->x = 0;
    rect->y = gui.height - gui.taskbar_height;
    rect->width = gui.width;
    rect->height = gui.taskbar ? gui.taskbar_height : 0;
}

void gui_taskbar_invalidate(void)
{
    struct e93_rect rect;

    gui_taskbar_rect(&rect);
    gui_invalidate(&rect);
}

// The button of a window on the taskbar: they share the room after the
// first button
static void task_rect(int index, struct e93_rect * rect)
{
    struct e93_rect start;

    start_rect(&start);

    int left = start.x + start.width + 6;
    int each = minimum((gui.width - left - 2) / maximum(gui.task_count, 1), TASK_BUTTON_WIDTH);

    rect->x = left + index * each;
    rect->y = start.y;
    rect->width = each - 3;
    rect->height = start.height;
}

// A button of the taskbar: sunken while what it stands for is open
static void draw_bar_button(struct e93_rect * rect, const char * text, int down, uint32_t flags)
{
    e93_gui_draw_edge(rect->x, rect->y, rect->width, rect->height, down ? E93_GUI_EDGE_SUNKEN : E93_GUI_EDGE_RAISED);
    rect->x += 4 + down;
    rect->y += down;
    rect->width -= 8;
    gui_draw_text(rect, text, E93_GUI_COLOR_TEXT, flags);
}

void gui_taskbar_paint(const struct e93_rect * damage)
{
    struct e93_rect rect;

    gui_taskbar_rect(&rect);
    gui_fill(&rect, E93_GUI_COLOR_FACE);
    e93_gfx_hline(rect.x, rect.y + 1, rect.width, E93_GUI_COLOR_LIGHT);

    start_rect(&rect);

    if (gui_intersect(&rect, damage, NULL))
    {
        draw_bar_button(&rect, gui.start_text, gui.popup != NULL && gui.popup_window == NULL,
                        E93_GUI_CENTER | GUI_TEXT_BOLD);
    }

    for (int i = 0; i < gui.task_count; i++)
    {
        int active = (gui.tasks[i] == gui_active());

        task_rect(i, &rect);

        if (rect.width > 8 && gui_intersect(&rect, damage, NULL))
        {
            draw_bar_button(&rect, gui.tasks[i]->title, active, active ? GUI_TEXT_BOLD : 0);
        }
    }
}

void gui_taskbar_mouse_down(int x, int y)
{
    struct e93_rect rect;

    start_rect(&rect);

    if (gui_inside(&rect, x, y))
    {
        if (gui.start_menu != NULL)
        {
            gui_popup_open(NULL, 0);
            gui.capture = (gui.popup != NULL) ? GUI_CAPTURE_MENU : GUI_CAPTURE_NONE;
        }

        return;
    }

    for (int i = 0; i < gui.task_count; i++)
    {
        struct e93_gui_window * window = gui.tasks[i];

        task_rect(i, &rect);

        if (!gui_inside(&rect, x, y))
        {
            continue;
        }

        // The button of the active window puts it away, another one
        // brings its window to the front
        if (window == gui_active() && !(window->flags & E93_GUI_WINDOW_NO_MINIMIZE))
        {
            e93_gui_minimize(window);
        }
        else
        {
            e93_gui_activate(window);
        }

        return;
    }
}
