/* DESCRIPTION: E93 User-Mode GUI Library Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The windows of the GUI library: what is drawn again and in which
// order, the frames of the windows, the pointer, and what the mouse and
// the keys do. The controls are in gui_control.c, the menus and the
// taskbar in gui_menu.c.

#include "gui_internal.h"

struct gui_state e93_gui_state;

// How much of a window stays on the screen when it is moved off it
#define WINDOW_KEPT 40

// The pointer: an arrow with its tip at the top left, black (B) with a
// white (W) inside; the rest (N) is not drawn
#define B E93_COLOR_BLACK
#define W E93_COLOR_WHITE
#define N 0xFF

static const uint8_t pointer_picture[GUI_POINTER_WIDTH * GUI_POINTER_HEIGHT] = {
    B, N, N, N, N, N, N, N, N, N, N,
    B, B, N, N, N, N, N, N, N, N, N,
    B, W, B, N, N, N, N, N, N, N, N,
    B, W, W, B, N, N, N, N, N, N, N,
    B, W, W, W, B, N, N, N, N, N, N,
    B, W, W, W, W, B, N, N, N, N, N,
    B, W, W, W, W, W, B, N, N, N, N,
    B, W, W, W, W, W, W, B, N, N, N,
    B, W, W, W, W, W, W, W, B, N, N,
    B, W, W, W, W, W, W, W, W, B, N,
    B, W, W, W, W, W, B, B, B, B, B,
    B, W, W, B, W, W, B, N, N, N, N,
    B, W, B, N, B, W, W, B, N, N, N,
    B, B, N, N, B, W, W, B, N, N, N,
    B, N, N, N, N, B, W, W, B, N, N,
    N, N, N, N, N, B, W, W, B, N, N,
    N, N, N, N, N, N, B, B, N, N, N,
};

#undef B
#undef W
#undef N

void gui_clear(void * memory, uint32_t size)
{
    uint8_t * bytes = memory;

    for (uint32_t i = 0; i < size; i++)
    {
        bytes[i] = 0;
    }
}

static int minimum(int first, int second)
{
    return (first < second) ? first : second;
}

static int maximum(int first, int second)
{
    return (first > second) ? first : second;
}

int gui_intersect(const struct e93_rect * first, const struct e93_rect * second, struct e93_rect * part)
{
    int left = maximum(first->x, second->x);
    int top = maximum(first->y, second->y);
    int right = minimum(first->x + first->width, second->x + second->width);
    int bottom = minimum(first->y + first->height, second->y + second->height);

    if (right <= left || bottom <= top)
    {
        return 0;
    }

    if (part != NULL)
    {
        part->x = left;
        part->y = top;
        part->width = right - left;
        part->height = bottom - top;
    }

    return 1;
}

int gui_contains(const struct e93_rect * outer, const struct e93_rect * inner)
{
    return inner->x >= outer->x && inner->y >= outer->y && inner->x + inner->width <= outer->x + outer->width &&
           inner->y + inner->height <= outer->y + outer->height;
}

int gui_inside(const struct e93_rect * rect, int x, int y)
{
    return x >= rect->x && y >= rect->y && x < rect->x + rect->width && y < rect->y + rect->height;
}

void gui_invalidate(const struct e93_rect * rect)
{
    struct e93_rect screen = {0, 0, gui.width, gui.height};
    struct e93_rect part;

    if (!gui.started || !gui_intersect(rect, &screen, &part))
    {
        return;
    }

    for (int i = 0; i < gui.damage_count; i++)
    {
        if (gui_contains(&gui.damage[i], &part))
        {
            return;
        }
    }

    // Those that the new one has are not needed any more
    for (int i = 0; i < gui.damage_count; i++)
    {
        if (gui_contains(&part, &gui.damage[i]))
        {
            gui.damage[i] = gui.damage[--gui.damage_count];
            i--;
        }
    }

    if (gui.damage_count < GUI_DAMAGE_MAX)
    {
        gui.damage[gui.damage_count++] = part;
        return;
    }

    // No room: the last one grows until it has the new one too
    struct e93_rect * last = &gui.damage[GUI_DAMAGE_MAX - 1];
    int right = maximum(last->x + last->width, part.x + part.width);
    int bottom = maximum(last->y + last->height, part.y + part.height);

    last->x = minimum(last->x, part.x);
    last->y = minimum(last->y, part.y);
    last->width = right - last->x;
    last->height = bottom - last->y;
}

int gui_clip(const struct e93_rect * rect, struct e93_rect * saved)
{
    struct e93_rect part;

    e93_gfx_get_clip(saved);

    if (!gui_intersect(rect, saved, &part))
    {
        return 0;
    }

    e93_gfx_set_clip(part.x, part.y, part.width, part.height);
    return 1;
}

void gui_unclip(const struct e93_rect * saved)
{
    e93_gfx_set_clip(saved->x, saved->y, saved->width, saved->height);
}

void gui_fill(const struct e93_rect * rect, int color)
{
    e93_gfx_fill_rect(rect->x, rect->y, rect->width, rect->height, color);
}

// The bytes of a line of text, up to its end or a '\n'
static int line_bytes(const char * text)
{
    int length = 0;

    while (text[length] != '\0' && text[length] != '\n')
    {
        length++;
    }

    return length;
}

void gui_draw_text(const struct e93_rect * box, const char * text, int color, uint32_t flags)
{
    struct e93_rect saved;

    if (text == NULL || !gui_clip(box, &saved))
    {
        return;
    }

    int lines = 1;

    for (const char * byte = text; *byte != '\0'; byte++)
    {
        lines += (*byte == '\n');
    }

    // The lines are in the middle of the box, or from its top if it is
    // too low for them
    int y = box->y + maximum(box->height - lines * gui.char_height, 0) / 2;

    for (int i = 0; i < lines; i++)
    {
        char line[GUI_TEXT_SIZE];
        int length = minimum(line_bytes(text), GUI_TEXT_SIZE - 1);

        for (int j = 0; j < length; j++)
        {
            line[j] = text[j];
        }

        line[length] = '\0';
        text += line_bytes(text);
        text += (*text == '\n');

        int width = e93_gfx_text_length(line) * gui.char_width;
        int x = box->x;
        int line_color = color;

        if (flags & E93_GUI_CENTER)
        {
            x += (box->width - width) / 2;
        }
        else if (flags & E93_GUI_RIGHT)
        {
            x += box->width - width;
        }

        if (flags & E93_GUI_DISABLED)
        {
            // Gray, with a light copy below it to the right
            e93_gfx_text(x + 1, y + 1, line, E93_GUI_COLOR_LIGHT, E93_GFX_NO_BACKGROUND);
            line_color = E93_GUI_COLOR_SHADOW;
        }

        e93_gfx_text(x, y, line, line_color, E93_GFX_NO_BACKGROUND);

        if (flags & GUI_TEXT_BOLD)
        {
            e93_gfx_text(x + 1, y, line, line_color, E93_GFX_NO_BACKGROUND);
        }

        y += gui.char_height;
    }

    gui_unclip(&saved);
}

// The colors of the edges: the outer line at the top and the left, at
// the bottom and the right, then the inner line in the same way
static const uint8_t edge_colors[][4] = {
    {E93_GUI_COLOR_FACE, E93_GUI_COLOR_DARK, E93_GUI_COLOR_LIGHT, E93_GUI_COLOR_SHADOW},
    {E93_GUI_COLOR_LIGHT, E93_GUI_COLOR_DARK, E93_GUI_COLOR_FACE, E93_GUI_COLOR_SHADOW},
    {E93_GUI_COLOR_SHADOW, E93_GUI_COLOR_LIGHT, E93_GUI_COLOR_DARK, E93_GUI_COLOR_FACE},
    {E93_GUI_COLOR_DARK, E93_GUI_COLOR_DARK, E93_GUI_COLOR_SHADOW, E93_GUI_COLOR_SHADOW},
    {E93_GUI_COLOR_SHADOW, E93_GUI_COLOR_LIGHT, E93_GUI_COLOR_LIGHT, E93_GUI_COLOR_SHADOW},
    {E93_GUI_COLOR_SHADOW, E93_GUI_COLOR_LIGHT, 0, 0},
    {E93_GUI_COLOR_LIGHT, E93_GUI_COLOR_SHADOW, 0, 0},
};

// A line around a rectangle in two colors: the bottom and the right
// have the corners that the two share
static void edge_line(int x, int y, int width, int height, int top_left, int bottom_right)
{
    e93_gfx_hline(x, y, width - 1, top_left);
    e93_gfx_vline(x, y + 1, height - 2, top_left);
    e93_gfx_hline(x, y + height - 1, width, bottom_right);
    e93_gfx_vline(x + width - 1, y, height - 1, bottom_right);
}

void e93_gui_draw_edge(int x, int y, int width, int height, int style)
{
    if (style < 0 || style > E93_GUI_EDGE_THIN_RAISED || width < 2 || height < 2)
    {
        return;
    }

    edge_line(x, y, width, height, edge_colors[style][0], edge_colors[style][1]);

    if (style < E93_GUI_EDGE_THIN_SUNKEN && width >= 4 && height >= 4)
    {
        edge_line(x + 1, y + 1, width - 2, height - 2, edge_colors[style][2], edge_colors[style][3]);
    }
}

struct e93_gui_event * gui_post(int type, struct e93_gui_window * window, struct e93_gui_control * control, int id,
                                int value)
{
    // An event that has no room is written, but not kept
    static struct e93_gui_event dropped;
    struct e93_gui_event * event = (gui.event_count < GUI_EVENT_MAX) ? &gui.events[gui.event_count++] : &dropped;

    gui_clear(event, sizeof(*event));
    event->type = type;
    event->window = window;
    event->control = control;
    event->id = id;
    event->value = value;
    return event;
}

// The windows

static int minimized(const struct e93_gui_window * window)
{
    return (window->flags & E93_GUI_WINDOW_MINIMIZED) != 0;
}

struct e93_gui_window * gui_active(void)
{
    for (int i = gui.window_count - 1; i >= 0; i--)
    {
        if (!minimized(gui.windows[i]))
        {
            return gui.windows[i];
        }
    }

    return NULL;
}

void e93_gui_get_frame(const struct e93_gui_window * window, struct e93_rect * frame)
{
    frame->x = window->x;
    frame->y = window->y;
    frame->width = window->client_width + 2 * gui.border;
    frame->height = window->client_height + 2 * gui.border + gui.title_height +
                    ((window->menu_count > 0) ? gui.menu_height : 0);
}

void e93_gui_get_client(const struct e93_gui_window * window, struct e93_rect * client)
{
    client->x = window->x + gui.border;
    client->y = window->y + gui.border + gui.title_height + ((window->menu_count > 0) ? gui.menu_height : 0);
    client->width = window->client_width;
    client->height = window->client_height;
}

// The title bar; the last row of the title's height is left between it
// and what is below it
void gui_title_rect(const struct e93_gui_window * window, struct e93_rect * rect)
{
    rect->x = window->x + gui.border;
    rect->y = window->y + gui.border;
    rect->width = window->client_width;
    rect->height = gui.title_height - 1;
}

void gui_menu_bar_rect(const struct e93_gui_window * window, struct e93_rect * rect)
{
    rect->x = window->x + gui.border;
    rect->y = window->y + gui.border + gui.title_height;
    rect->width = window->client_width;
    rect->height = (window->menu_count > 0) ? gui.menu_height : 0;
}

static int has_title_button(const struct e93_gui_window * window, int which)
{
    if (which == GUI_TITLE_CLOSE)
    {
        return !(window->flags & E93_GUI_WINDOW_NO_CLOSE);
    }

    return gui.taskbar && !(window->flags & (E93_GUI_WINDOW_NO_MINIMIZE | E93_GUI_WINDOW_NO_TASK));
}

// A button of the title bar: the close button is at the right, the
// minimize button to its left. Returns 0 if the window does not have it.
static int title_button_rect(const struct e93_gui_window * window, int which, struct e93_rect * rect)
{
    struct e93_rect title;

    gui_title_rect(window, &title);
    rect->height = title.height - 4;
    rect->width = rect->height + 2;
    rect->y = title.y + 2;
    rect->x = title.x + title.width - 2 - rect->width;

    if (which == GUI_TITLE_MINIMIZE && has_title_button(window, GUI_TITLE_CLOSE))
    {
        rect->x -= rect->width + 2;
    }

    return has_title_button(window, which);
}

void gui_invalidate_window(const struct e93_gui_window * window)
{
    struct e93_rect frame;

    e93_gui_get_frame(window, &frame);
    gui_invalidate(&frame);
}

// What a window shows differently when it is, or is not, the active one:
// its title bar, and the control that gets the keys
static void invalidate_active_parts(const struct e93_gui_window * window)
{
    struct e93_rect rect;

    if (window == NULL)
    {
        return;
    }

    gui_title_rect(window, &rect);
    gui_invalidate(&rect);

    if (window->focus != NULL)
    {
        e93_gui_redraw(window->focus);
    }
}

static int window_index(const struct e93_gui_window * window)
{
    for (int i = 0; i < gui.window_count; i++)
    {
        if (gui.windows[i] == window)
        {
            return i;
        }
    }

    return -1;
}

int e93_gui_is_shown(const struct e93_gui_window * window)
{
    return window_index(window) >= 0;
}

static void draw_title_button(const struct e93_gui_window * window, int which)
{
    struct e93_rect rect;

    if (!title_button_rect(window, which, &rect))
    {
        return;
    }

    int held = gui.capture == GUI_CAPTURE_TITLE_BUTTON && gui.capture_window == window &&
               gui.capture_part == which && gui.capture_inside;

    gui_fill(&rect, E93_GUI_COLOR_FACE);
    e93_gui_draw_edge(rect.x, rect.y, rect.width, rect.height, held ? E93_GUI_EDGE_SUNKEN : E93_GUI_EDGE_RAISED);

    // The picture is in the middle, and moves with the button
    int size = maximum(minimum(rect.height - 7, 7), 3);
    int x = rect.x + (rect.width - size - 1) / 2 + held;
    int y = rect.y + (rect.height - size) / 2 + held;

    if (which == GUI_TITLE_MINIMIZE)
    {
        e93_gfx_fill_rect(x, y + size - 2, size - 1, 2, E93_GUI_COLOR_TEXT);
        return;
    }

    // A cross of two lines, each two pixels wide
    for (int i = 0; i < size; i++)
    {
        e93_gfx_hline(x + i, y + i, 2, E93_GUI_COLOR_TEXT);
        e93_gfx_hline(x + size - 1 - i, y + i, 2, E93_GUI_COLOR_TEXT);
    }
}

// The frame of a window: its edge, the title bar and the menu bar
static void paint_frame(const struct e93_gui_window * window)
{
    struct e93_rect frame;
    struct e93_rect title;
    struct e93_rect button;
    int active = (window == gui_active());

    e93_gui_get_frame(window, &frame);
    gui_title_rect(window, &title);

    e93_gui_draw_edge(frame.x, frame.y, frame.width, frame.height, E93_GUI_EDGE_WINDOW);
    e93_gfx_rect(frame.x + 2, frame.y + 2, frame.width - 4, frame.height - 4, E93_GUI_COLOR_FACE);
    e93_gfx_hline(title.x, title.y + title.height, title.width, E93_GUI_COLOR_FACE);
    gui_fill(&title, active ? E93_GUI_COLOR_TITLE : E93_GUI_COLOR_INACTIVE);

    // The title ends before the buttons
    struct e93_rect text = {title.x + 3, title.y, title.width - 5, title.height};

    for (int which = GUI_TITLE_CLOSE; which <= GUI_TITLE_MINIMIZE; which++)
    {
        if (title_button_rect(window, which, &button))
        {
            text.width = minimum(text.width, button.x - 2 - text.x);
            draw_title_button(window, which);
        }
    }

    gui_draw_text(&text, window->title, active ? E93_GUI_COLOR_TITLE_TEXT : E93_GUI_COLOR_INACTIVE_TEXT,
                  GUI_TEXT_BOLD);

    if (window->menu_count > 0)
    {
        gui_bar_paint(window);
    }
}

// Draws the part of a window that is in the damaged rectangle
static void paint_window(struct e93_gui_window * window, const struct e93_rect * damage)
{
    struct e93_rect client;
    struct e93_rect part;
    struct e93_rect saved;
    struct e93_rect rect;

    e93_gui_get_client(window, &client);

    if (!gui_contains(&client, damage))
    {
        paint_frame(window);
    }

    if (!gui_intersect(&client, damage, &part) || !gui_clip(&part, &saved))
    {
        return;
    }

    // A control that draws all of its rectangle and has all of the
    // damage is drawn alone, so that it does not flicker
    struct e93_gui_control * alone = NULL;

    for (struct e93_gui_control * control = window->controls; control != NULL; control = control->next)
    {
        gui_control_rect(control, &rect);

        if (control->flags & E93_GUI_HIDDEN)
        {
            continue;
        }

        if (gui_control_opaque(control) && gui_contains(&rect, &part))
        {
            alone = control;
        }
        else if (alone != NULL && gui_intersect(&rect, &part, NULL))
        {
            // Another one is drawn over it
            alone = NULL;
            break;
        }
    }

    if (alone != NULL)
    {
        gui_control_paint(alone);
        gui_unclip(&saved);
        return;
    }

    gui_fill(&part, E93_GUI_COLOR_FACE);

    for (struct e93_gui_control * control = window->controls; control != NULL; control = control->next)
    {
        gui_control_rect(control, &rect);

        if (!(control->flags & E93_GUI_HIDDEN) && gui_intersect(&rect, &part, NULL))
        {
            gui_control_paint(control);
        }
    }

    gui_unclip(&saved);
}

// The frame of the window that the mouse moves: a black line with a
// white one inside it
static void outline_edges(struct e93_rect edges[4])
{
    const struct e93_rect * frame = &gui.outline_rect;

    edges[0] = (struct e93_rect) {frame->x, frame->y, frame->width, 2};
    edges[1] = (struct e93_rect) {frame->x, frame->y + frame->height - 2, frame->width, 2};
    edges[2] = (struct e93_rect) {frame->x, frame->y, 2, frame->height};
    edges[3] = (struct e93_rect) {frame->x + frame->width - 2, frame->y, 2, frame->height};
}

static void invalidate_outline(void)
{
    struct e93_rect edges[4];

    outline_edges(edges);

    for (int i = 0; i < 4; i++)
    {
        gui_invalidate(&edges[i]);
    }
}

static void pointer_rect(struct e93_rect * rect)
{
    rect->x = gui.pointer_x;
    rect->y = gui.pointer_y;
    rect->width = GUI_POINTER_WIDTH;
    rect->height = GUI_POINTER_HEIGHT;
}

// Draws everything that shows in a rectangle, from the back to the front
static void paint_damage(const struct e93_rect * damage)
{
    struct e93_rect rect;
    int first = 0;
    int background = 1;

    e93_gfx_set_clip(damage->x, damage->y, damage->width, damage->height);
    gui_taskbar_rect(&rect);

    if (gui.popup != NULL && gui_contains(&gui.popup_rect, damage))
    {
        // All of it is in the open menu
        gui_popup_paint(damage);
        return;
    }

    if (gui.taskbar && gui_contains(&rect, damage))
    {
        first = gui.window_count;
        background = 0;
    }

    // What is behind a window that has all of the rectangle is not drawn
    for (int i = gui.window_count - 1; i >= first; i--)
    {
        e93_gui_get_frame(gui.windows[i], &rect);

        if (!minimized(gui.windows[i]) && gui_contains(&rect, damage))
        {
            first = i;
            background = 0;
            break;
        }
    }

    if (background)
    {
        gui_fill(damage, gui.desktop_color);
    }

    for (int i = first; i < gui.window_count; i++)
    {
        e93_gui_get_frame(gui.windows[i], &rect);

        if (!minimized(gui.windows[i]) && gui_intersect(&rect, damage, NULL))
        {
            paint_window(gui.windows[i], damage);
        }
    }

    gui_taskbar_rect(&rect);

    if (gui.taskbar && gui_intersect(&rect, damage, NULL))
    {
        gui_taskbar_paint(damage);
    }

    if (gui.popup != NULL && gui_intersect(&gui.popup_rect, damage, NULL))
    {
        gui_popup_paint(damage);
    }

    if (gui.outline)
    {
        const struct e93_rect * frame = &gui.outline_rect;

        e93_gfx_rect(frame->x, frame->y, frame->width, frame->height, E93_GUI_COLOR_DARK);
        e93_gfx_rect(frame->x + 1, frame->y + 1, frame->width - 2, frame->height - 2, E93_GUI_COLOR_LIGHT);
    }
}

void e93_gui_update(void)
{
    struct e93_rect pointer;
    int draw_pointer = gui.pointer_moved;

    if (!gui.started)
    {
        return;
    }

    pointer_rect(&pointer);

    while (gui.damage_count > 0)
    {
        struct e93_rect damage = gui.damage[--gui.damage_count];

        paint_damage(&damage);
        draw_pointer |= gui_intersect(&damage, &pointer, NULL);
    }

    // The pointer is in front of everything
    if (gui.has_mouse && draw_pointer)
    {
        e93_gfx_set_clip(pointer.x, pointer.y, pointer.width, pointer.height);
        e93_gfx_image(pointer.x, pointer.y, pointer.width, pointer.height, pointer_picture, 0xFF);
    }

    gui.pointer_moved = 0;
    e93_gfx_reset_clip();
}

int e93_gui_init(void)
{
    struct e93_gfx_info info;

    if (e93_gfx_info(&info) < 0)
    {
        return -1;
    }

    if (!info.graphics &&
        (e93_gfx_set_mode(E93_GFX_DEFAULT_MODE) < 0 || e93_gfx_info(&info) < 0 || !info.graphics))
    {
        return -1;
    }

    gui_clear(&gui, sizeof(gui));
    gui.info = info;
    gui.width = info.width;
    gui.height = info.height;
    gui.char_width = info.char_width;
    gui.char_height = info.char_height;
    gui.border = 3;
    gui.title_height = gui.char_height + 3;
    gui.menu_height = gui.char_height + 4;
    gui.item_height = gui.char_height + 2;
    gui.scroll_size = (gui.char_height >= 14) ? 16 : 11;
    gui.desktop_color = E93_GUI_COLOR_DESKTOP;
    gui.popup_hot = -1;

    gui.has_mouse = e93_mouse(&gui.mouse, 0) >= 0;
    gui.pointer_x = gui.has_mouse ? gui.mouse.x : 0;
    gui.pointer_y = gui.has_mouse ? gui.mouse.y : 0;
    gui.buttons = gui.has_mouse ? gui.mouse.buttons : 0;
    gui.started = 1;

    struct e93_rect screen = {0, 0, gui.width, gui.height};

    e93_gfx_reset_clip();
    gui_invalidate(&screen);
    return 0;
}

const struct e93_gfx_info * e93_gui_info(void)
{
    return &gui.info;
}

int e93_gui_has_mouse(void)
{
    return gui.has_mouse;
}

void e93_gui_get_desktop(struct e93_rect * area)
{
    area->x = 0;
    area->y = 0;
    area->width = gui.width;
    area->height = gui.height - (gui.taskbar ? gui.taskbar_height : 0);
}

void e93_gui_set_desktop(int color)
{
    struct e93_rect screen = {0, 0, gui.width, gui.height};

    gui.desktop_color = color;
    gui_invalidate(&screen);
}

void e93_gui_set_taskbar(const char * start_text, struct e93_gui_menu * menu)
{
    struct e93_rect screen = {0, 0, gui.width, gui.height};

    gui.taskbar = 1;
    gui.taskbar_height = gui.char_height + 12;
    gui.start_text = (start_text != NULL) ? start_text : "Start";
    gui.start_menu = menu;
    gui_invalidate(&screen);
}

// Puts a window where it is asked for: in the middle with
// E93_GUI_CENTERED, and so that a part of its title bar is on the desktop
static void place_window(struct e93_gui_window * window, int x, int y)
{
    struct e93_rect desktop;
    struct e93_rect frame;

    e93_gui_get_desktop(&desktop);
    e93_gui_get_frame(window, &frame);

    if (x == E93_GUI_CENTERED)
    {
        x = (desktop.width - frame.width) / 2;
    }

    if (y == E93_GUI_CENTERED)
    {
        y = maximum((desktop.height - frame.height) / 2, 0);
    }

    x = maximum(x, WINDOW_KEPT - frame.width);
    x = minimum(x, desktop.width - WINDOW_KEPT);
    y = minimum(y, desktop.height - gui.title_height - gui.border);
    window->x = x;
    window->y = maximum(y, 0);
}

void e93_gui_window(struct e93_gui_window * window, const char * title, int x, int y, int client_width,
                    int client_height, uint32_t flags)
{
    gui_clear(window, sizeof(*window));
    window->title = title;
    window->client_width = client_width;
    window->client_height = client_height;
    window->flags = flags & ~(uint32_t) E93_GUI_WINDOW_MINIMIZED;
    place_window(window, x, y);
}

void e93_gui_set_menu(struct e93_gui_window * window, struct e93_gui_menu * menus, int count)
{
    if (gui.popup_window == window)
    {
        gui_popup_close();
    }

    // The frame is higher with a menu bar
    if (e93_gui_is_shown(window))
    {
        gui_invalidate_window(window);
    }

    window->menus = menus;
    window->menu_count = (menus != NULL) ? count : 0;

    if (e93_gui_is_shown(window))
    {
        gui_invalidate_window(window);
    }
}

static void end_capture(void)
{
    if (gui.outline)
    {
        invalidate_outline();
        gui.outline = 0;
    }

    if (gui.capture == GUI_CAPTURE_CONTROL && gui.capture_control != NULL)
    {
        gui.capture_control->pressed = 0;
    }

    gui.capture = GUI_CAPTURE_NONE;
    gui.capture_window = NULL;
    gui.capture_control = NULL;
}

void e93_gui_activate(struct e93_gui_window * window)
{
    int index = window_index(window);
    struct e93_gui_window * before = gui_active();

    if (index < 0)
    {
        return;
    }

    for (int i = index; i + 1 < gui.window_count; i++)
    {
        gui.windows[i] = gui.windows[i + 1];
    }

    gui.windows[gui.window_count - 1] = window;
    window->flags &= ~(uint32_t) E93_GUI_WINDOW_MINIMIZED;

    if (before != window)
    {
        invalidate_active_parts(before);
        gui_invalidate_window(window);
        gui_taskbar_invalidate();
    }
}

// The first control of a window after a control (or of the window) that
// takes the keys, forward or back; NULL if no other one does
static struct e93_gui_control * next_focus(struct e93_gui_window * window, struct e93_gui_control * from,
                                           int back)
{
    struct e93_gui_control * first = NULL;
    struct e93_gui_control * last = NULL;
    struct e93_gui_control * before = NULL;
    struct e93_gui_control * after = NULL;
    int passed = (from == NULL);

    for (struct e93_gui_control * control = window->controls; control != NULL; control = control->next)
    {
        if (control == from)
        {
            passed = 1;
            continue;
        }

        if (!gui_control_takes_focus(control))
        {
            continue;
        }

        first = (first == NULL) ? control : first;
        last = control;

        if (!passed)
        {
            before = control;
        }
        else if (after == NULL)
        {
            after = control;
        }
    }

    // Around from the last one to the first one, and back
    if (back)
    {
        return (before != NULL) ? before : last;
    }

    return (after != NULL) ? after : first;
}

void e93_gui_show(struct e93_gui_window * window)
{
    if (!gui.started)
    {
        return;
    }

    struct e93_gui_window * before = gui_active();

    if (window_index(window) < 0)
    {
        if (gui.window_count == E93_GUI_WINDOWS_MAX)
        {
            return;
        }

        gui.windows[gui.window_count++] = window;

        if (!(window->flags & E93_GUI_WINDOW_NO_TASK))
        {
            gui.tasks[gui.task_count++] = window;
        }
    }

    if (window->focus == NULL)
    {
        window->focus = next_focus(window, NULL, 0);
    }

    e93_gui_activate(window);

    // e93_gui_activate() found the window in front already if it is new
    if (before != window)
    {
        invalidate_active_parts(before);
    }

    gui_invalidate_window(window);
    gui_taskbar_invalidate();
}

// What changes when a window leaves the screen
static void window_left(struct e93_gui_window * window)
{
    if (gui.popup_window == window && gui.popup != NULL)
    {
        gui_popup_close();
    }

    if (gui.capture_window == window)
    {
        end_capture();
    }

    gui_invalidate_window(window);
    gui_taskbar_invalidate();
    invalidate_active_parts(gui_active());
}

void e93_gui_hide(struct e93_gui_window * window)
{
    int index = window_index(window);

    if (index < 0)
    {
        return;
    }

    for (int i = index; i + 1 < gui.window_count; i++)
    {
        gui.windows[i] = gui.windows[i + 1];
    }

    gui.window_count--;

    for (int i = 0; i < gui.task_count; i++)
    {
        if (gui.tasks[i] == window)
        {
            for (int j = i; j + 1 < gui.task_count; j++)
            {
                gui.tasks[j] = gui.tasks[j + 1];
            }

            gui.task_count--;
            break;
        }
    }

    if (gui.modal == window)
    {
        gui.modal = NULL;
    }

    window->flags &= ~(uint32_t) E93_GUI_WINDOW_MINIMIZED;
    window_left(window);
}

void e93_gui_minimize(struct e93_gui_window * window)
{
    if (window_index(window) < 0 || minimized(window))
    {
        return;
    }

    // Still drawn as it was, to know what it leaves
    gui_invalidate_window(window);
    window->flags |= E93_GUI_WINDOW_MINIMIZED;
    window_left(window);
}

void e93_gui_move(struct e93_gui_window * window, int x, int y)
{
    int shown = e93_gui_is_shown(window) && !minimized(window);

    if (shown)
    {
        gui_invalidate_window(window);
    }

    place_window(window, x, y);

    if (shown)
    {
        gui_invalidate_window(window);
    }
}

void e93_gui_set_title(struct e93_gui_window * window, const char * title)
{
    struct e93_rect rect;

    window->title = title;

    if (e93_gui_is_shown(window))
    {
        gui_title_rect(window, &rect);
        gui_invalidate(&rect);
        gui_taskbar_invalidate();
    }
}

void e93_gui_set_modal(struct e93_gui_window * window)
{
    gui.modal = window;
}

void e93_gui_redraw_window(struct e93_gui_window * window)
{
    if (e93_gui_is_shown(window) && !minimized(window))
    {
        gui_invalidate_window(window);
    }
}

void e93_gui_set_focus(struct e93_gui_control * control)
{
    struct e93_gui_window * window = control->window;
    struct e93_gui_control * before = window->focus;

    if (before == control || !gui_control_takes_focus(control))
    {
        return;
    }

    window->focus = control;

    if (before != NULL)
    {
        e93_gui_redraw(before);
    }

    e93_gui_redraw(control);

    // The default button is framed only while no other button has the keys
    for (struct e93_gui_control * other = window->controls; other != NULL; other = other->next)
    {
        if (other->kind == E93_GUI_BUTTON && (other->flags & E93_GUI_DEFAULT))
        {
            e93_gui_redraw(other);
        }
    }
}

// The mouse

// The window that shows at a point, or NULL
static struct e93_gui_window * window_at(int x, int y)
{
    for (int i = gui.window_count - 1; i >= 0; i--)
    {
        struct e93_rect frame;

        e93_gui_get_frame(gui.windows[i], &frame);

        if (!minimized(gui.windows[i]) && gui_inside(&frame, x, y))
        {
            return gui.windows[i];
        }
    }

    return NULL;
}

// The control of a window that the mouse uses at a point: the one that
// was added last
static struct e93_gui_control * control_at(struct e93_gui_window * window, int x, int y)
{
    struct e93_gui_control * found = NULL;

    for (struct e93_gui_control * control = window->controls; control != NULL; control = control->next)
    {
        struct e93_rect rect;

        gui_control_rect(control, &rect);

        if (gui_inside(&rect, x, y) && gui_control_usable(control) && control->kind != E93_GUI_LABEL &&
            control->kind != E93_GUI_GROUPBOX && control->kind != E93_GUI_PROGRESS)
        {
            found = control;
        }
    }

    return found;
}

static void invalidate_title_button(void)
{
    struct e93_rect rect;

    if (title_button_rect(gui.capture_window, gui.capture_part, &rect))
    {
        gui_invalidate(&rect);
    }
}

static void left_down(int x, int y)
{
    struct e93_rect rect;

    // A click outside an open menu closes it, and is then used as any other
    if (gui.popup != NULL && gui_menu_mouse_down(x, y))
    {
        return;
    }

    gui_taskbar_rect(&rect);

    if (gui.taskbar && gui_inside(&rect, x, y))
    {
        if (gui.modal == NULL)
        {
            gui_taskbar_mouse_down(x, y);
        }

        return;
    }

    struct e93_gui_window * window = window_at(x, y);

    if (window == NULL || (gui.modal != NULL && window != gui.modal))
    {
        return;
    }

    e93_gui_activate(window);

    for (int which = GUI_TITLE_CLOSE; which <= GUI_TITLE_MINIMIZE; which++)
    {
        if (title_button_rect(window, which, &rect) && gui_inside(&rect, x, y))
        {
            gui.capture = GUI_CAPTURE_TITLE_BUTTON;
            gui.capture_window = window;
            gui.capture_part = which;
            gui.capture_inside = 1;
            gui_invalidate(&rect);
            return;
        }
    }

    gui_title_rect(window, &rect);

    if (gui_inside(&rect, x, y))
    {
        gui.capture = GUI_CAPTURE_MOVE;
        gui.capture_window = window;
        gui.grab_x = x - window->x;
        gui.grab_y = y - window->y;
        e93_gui_get_frame(window, &gui.outline_rect);
        return;
    }

    gui_menu_bar_rect(window, &rect);

    if (gui_inside(&rect, x, y))
    {
        int index = gui_bar_hit(window, x, y);

        if (index >= 0)
        {
            gui_popup_open(window, index);
            gui.capture = GUI_CAPTURE_MENU;
        }

        return;
    }

    e93_gui_get_client(window, &rect);

    struct e93_gui_control * control = gui_inside(&rect, x, y) ? control_at(window, x, y) : NULL;

    if (control != NULL)
    {
        e93_gui_set_focus(control);
        gui.capture = GUI_CAPTURE_CONTROL;
        gui.capture_window = window;
        gui.capture_control = control;
        gui_control_mouse_down(control, x, y);
    }
}

static void left_held(int x, int y)
{
    struct e93_rect rect;

    switch (gui.capture)
    {
        case GUI_CAPTURE_MOVE:
        {
            // The window is put where its frame is when the button is let go
            struct e93_gui_window moved = *gui.capture_window;

            place_window(&moved, x - gui.grab_x, y - gui.grab_y);

            if (gui.outline && moved.x == gui.outline_rect.x && moved.y == gui.outline_rect.y)
            {
                break;
            }

            if (gui.outline)
            {
                invalidate_outline();
            }

            gui.outline = 1;
            gui.outline_rect.x = moved.x;
            gui.outline_rect.y = moved.y;
            invalidate_outline();
            break;
        }

        case GUI_CAPTURE_TITLE_BUTTON:
        {
            int inside = title_button_rect(gui.capture_window, gui.capture_part, &rect) && gui_inside(&rect, x, y);

            if (inside != gui.capture_inside)
            {
                gui.capture_inside = inside;
                gui_invalidate(&rect);
            }

            break;
        }

        case GUI_CAPTURE_CONTROL:
            gui_control_mouse_move(gui.capture_control, x, y);
            break;

        case GUI_CAPTURE_MENU:
            gui_menu_mouse_move(x, y);
            break;

        default:
            break;
    }
}

static void left_up(int x, int y)
{
    int capture = gui.capture;
    struct e93_gui_window * window = gui.capture_window;
    struct e93_gui_control * control = gui.capture_control;

    switch (capture)
    {
        case GUI_CAPTURE_MOVE:
            if (gui.outline)
            {
                int to_x = gui.outline_rect.x;
                int to_y = gui.outline_rect.y;

                end_capture();
                e93_gui_move(window, to_x, to_y);
            }

            break;

        case GUI_CAPTURE_TITLE_BUTTON:
            invalidate_title_button();

            if (!gui.capture_inside)
            {
                break;
            }

            if (gui.capture_part == GUI_TITLE_CLOSE)
            {
                gui_post(E93_GUI_EVENT_CLOSE, window, NULL, 0, 0);
            }
            else
            {
                gui.capture = GUI_CAPTURE_NONE;
                e93_gui_minimize(window);
            }

            break;

        case GUI_CAPTURE_CONTROL:
            gui.capture = GUI_CAPTURE_NONE;
            gui_control_mouse_up(control, x, y);
            break;

        case GUI_CAPTURE_MENU:
            gui_menu_mouse_up(x, y);
            break;

        default:
            break;
    }

    gui.capture = GUI_CAPTURE_NONE;
    gui.capture_window = NULL;
    gui.capture_control = NULL;
}

static void mouse_input(void)
{
    int x = minimum(maximum(gui.mouse.x, 0), gui.width - 1);
    int y = minimum(maximum(gui.mouse.y, 0), gui.height - 1);
    int moved = (x != gui.pointer_x || y != gui.pointer_y);
    int was_down = gui.buttons & E93_MOUSE_LEFT;
    int is_down = gui.mouse.buttons & E93_MOUSE_LEFT;

    if (moved)
    {
        // What the pointer hid is drawn again
        struct e93_rect pointer;

        pointer_rect(&pointer);
        gui_invalidate(&pointer);
        gui.pointer_x = x;
        gui.pointer_y = y;
        gui.pointer_moved = 1;
    }

    gui.buttons = gui.mouse.buttons;

    if (!was_down && is_down)
    {
        left_down(x, y);
    }
    else if (was_down && is_down && moved)
    {
        left_held(x, y);
    }
    else if (was_down && !is_down)
    {
        if (moved)
        {
            left_held(x, y);
        }

        left_up(x, y);
    }
    else if (moved && gui.popup != NULL)
    {
        gui_menu_mouse_move(x, y);
    }
}

// The keys

// Presses the button of a window that has a flag; 0 if it has none
static int press_button(struct e93_gui_window * window, uint32_t flag)
{
    for (struct e93_gui_control * control = window->controls; control != NULL; control = control->next)
    {
        if (control->kind == E93_GUI_BUTTON && (control->flags & flag) && gui_control_usable(control))
        {
            gui_post(E93_GUI_EVENT_COMMAND, window, control, control->id, 0);
            return 1;
        }
    }

    return 0;
}

// Goes to the next window: the one at the back that is not the active
// one comes to the front (from the taskbar too, if it was minimized)
static void next_window(void)
{
    struct e93_gui_window * active = gui_active();

    for (int i = 0; i < gui.window_count; i++)
    {
        if (gui.windows[i] != active)
        {
            e93_gui_activate(gui.windows[i]);
            return;
        }
    }
}

static void move_focus(struct e93_gui_window * window, int back)
{
    struct e93_gui_control * control = next_focus(window, window->focus, back);

    if (control != NULL)
    {
        e93_gui_set_focus(control);
    }
}

static void key_input(int key)
{
    struct e93_gui_window * window = gui_active();

    if (gui.popup != NULL)
    {
        gui_menu_key(key);
        return;
    }

    if (gui.capture != GUI_CAPTURE_NONE)
    {
        // The mouse is in the middle of something
        return;
    }

    if (gui.modal != NULL && window != gui.modal)
    {
        window = NULL;
    }

    if (window != NULL && window->focus != NULL && gui_control_usable(window->focus) &&
        gui_control_key(window->focus, key))
    {
        return;
    }

    switch (key)
    {
        case E93_KEY_TAB:
        case E93_KEY_DOWN:
        case E93_KEY_RIGHT:
        case E93_KEY_UP:
        case E93_KEY_LEFT:
            if (window != NULL)
            {
                move_focus(window, key == E93_KEY_UP || key == E93_KEY_LEFT);
                return;
            }

            break;

        case E93_KEY_ENTER:
            if (window != NULL && press_button(window, E93_GUI_DEFAULT))
            {
                return;
            }

            break;

        case E93_KEY_ESCAPE:
            if (window != NULL && press_button(window, E93_GUI_CANCEL))
            {
                return;
            }

            break;

        case E93_KEY_F1:
            if (window != NULL && window->menu_count > 0)
            {
                gui_popup_open(window, 0);
                gui_menu_key(E93_KEY_DOWN);
                return;
            }

            break;

        case E93_KEY_F2:
            if (gui.taskbar && gui.start_menu != NULL && gui.modal == NULL)
            {
                gui_popup_open(NULL, 0);
                gui_menu_key(E93_KEY_DOWN);
                return;
            }

            break;

        case E93_KEY_F3:
            if (gui.modal == NULL)
            {
                next_window();
                return;
            }

            break;

        case E93_KEY_F4:
            if (window != NULL && !(window->flags & E93_GUI_WINDOW_NO_CLOSE))
            {
                gui_post(E93_GUI_EVENT_CLOSE, window, NULL, 0, 0);
                return;
            }

            break;

        default:
            break;
    }

    gui_post(E93_GUI_EVENT_KEY, window, NULL, 0, 0)->key = key;
}

int e93_gui_get_event(struct e93_gui_event * event)
{
    while (gui.event_count == 0)
    {
        e93_gui_update();

        // Without a mouse, only the keys are waited for
        int events = gui.has_mouse ? e93_mouse(&gui.mouse, 1) : E93_MOUSE_EVENT_KEY;

        if (events < 0)
        {
            events = E93_MOUSE_EVENT_KEY;
        }

        if (events & E93_MOUSE_EVENT_MOUSE)
        {
            mouse_input();
        }

        if (events & E93_MOUSE_EVENT_KEY)
        {
            key_input((uint8_t) e93_read_char());
        }
    }

    *event = gui.events[0];
    gui.event_count--;

    for (int i = 0; i < gui.event_count; i++)
    {
        gui.events[i] = gui.events[i + 1];
    }

    return event->type;
}
