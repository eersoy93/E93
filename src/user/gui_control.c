/* DESCRIPTION: E93 User-Mode GUI Library Controls Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The controls of the GUI library: how each kind is drawn, and what the
// mouse and the keys do with it.

#include "gui_internal.h"

// The parts of a scroll bar that the mouse holds (the pressed of a
// control), and the items of a list box
enum
{
    PART_NONE,
    PART_BACK,           // The arrow at the top or the left
    PART_FORWARD,
    PART_PAGE_BACK,      // The track before the thumb
    PART_PAGE_FORWARD,
    PART_THUMB,
    PART_ITEMS
};

// A scroll bar: a control of its own, or the one of a list box
struct scroll
{
    struct e93_rect rect;
    int vertical;
    int position;        // 0 to maximum
    int maximum;
    int page;
    int pressed;
    int disabled;
};

// Its sizes along its length, from its start
struct scroll_sizes
{
    int length;
    int thickness;
    int arrow;           // The length of an arrow button
    int track;           // Between the arrow buttons
    int thumb;           // 0: it has none
    int thumb_start;
};

// Every other pixel: the track of a scroll bar
static const uint8_t checker_pattern[8] = {0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55};

static int minimum(int first, int second)
{
    return (first < second) ? first : second;
}

static int maximum(int first, int second)
{
    return (first > second) ? first : second;
}

static int limit(int value, int lowest, int highest)
{
    return maximum(minimum(value, highest), lowest);
}

static void inset(struct e93_rect * rect, int by)
{
    rect->x += by;
    rect->y += by;
    rect->width -= 2 * by;
    rect->height -= 2 * by;
}

void gui_control_rect(const struct e93_gui_control * control, struct e93_rect * rect)
{
    struct e93_rect client;

    e93_gui_get_client(control->window, &client);
    rect->x = client.x + control->x;
    rect->y = client.y + control->y;
    rect->width = control->width;
    rect->height = control->height;
}

int gui_control_usable(const struct e93_gui_control * control)
{
    return !(control->flags & (E93_GUI_DISABLED | E93_GUI_HIDDEN));
}

int gui_control_takes_focus(const struct e93_gui_control * control)
{
    switch (control->kind)
    {
        case E93_GUI_BUTTON:
        case E93_GUI_CHECKBOX:
        case E93_GUI_RADIO:
        case E93_GUI_TEXTBOX:
        case E93_GUI_LISTBOX:
        case E93_GUI_SCROLLBAR:
            return gui_control_usable(control);

        default:
            return 0;
    }
}

int gui_control_opaque(const struct e93_gui_control * control)
{
    // A group box is a line around other controls
    return control->kind != E93_GUI_GROUPBOX;
}

// Whether the control gets the keys now, which it shows
static int has_keys(const struct e93_gui_control * control)
{
    return control->window->focus == control && gui_active() == control->window;
}

static int disabled(const struct e93_gui_control * control)
{
    return (control->flags & E93_GUI_DISABLED) != 0;
}

static int text_color(const struct e93_gui_control * control)
{
    return disabled(control) ? E93_GUI_COLOR_SHADOW : E93_GUI_COLOR_TEXT;
}

void e93_gui_redraw(struct e93_gui_control * control)
{
    struct e93_rect rect;

    if (control->window == NULL || !e93_gui_is_shown(control->window) ||
        (control->window->flags & E93_GUI_WINDOW_MINIMIZED))
    {
        return;
    }

    gui_control_rect(control, &rect);
    gui_invalidate(&rect);
}

static struct e93_gui_event * post(struct e93_gui_control * control, int type, int value)
{
    return gui_post(type, control->window, control, control->id, value);
}

void gui_draw_check(int x, int y, int color)
{
    // Seven columns of three pixels, down to the third one and up again
    for (int i = 0; i < 7; i++)
    {
        e93_gfx_vline(x + i, y + ((i < 3) ? 2 + i : 6 - i), 3, color);
    }
}

// The scroll bars

static void scroll_measure(const struct scroll * scroll, struct scroll_sizes * sizes)
{
    sizes->length = scroll->vertical ? scroll->rect.height : scroll->rect.width;
    sizes->thickness = scroll->vertical ? scroll->rect.width : scroll->rect.height;
    sizes->arrow = minimum(sizes->thickness, sizes->length / 2);
    sizes->track = sizes->length - 2 * sizes->arrow;
    sizes->thumb = 0;
    sizes->thumb_start = sizes->arrow;

    if (scroll->maximum <= 0 || scroll->disabled)
    {
        return;
    }

    // As much of the track as the page is of everything
    int page = maximum(scroll->page, 1);
    int thumb = maximum(sizes->track * page / (scroll->maximum + page), 8);

    if (thumb < sizes->track)
    {
        sizes->thumb = thumb;
        sizes->thumb_start += (sizes->track - thumb) * limit(scroll->position, 0, scroll->maximum) /
                              scroll->maximum;
    }
}

// The rectangle of the part of a scroll bar from start along it
static void scroll_part(const struct scroll * scroll, int start, int length, struct e93_rect * rect)
{
    *rect = scroll->rect;

    if (scroll->vertical)
    {
        rect->y += start;
        rect->height = length;
    }
    else
    {
        rect->x += start;
        rect->width = length;
    }
}

// How far a point is along a scroll bar
static int scroll_along(const struct scroll * scroll, int x, int y)
{
    return scroll->vertical ? y - scroll->rect.y : x - scroll->rect.x;
}

static int scroll_hit(const struct scroll * scroll, int x, int y)
{
    struct scroll_sizes sizes;
    int along = scroll_along(scroll, x, y);

    scroll_measure(scroll, &sizes);

    if (scroll->disabled || !gui_inside(&scroll->rect, x, y))
    {
        return PART_NONE;
    }

    if (along < sizes.arrow)
    {
        return PART_BACK;
    }

    if (along >= sizes.length - sizes.arrow)
    {
        return PART_FORWARD;
    }

    if (sizes.thumb == 0)
    {
        return PART_NONE;
    }

    if (along < sizes.thumb_start)
    {
        return PART_PAGE_BACK;
    }

    return (along < sizes.thumb_start + sizes.thumb) ? PART_THUMB : PART_PAGE_FORWARD;
}

// A button with an arrow: direction 0 is up, 1 down, 2 left and 3 right
static void draw_arrow_button(const struct e93_rect * rect, int direction, int held, int gray)
{
    int rows = maximum(minimum(rect->width, rect->height) / 4, 2);
    int color = gray ? E93_GUI_COLOR_SHADOW : E93_GUI_COLOR_TEXT;

    gui_fill(rect, E93_GUI_COLOR_FACE);
    e93_gui_draw_edge(rect->x, rect->y, rect->width, rect->height,
                      held ? E93_GUI_EDGE_SUNKEN : E93_GUI_EDGE_RAISED);

    // A triangle of rows, each two pixels longer than the one before it
    for (int i = 0; i < rows; i++)
    {
        int row = (direction == 0 || direction == 2) ? i : rows - 1 - i;

        if (direction < 2)
        {
            e93_gfx_hline(rect->x + (rect->width - 1) / 2 - i + held, rect->y + (rect->height - rows) / 2 + row + held,
                          2 * i + 1, color);
        }
        else
        {
            e93_gfx_vline(rect->x + (rect->width - rows) / 2 + row + held, rect->y + (rect->height - 1) / 2 - i + held,
                          2 * i + 1, color);
        }
    }
}

static void scroll_paint(const struct scroll * scroll)
{
    struct scroll_sizes sizes;
    struct e93_rect rect;
    int gray = scroll->disabled || scroll->maximum <= 0;

    scroll_measure(scroll, &sizes);

    scroll_part(scroll, 0, sizes.arrow, &rect);
    draw_arrow_button(&rect, scroll->vertical ? 0 : 2, scroll->pressed == PART_BACK, gray);
    scroll_part(scroll, sizes.length - sizes.arrow, sizes.arrow, &rect);
    draw_arrow_button(&rect, scroll->vertical ? 1 : 3, scroll->pressed == PART_FORWARD, gray);

    // The track on both sides of the thumb
    int thumb_end = sizes.thumb_start + sizes.thumb;

    scroll_part(scroll, sizes.arrow, sizes.thumb_start - sizes.arrow, &rect);
    e93_gfx_pattern_rect(rect.x, rect.y, rect.width, rect.height, checker_pattern, E93_GUI_COLOR_LIGHT,
                         E93_GUI_COLOR_FACE);
    scroll_part(scroll, thumb_end, sizes.length - sizes.arrow - thumb_end, &rect);
    e93_gfx_pattern_rect(rect.x, rect.y, rect.width, rect.height, checker_pattern, E93_GUI_COLOR_LIGHT,
                         E93_GUI_COLOR_FACE);

    if (sizes.thumb > 0)
    {
        scroll_part(scroll, sizes.thumb_start, sizes.thumb, &rect);
        gui_fill(&rect, E93_GUI_COLOR_FACE);
        e93_gui_draw_edge(rect.x, rect.y, rect.width, rect.height, E93_GUI_EDGE_RAISED);
    }
}

// The position of a scroll bar whose thumb starts at a place along it
static int scroll_position_at(const struct scroll * scroll, int thumb_start)
{
    struct scroll_sizes sizes;

    scroll_measure(scroll, &sizes);

    int room = sizes.track - sizes.thumb;

    if (sizes.thumb == 0 || room <= 0)
    {
        return scroll->position;
    }

    return limit(((thumb_start - sizes.arrow) * scroll->maximum + room / 2) / room, 0, scroll->maximum);
}

// The list boxes

// The rows of a list box that show whole
static int list_rows(const struct e93_gui_control * control)
{
    return maximum((control->height - 4) / gui.char_height, 1);
}

static int list_scrolls(const struct e93_gui_control * control)
{
    return control->count > list_rows(control);
}

// The scroll bar of a control: the control itself, or the one at the
// right of a list box
static void control_scroll(const struct e93_gui_control * control, struct scroll * scroll)
{
    gui_control_rect(control, &scroll->rect);
    scroll->pressed = control->pressed;
    scroll->disabled = disabled(control);

    if (control->kind == E93_GUI_SCROLLBAR)
    {
        scroll->vertical = !(control->flags & E93_GUI_HORIZONTAL);
        scroll->position = control->value;
        scroll->maximum = control->maximum;
        scroll->page = control->page;
        return;
    }

    inset(&scroll->rect, 2);
    scroll->rect.x += scroll->rect.width - gui.scroll_size;
    scroll->rect.width = gui.scroll_size;
    scroll->vertical = 1;
    scroll->position = control->top;
    scroll->maximum = control->count - list_rows(control);
    scroll->page = list_rows(control);
}

// Moves the scroll bar of a control, and tells the application if it is
// a control of its own
static void scroll_to(struct e93_gui_control * control, int position)
{
    struct scroll scroll;

    control_scroll(control, &scroll);
    position = limit(position, 0, maximum(scroll.maximum, 0));

    if (position == scroll.position)
    {
        return;
    }

    if (control->kind == E93_GUI_SCROLLBAR)
    {
        control->value = position;
        post(control, E93_GUI_EVENT_CHANGE, position);
    }
    else
    {
        control->top = position;
    }

    e93_gui_redraw(control);
}

static void scroll_mouse_down(struct e93_gui_control * control, int x, int y)
{
    struct scroll scroll;
    struct scroll_sizes sizes;

    control_scroll(control, &scroll);
    scroll_measure(&scroll, &sizes);
    control->pressed = scroll_hit(&scroll, x, y);

    switch (control->pressed)
    {
        case PART_BACK:
            scroll_to(control, scroll.position - 1);
            break;

        case PART_FORWARD:
            scroll_to(control, scroll.position + 1);
            break;

        case PART_PAGE_BACK:
            scroll_to(control, scroll.position - maximum(scroll.page, 1));
            break;

        case PART_PAGE_FORWARD:
            scroll_to(control, scroll.position + maximum(scroll.page, 1));
            break;

        case PART_THUMB:
            control->grab = scroll_along(&scroll, x, y) - sizes.thumb_start;
            break;

        default:
            break;
    }

    e93_gui_redraw(control);
}

static void scroll_mouse_move(struct e93_gui_control * control, int x, int y)
{
    struct scroll scroll;

    if (control->pressed == PART_THUMB)
    {
        control_scroll(control, &scroll);
        scroll_to(control, scroll_position_at(&scroll, scroll_along(&scroll, x, y) - control->grab));
    }
}

// Scrolls a list box so that its chosen item shows
static void list_show_value(struct e93_gui_control * control)
{
    int rows = list_rows(control);

    if (control->value >= 0 && control->value < control->top)
    {
        control->top = control->value;
    }

    if (control->value >= control->top + rows)
    {
        control->top = control->value - rows + 1;
    }

    control->top = limit(control->top, 0, maximum(control->count - rows, 0));
}

static void list_choose(struct e93_gui_control * control, int index)
{
    if (control->count == 0)
    {
        return;
    }

    index = limit(index, 0, control->count - 1);

    if (index != control->value)
    {
        control->value = index;
        list_show_value(control);
        post(control, E93_GUI_EVENT_CHANGE, index);
        e93_gui_redraw(control);
    }
}

// The item of a list box at a point
static int list_item_at(const struct e93_gui_control * control, int y)
{
    struct e93_rect rect;

    gui_control_rect(control, &rect);

    int row = y - (rect.y + 2);

    return control->top + ((row >= 0) ? row / gui.char_height : -1);
}

// The text boxes

static int buffer_length(const struct e93_gui_control * control)
{
    int length = 0;

    while (control->buffer != NULL && length < control->capacity - 1 && control->buffer[length] != '\0')
    {
        length++;
    }

    return length;
}

// The characters of a text box that show
static int text_cells(const struct e93_gui_control * control)
{
    return maximum((control->width - 8) / gui.char_width, 1);
}

// Keeps the cursor in the text, and scrolls the text so that it shows
static void text_show_cursor(struct e93_gui_control * control)
{
    int cells = text_cells(control);

    control->cursor = limit(control->cursor, 0, buffer_length(control));

    if (control->cursor < control->top)
    {
        control->top = control->cursor;
    }

    if (control->cursor >= control->top + cells)
    {
        control->top = control->cursor - cells + 1;
    }

    control->top = maximum(control->top, 0);
}

static void text_changed(struct e93_gui_control * control)
{
    text_show_cursor(control);
    post(control, E93_GUI_EVENT_CHANGE, buffer_length(control));
    e93_gui_redraw(control);
}

static int text_key(struct e93_gui_control * control, int key)
{
    int length = buffer_length(control);
    char * text = control->buffer;

    if (text == NULL || control->capacity < 2)
    {
        return 0;
    }

    control->cursor = limit(control->cursor, 0, length);

    switch (key)
    {
        case E93_KEY_LEFT:
            control->cursor = maximum(control->cursor - 1, 0);
            break;

        case E93_KEY_RIGHT:
            control->cursor = minimum(control->cursor + 1, length);
            break;

        case E93_KEY_HOME:
            control->cursor = 0;
            break;

        case E93_KEY_END:
            control->cursor = length;
            break;

        case E93_KEY_BACKSPACE:
        case E93_KEY_DELETE:
            if (key == E93_KEY_BACKSPACE)
            {
                if (control->cursor == 0)
                {
                    return 1;
                }

                control->cursor--;
            }

            if (control->cursor < length)
            {
                // The rest of the text, with its NUL, moves back
                for (int i = control->cursor; i < length; i++)
                {
                    text[i] = text[i + 1];
                }

                text_changed(control);
            }

            break;

        case E93_KEY_ENTER:
            post(control, E93_GUI_EVENT_COMMAND, length);
            return 1;

        default:
            // The characters of Latin-1 that are drawn
            if (key < 0x20 || key == 0x7F || (key >= 0x80 && key < 0xA0))
            {
                return 0;
            }

            if (length < control->capacity - 1)
            {
                for (int i = length + 1; i > control->cursor; i--)
                {
                    text[i] = text[i - 1];
                }

                text[control->cursor++] = (char) key;
                text_changed(control);
            }

            return 1;
    }

    text_show_cursor(control);
    e93_gui_redraw(control);
    return 1;
}

// Drawing

static void paint_label(struct e93_gui_control * control, struct e93_rect * rect)
{
    gui_fill(rect, E93_GUI_COLOR_FACE);

    if (control->flags & E93_GUI_SUNKEN)
    {
        e93_gui_draw_edge(rect->x, rect->y, rect->width, rect->height, E93_GUI_EDGE_THIN_SUNKEN);
        rect->x += 3;
        rect->width -= 6;
    }

    gui_draw_text(rect, control->text, E93_GUI_COLOR_TEXT,
                  control->flags & (E93_GUI_CENTER | E93_GUI_RIGHT | E93_GUI_DISABLED));
}

static void paint_button(struct e93_gui_control * control, struct e93_rect * rect)
{
    const struct e93_gui_control * focus = control->window->focus;
    int held = control->pressed;

    // The frame of the button that Enter presses: the one with the
    // keys, or else the default button
    int framed = has_keys(control) ||
                 ((control->flags & E93_GUI_DEFAULT) && !(focus != NULL && focus->kind == E93_GUI_BUTTON));

    gui_fill(rect, E93_GUI_COLOR_FACE);

    if (framed)
    {
        e93_gfx_rect(rect->x, rect->y, rect->width, rect->height, E93_GUI_COLOR_DARK);
        inset(rect, 1);
    }

    e93_gui_draw_edge(rect->x, rect->y, rect->width, rect->height,
                      held ? E93_GUI_EDGE_PRESSED : E93_GUI_EDGE_RAISED);
    inset(rect, 2);

    struct e93_rect text = {rect->x + held, rect->y + held, rect->width, rect->height};

    gui_draw_text(&text, control->text, E93_GUI_COLOR_TEXT, E93_GUI_CENTER | (control->flags & E93_GUI_DISABLED));

    if (has_keys(control))
    {
        e93_gfx_dotted_rect(rect->x + 1, rect->y + 1, rect->width - 2, rect->height - 2, E93_GUI_COLOR_DARK);
    }
}

// The size of the box of a check box and of the circle of a radio button
static int mark_size(void)
{
    return (gui.char_height >= 14) ? 13 : 9;
}

static void paint_check(struct e93_gui_control * control, struct e93_rect * rect)
{
    int size = mark_size();
    int field = (control->pressed || disabled(control)) ? E93_GUI_COLOR_FACE : E93_GUI_COLOR_FIELD;
    int checked = (control->flags & E93_GUI_CHECKED) != 0;
    int x = rect->x;
    int y = rect->y + (rect->height - size) / 2;

    gui_fill(rect, E93_GUI_COLOR_FACE);

    if (control->kind == E93_GUI_CHECKBOX)
    {
        e93_gui_draw_edge(x, y, size, size, E93_GUI_EDGE_SUNKEN);
        e93_gfx_fill_rect(x + 2, y + 2, size - 4, size - 4, field);

        if (checked && size >= 13)
        {
            gui_draw_check(x + 3, y + 3, text_color(control));
        }
        else if (checked)
        {
            e93_gfx_fill_rect(x + 3, y + 3, size - 6, size - 6, text_color(control));
        }
    }
    else
    {
        // A circle with the sunken edge: the dark half is at the top left
        int radius = size / 2;
        int cx = x + radius;
        int cy = y + radius;

        e93_gfx_fill_circle(cx, cy, radius - 1, field);
        e93_gfx_arc(cx, cy, radius, 45, 225, E93_GUI_COLOR_SHADOW);
        e93_gfx_arc(cx, cy, radius, 225, 405, E93_GUI_COLOR_LIGHT);
        e93_gfx_arc(cx, cy, radius - 1, 45, 225, E93_GUI_COLOR_DARK);
        e93_gfx_arc(cx, cy, radius - 1, 225, 405, E93_GUI_COLOR_FACE);

        if (checked)
        {
            e93_gfx_fill_circle(cx, cy, radius / 3, text_color(control));
        }
    }

    struct e93_rect text = {x + size + 5, rect->y, rect->width - size - 5, rect->height};

    gui_draw_text(&text, control->text, E93_GUI_COLOR_TEXT, control->flags & E93_GUI_DISABLED);

    if (has_keys(control) && control->text != NULL)
    {
        int width = minimum(e93_gfx_text_length(control->text) * gui.char_width + 4, text.width + 2);

        e93_gfx_dotted_rect(text.x - 2, rect->y + (rect->height - gui.char_height) / 2 - 1, width,
                            gui.char_height + 2, E93_GUI_COLOR_DARK);
    }
}

static void paint_textbox(struct e93_gui_control * control, struct e93_rect * rect)
{
    char line[GUI_TEXT_SIZE];
    int length = buffer_length(control);
    int cells = minimum(text_cells(control), (GUI_TEXT_SIZE - 1) / 2);
    int used = 0;

    e93_gui_draw_edge(rect->x, rect->y, rect->width, rect->height, E93_GUI_EDGE_SUNKEN);
    inset(rect, 2);
    gui_fill(rect, disabled(control) ? E93_GUI_COLOR_FACE : E93_GUI_COLOR_FIELD);

    // The bytes are characters of Latin-1, which take two bytes of UTF-8
    // from 80h on
    for (int i = control->top; i < length && i < control->top + cells; i++)
    {
        uint8_t byte = (uint8_t) control->buffer[i];

        if (byte < 0x80)
        {
            line[used++] = (char) byte;
        }
        else
        {
            line[used++] = (char) (0xC0 | (byte >> 6));
            line[used++] = (char) (0x80 | (byte & 0x3F));
        }
    }

    line[used] = '\0';

    struct e93_rect text = {rect->x + 2, rect->y, rect->width - 4, rect->height};

    gui_draw_text(&text, line, text_color(control), 0);

    if (has_keys(control))
    {
        // The cursor: a line before the character that is typed next
        int column = limit(control->cursor - control->top, 0, cells);

        e93_gfx_vline(text.x + column * gui.char_width, rect->y + (rect->height - gui.char_height) / 2,
                      gui.char_height, E93_GUI_COLOR_TEXT);
    }
}

static void paint_listbox(struct e93_gui_control * control, struct e93_rect * rect)
{
    struct e93_rect clip;
    int rows = list_rows(control);
    int scrolls = list_scrolls(control);

    e93_gfx_get_clip(&clip);
    e93_gui_draw_edge(rect->x, rect->y, rect->width, rect->height, E93_GUI_EDGE_SUNKEN);
    inset(rect, 2);

    int width = rect->width - (scrolls ? gui.scroll_size : 0);

    for (int row = 0; row < rows; row++)
    {
        struct e93_rect line = {rect->x, rect->y + row * gui.char_height, width, gui.char_height};
        int index = control->top + row;
        int chosen = (index == control->value);

        // Only the rows that are drawn again
        if (!gui_intersect(&line, &clip, NULL))
        {
            continue;
        }

        gui_fill(&line, (chosen && index < control->count) ? E93_GUI_COLOR_SELECTED : E93_GUI_COLOR_FIELD);

        if (index < control->count)
        {
            struct e93_rect text = {line.x + 2, line.y, line.width - 2, line.height};

            gui_draw_text(&text, control->items[index], chosen ? E93_GUI_COLOR_SELECTED_TEXT : text_color(control),
                          0);
        }

        // The row that the keys are at: the chosen one, or else the first
        if (has_keys(control) && (chosen || (control->value < 0 && row == 0)))
        {
            e93_gfx_dotted_rect(line.x, line.y, line.width, line.height,
                                chosen ? E93_GUI_COLOR_LIGHT : E93_GUI_COLOR_DARK);
        }
    }

    // What is left below the last whole row
    e93_gfx_fill_rect(rect->x, rect->y + rows * gui.char_height, width, rect->height - rows * gui.char_height,
                      E93_GUI_COLOR_FIELD);

    if (scrolls)
    {
        struct scroll scroll;

        control_scroll(control, &scroll);
        scroll_paint(&scroll);
    }
}

static void paint_progress(struct e93_gui_control * control, struct e93_rect * rect)
{
    e93_gui_draw_edge(rect->x, rect->y, rect->width, rect->height, E93_GUI_EDGE_THIN_SUNKEN);
    e93_gfx_rect(rect->x + 1, rect->y + 1, rect->width - 2, rect->height - 2, E93_GUI_COLOR_FACE);
    inset(rect, 2);

    // Blocks with a gap of two pixels after each: as many of them are
    // filled as the value is of the maximum
    int block = maximum(rect->height * 2 / 3, 2);
    int blocks = maximum((rect->width + 2) / (block + 2), 1);
    int value = limit(control->value, 0, maximum(control->maximum, 0));
    int filled = (control->maximum > 0) ? (blocks * value + control->maximum - 1) / control->maximum : 0;
    int x = rect->x;
    int right = rect->x + rect->width;

    for (int i = 0; i < blocks && x < right; i++)
    {
        int width = minimum(block, right - x);

        e93_gfx_fill_rect(x, rect->y, width, rect->height, (i < filled) ? E93_GUI_COLOR_SELECTED : E93_GUI_COLOR_FACE);
        x += width;
        width = minimum(2, right - x);
        e93_gfx_fill_rect(x, rect->y, width, rect->height, E93_GUI_COLOR_FACE);
        x += width;
    }

    e93_gfx_fill_rect(x, rect->y, right - x, rect->height, E93_GUI_COLOR_FACE);
}

static void paint_groupbox(struct e93_gui_control * control, struct e93_rect * rect)
{
    int half = gui.char_height / 2;

    e93_gui_draw_edge(rect->x, rect->y + half, rect->width, rect->height - half, E93_GUI_EDGE_ETCHED);

    if (control->text != NULL)
    {
        // The text is in a gap of the line
        struct e93_rect text = {rect->x + 6, rect->y, e93_gfx_text_length(control->text) * gui.char_width + 4,
                                gui.char_height};

        text.width = minimum(text.width, rect->width - 12);
        gui_fill(&text, E93_GUI_COLOR_FACE);
        text.x += 2;
        gui_draw_text(&text, control->text, E93_GUI_COLOR_TEXT, control->flags & E93_GUI_DISABLED);
    }
}

void e93_gui_get_canvas(const struct e93_gui_control * control, struct e93_rect * area)
{
    gui_control_rect(control, area);

    if (control->flags & E93_GUI_SUNKEN)
    {
        inset(area, 2);
    }
}

static void paint_canvas(struct e93_gui_control * control, struct e93_rect * rect)
{
    struct e93_rect area;
    struct e93_rect saved;

    if (control->flags & E93_GUI_SUNKEN)
    {
        e93_gui_draw_edge(rect->x, rect->y, rect->width, rect->height, E93_GUI_EDGE_SUNKEN);
    }

    e93_gui_get_canvas(control, &area);

    if (control->paint == NULL)
    {
        gui_fill(&area, E93_GUI_COLOR_FIELD);
    }
    else if (gui_clip(&area, &saved))
    {
        control->paint(control, &area);
        gui_unclip(&saved);
    }
}

void gui_control_paint(struct e93_gui_control * control)
{
    struct e93_rect rect;
    struct scroll scroll;

    gui_control_rect(control, &rect);

    switch (control->kind)
    {
        case E93_GUI_LABEL:
            paint_label(control, &rect);
            break;

        case E93_GUI_BUTTON:
            paint_button(control, &rect);
            break;

        case E93_GUI_CHECKBOX:
        case E93_GUI_RADIO:
            paint_check(control, &rect);
            break;

        case E93_GUI_TEXTBOX:
            paint_textbox(control, &rect);
            break;

        case E93_GUI_LISTBOX:
            paint_listbox(control, &rect);
            break;

        case E93_GUI_SCROLLBAR:
            control_scroll(control, &scroll);
            scroll_paint(&scroll);

            if (has_keys(control))
            {
                e93_gfx_dotted_rect(rect.x, rect.y, rect.width, rect.height, E93_GUI_COLOR_DARK);
            }

            break;

        case E93_GUI_PROGRESS:
            paint_progress(control, &rect);
            break;

        case E93_GUI_GROUPBOX:
            paint_groupbox(control, &rect);
            break;

        case E93_GUI_CANVAS:
            paint_canvas(control, &rect);
            break;

        default:
            break;
    }
}

// The mouse and the keys

// Checks a radio button, and clears the others of its group
static void check_radio(struct e93_gui_control * control)
{
    for (struct e93_gui_control * other = control->window->controls; other != NULL; other = other->next)
    {
        if (other->kind == E93_GUI_RADIO && other->group == control->group && other != control &&
            (other->flags & E93_GUI_CHECKED))
        {
            other->flags &= ~(uint32_t) E93_GUI_CHECKED;
            e93_gui_redraw(other);
        }
    }

    control->flags |= E93_GUI_CHECKED;
    e93_gui_redraw(control);
}

// What a button, a check box or a radio button does when it is pressed
static void press(struct e93_gui_control * control)
{
    switch (control->kind)
    {
        case E93_GUI_BUTTON:
            post(control, E93_GUI_EVENT_COMMAND, 0);
            break;

        case E93_GUI_CHECKBOX:
            control->flags ^= E93_GUI_CHECKED;
            post(control, E93_GUI_EVENT_CHANGE, (control->flags & E93_GUI_CHECKED) != 0);
            break;

        default:
            if (!(control->flags & E93_GUI_CHECKED))
            {
                check_radio(control);
                post(control, E93_GUI_EVENT_CHANGE, 1);
            }

            break;
    }

    e93_gui_redraw(control);
}

// An event of the mouse on a canvas, with the point in its area
static void post_canvas(struct e93_gui_control * control, int type, int x, int y)
{
    struct e93_rect area;
    struct e93_gui_event * event = post(control, type, gui.buttons);

    e93_gui_get_canvas(control, &area);
    event->x = x - area.x;
    event->y = y - area.y;
}

void gui_control_mouse_down(struct e93_gui_control * control, int x, int y)
{
    struct e93_rect rect;
    struct scroll scroll;

    gui_control_rect(control, &rect);

    switch (control->kind)
    {
        case E93_GUI_BUTTON:
        case E93_GUI_CHECKBOX:
        case E93_GUI_RADIO:
            control->pressed = 1;
            e93_gui_redraw(control);
            break;

        case E93_GUI_TEXTBOX:
            control->cursor = control->top + (x - (rect.x + 4) + gui.char_width / 2) / gui.char_width;
            text_show_cursor(control);
            e93_gui_redraw(control);
            break;

        case E93_GUI_LISTBOX:
            control_scroll(control, &scroll);

            if (list_scrolls(control) && gui_inside(&scroll.rect, x, y))
            {
                scroll_mouse_down(control, x, y);
            }
            else
            {
                control->pressed = PART_ITEMS;
                list_choose(control, list_item_at(control, y));
            }

            break;

        case E93_GUI_SCROLLBAR:
            scroll_mouse_down(control, x, y);
            break;

        case E93_GUI_CANVAS:
            post_canvas(control, E93_GUI_EVENT_MOUSE_DOWN, x, y);
            break;

        default:
            break;
    }
}

void gui_control_mouse_move(struct e93_gui_control * control, int x, int y)
{
    struct e93_rect rect;

    gui_control_rect(control, &rect);

    switch (control->kind)
    {
        case E93_GUI_BUTTON:
        case E93_GUI_CHECKBOX:
        case E93_GUI_RADIO:
            // Held only while the mouse is on it
            if (control->pressed != gui_inside(&rect, x, y))
            {
                control->pressed = !control->pressed;
                e93_gui_redraw(control);
            }

            break;

        case E93_GUI_LISTBOX:
            if (control->pressed == PART_ITEMS)
            {
                list_choose(control, list_item_at(control, y));
                break;
            }

            scroll_mouse_move(control, x, y);
            break;

        case E93_GUI_SCROLLBAR:
            scroll_mouse_move(control, x, y);
            break;

        case E93_GUI_CANVAS:
            post_canvas(control, E93_GUI_EVENT_MOUSE_MOVE, x, y);
            break;

        default:
            break;
    }
}

void gui_control_mouse_up(struct e93_gui_control * control, int x, int y)
{
    int was_pressed = control->pressed;

    control->pressed = PART_NONE;

    switch (control->kind)
    {
        case E93_GUI_BUTTON:
        case E93_GUI_CHECKBOX:
        case E93_GUI_RADIO:
            if (was_pressed)
            {
                press(control);
            }

            break;

        case E93_GUI_LISTBOX:
        case E93_GUI_SCROLLBAR:
            if (was_pressed)
            {
                e93_gui_redraw(control);
            }

            break;

        case E93_GUI_CANVAS:
            post_canvas(control, E93_GUI_EVENT_MOUSE_UP, x, y);
            break;

        default:
            break;
    }
}

int gui_control_key(struct e93_gui_control * control, int key)
{
    struct scroll scroll;

    switch (control->kind)
    {
        case E93_GUI_BUTTON:
        case E93_GUI_CHECKBOX:
        case E93_GUI_RADIO:
            if (key == ' ' || (key == E93_KEY_ENTER && control->kind == E93_GUI_BUTTON))
            {
                press(control);
                return 1;
            }

            return 0;

        case E93_GUI_TEXTBOX:
            return text_key(control, key);

        case E93_GUI_LISTBOX:
        {
            int rows = list_rows(control);

            switch (key)
            {
                case E93_KEY_UP:
                    list_choose(control, control->value - 1);
                    return 1;

                case E93_KEY_DOWN:
                    list_choose(control, control->value + 1);
                    return 1;

                case E93_KEY_PAGE_UP:
                    list_choose(control, control->value - rows);
                    return 1;

                case E93_KEY_PAGE_DOWN:
                    list_choose(control, control->value + rows);
                    return 1;

                case E93_KEY_HOME:
                    list_choose(control, 0);
                    return 1;

                case E93_KEY_END:
                    list_choose(control, control->count - 1);
                    return 1;

                case E93_KEY_ENTER:
                    if (control->value >= 0)
                    {
                        post(control, E93_GUI_EVENT_COMMAND, control->value);
                        return 1;
                    }

                    return 0;

                default:
                    return 0;
            }
        }

        case E93_GUI_SCROLLBAR:
            control_scroll(control, &scroll);

            switch (key)
            {
                case E93_KEY_UP:
                case E93_KEY_LEFT:
                    scroll_to(control, scroll.position - 1);
                    return 1;

                case E93_KEY_DOWN:
                case E93_KEY_RIGHT:
                    scroll_to(control, scroll.position + 1);
                    return 1;

                case E93_KEY_PAGE_UP:
                    scroll_to(control, scroll.position - maximum(scroll.page, 1));
                    return 1;

                case E93_KEY_PAGE_DOWN:
                    scroll_to(control, scroll.position + maximum(scroll.page, 1));
                    return 1;

                case E93_KEY_HOME:
                    scroll_to(control, 0);
                    return 1;

                case E93_KEY_END:
                    scroll_to(control, scroll.maximum);
                    return 1;

                default:
                    return 0;
            }

        default:
            return 0;
    }
}

// Setting the controls up and changing them

static void add_control(struct e93_gui_window * window, struct e93_gui_control * control, int kind, int id, int x,
                        int y, int width, int height, const char * text)
{
    gui_clear(control, sizeof(*control));
    control->kind = kind;
    control->id = id;
    control->x = x;
    control->y = y;
    control->width = width;
    control->height = height;
    control->text = text;
    control->value = (kind == E93_GUI_LISTBOX) ? -1 : 0;
    control->window = window;

    // At the end of the window's controls: drawn over the earlier ones
    struct e93_gui_control ** link = &window->controls;

    while (*link != NULL)
    {
        link = &(*link)->next;
    }

    *link = control;
    e93_gui_redraw(control);
}

void e93_gui_label(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                   int width, int height, const char * text)
{
    add_control(window, control, E93_GUI_LABEL, id, x, y, width, height, text);
}

void e93_gui_button(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                    int width, int height, const char * text)
{
    add_control(window, control, E93_GUI_BUTTON, id, x, y, width, height, text);
}

void e93_gui_checkbox(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                      int width, int height, const char * text)
{
    add_control(window, control, E93_GUI_CHECKBOX, id, x, y, width, height, text);
}

void e93_gui_radio(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                   int width, int height, const char * text, int group)
{
    add_control(window, control, E93_GUI_RADIO, id, x, y, width, height, text);
    control->group = group;
}

void e93_gui_textbox(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                     int width, int height, char * buffer, int capacity)
{
    add_control(window, control, E93_GUI_TEXTBOX, id, x, y, width, height, NULL);
    control->buffer = buffer;
    control->capacity = capacity;
    control->cursor = buffer_length(control);
    text_show_cursor(control);
}

void e93_gui_listbox(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                     int width, int height, const char * const * items, int count)
{
    add_control(window, control, E93_GUI_LISTBOX, id, x, y, width, height, NULL);
    control->items = items;
    control->count = (items != NULL) ? count : 0;
}

void e93_gui_scrollbar(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                       int width, int height, int maximum, int page)
{
    add_control(window, control, E93_GUI_SCROLLBAR, id, x, y, width, height, NULL);
    control->maximum = maximum;
    control->page = page;

    if (width > height)
    {
        control->flags |= E93_GUI_HORIZONTAL;
    }
}

void e93_gui_progress(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                      int width, int height, int maximum)
{
    add_control(window, control, E93_GUI_PROGRESS, id, x, y, width, height, NULL);
    control->maximum = maximum;
}

void e93_gui_groupbox(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                      int width, int height, const char * text)
{
    add_control(window, control, E93_GUI_GROUPBOX, id, x, y, width, height, text);
}

void e93_gui_canvas(struct e93_gui_window * window, struct e93_gui_control * control, int id, int x, int y,
                    int width, int height,
                    void (* paint)(struct e93_gui_control * control, const struct e93_rect * area))
{
    add_control(window, control, E93_GUI_CANVAS, id, x, y, width, height, NULL);
    control->paint = paint;
}

void e93_gui_set_text(struct e93_gui_control * control, const char * text)
{
    control->text = text;
    e93_gui_redraw(control);
}

void e93_gui_set_value(struct e93_gui_control * control, int value)
{
    switch (control->kind)
    {
        case E93_GUI_LISTBOX:
            control->value = limit(value, -1, control->count - 1);
            list_show_value(control);
            break;

        case E93_GUI_TEXTBOX:
            // The place of the cursor
            control->cursor = value;
            text_show_cursor(control);
            break;

        default:
            control->value = limit(value, 0, maximum(control->maximum, 0));
            break;
    }

    e93_gui_redraw(control);
}

void e93_gui_set_range(struct e93_gui_control * control, int maximum_value, int page)
{
    control->maximum = maximum_value;
    control->page = page;
    control->value = limit(control->value, 0, maximum(maximum_value, 0));
    e93_gui_redraw(control);
}

void e93_gui_set_flag(struct e93_gui_control * control, uint32_t flag, int on)
{
    if (on && (flag & E93_GUI_CHECKED) && control->kind == E93_GUI_RADIO)
    {
        check_radio(control);
    }

    control->flags = on ? (control->flags | flag) : (control->flags & ~flag);
    e93_gui_redraw(control);
}

void e93_gui_set_items(struct e93_gui_control * control, const char * const * items, int count)
{
    control->items = items;
    control->count = (items != NULL) ? count : 0;
    control->value = -1;
    control->top = 0;
    e93_gui_redraw(control);
}
