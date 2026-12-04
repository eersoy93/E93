/* DESCRIPTION: E93 Text Editor View Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "edit_view.h"

static uint32_t clamp(uint32_t value, uint32_t low, uint32_t high)
{
    return (value < low) ? low : (value > high) ? high : value;
}

void edit_view_init(struct edit_view * view, struct edit_buffer * buffer, uint32_t rows, uint32_t cols)
{
    view->buffer = buffer;
    view->cursor = 0;
    view->line = 0;
    view->wanted_column = 0;
    view->top = 0;
    view->top_line = 0;
    view->left = 0;
    view->rows = clamp(rows, 1, EDIT_VIEW_ROWS_MAX);
    view->cols = clamp(cols, 1, EDIT_VIEW_COLS_MAX);
    view->overwrite = 0;
}

uint32_t edit_view_column(const struct edit_view * view)
{
    return edit_buffer_column_of(view->buffer, edit_buffer_line_start(view->buffer, view->cursor), view->cursor);
}

// Moves the shown lines and columns so that the cursor is on the screen
static void follow_cursor(struct edit_view * view)
{
    if (view->line < view->top_line || view->top > view->cursor)
    {
        view->top = edit_buffer_line_start(view->buffer, view->cursor);
        view->top_line = view->line;
    }
    else if (view->line >= view->top_line + view->rows)
    {
        // The cursor's line becomes the last one shown
        uint32_t top = edit_buffer_line_start(view->buffer, view->cursor);

        for (uint32_t i = 1; i < view->rows; i++)
        {
            top = edit_buffer_previous_line(view->buffer, top);
        }

        view->top = top;
        view->top_line = view->line - (view->rows - 1);
    }

    uint32_t column = edit_view_column(view);

    if (column < view->left)
    {
        view->left = column;
    }
    else if (column >= view->left + view->cols)
    {
        view->left = column - view->cols + 1;
    }
}

// After a move along the line or a change: Up and Down keep to its column
static void moved_in_line(struct edit_view * view)
{
    view->wanted_column = edit_view_column(view);
    follow_cursor(view);
}

void edit_view_left(struct edit_view * view)
{
    if (view->cursor > 0)
    {
        view->cursor--;

        if (edit_buffer_char_at(view->buffer, view->cursor) == '\n')
        {
            view->line--;
        }
    }

    moved_in_line(view);
}

void edit_view_right(struct edit_view * view)
{
    if (view->cursor < edit_buffer_length(view->buffer))
    {
        if (edit_buffer_char_at(view->buffer, view->cursor) == '\n')
        {
            view->line++;
        }

        view->cursor++;
    }

    moved_in_line(view);
}

// Goes up (count negative) or down by up to count lines, keeping to the
// wanted column; returns the number of lines moved
static uint32_t move_lines(struct edit_view * view, int32_t count)
{
    uint32_t start = edit_buffer_line_start(view->buffer, view->cursor);
    uint32_t moved = 0;

    while (count != 0)
    {
        uint32_t other = (count < 0) ? edit_buffer_previous_line(view->buffer, start)
                                     : edit_buffer_next_line(view->buffer, start);

        if (other == EDIT_NO_LINE)
        {
            break;
        }

        start = other;
        moved++;
        count += (count < 0) ? 1 : -1;
    }

    if (moved > 0)
    {
        view->cursor = edit_buffer_offset_at_column(view->buffer, start, view->wanted_column);
    }

    return moved;
}

void edit_view_up(struct edit_view * view)
{
    view->line -= move_lines(view, -1);
    follow_cursor(view);
}

void edit_view_down(struct edit_view * view)
{
    view->line += move_lines(view, 1);
    follow_cursor(view);
}

void edit_view_home(struct edit_view * view)
{
    view->cursor = edit_buffer_line_start(view->buffer, view->cursor);
    moved_in_line(view);
}

void edit_view_end(struct edit_view * view)
{
    view->cursor = edit_buffer_line_end(view->buffer, view->cursor);
    moved_in_line(view);
}

// Page Up and Page Down move the shown lines and the cursor by a screen
void edit_view_page_up(struct edit_view * view)
{
    for (uint32_t i = 0; i < view->rows && view->top_line > 0; i++)
    {
        view->top = edit_buffer_previous_line(view->buffer, view->top);
        view->top_line--;
    }

    view->line -= move_lines(view, -(int32_t) view->rows);
    follow_cursor(view);
}

void edit_view_page_down(struct edit_view * view)
{
    // The top line goes down no further than where the last line is the
    // last one shown
    uint32_t lines = view->buffer->lines;
    uint32_t last_top = (lines > view->rows) ? lines - view->rows : 0;

    for (uint32_t i = 0; i < view->rows && view->top_line < last_top; i++)
    {
        view->top = edit_buffer_next_line(view->buffer, view->top);
        view->top_line++;
    }

    view->line += move_lines(view, (int32_t) view->rows);
    follow_cursor(view);
}

int edit_view_type(struct edit_view * view, uint8_t character)
{
    struct edit_buffer * buffer = view->buffer;

    if (view->overwrite && view->cursor < edit_buffer_length(buffer) &&
        edit_buffer_char_at(buffer, view->cursor) != '\n')
    {
        edit_buffer_delete(buffer, view->cursor);
    }

    if (!edit_buffer_insert(buffer, view->cursor, character))
    {
        return EDIT_FULL;
    }

    view->cursor++;
    moved_in_line(view);
    return EDIT_DONE;
}

int edit_view_enter(struct edit_view * view)
{
    if (!edit_buffer_insert(view->buffer, view->cursor, '\n'))
    {
        return EDIT_FULL;
    }

    view->cursor++;
    view->line++;
    moved_in_line(view);
    return EDIT_DONE;
}

int edit_view_backspace(struct edit_view * view)
{
    if (view->cursor == 0)
    {
        return EDIT_NONE;
    }

    if (edit_buffer_char_at(view->buffer, view->cursor - 1) == '\n')
    {
        view->line--;
    }

    edit_buffer_backspace(view->buffer, view->cursor);
    view->cursor--;
    moved_in_line(view);
    return EDIT_DONE;
}

int edit_view_delete(struct edit_view * view)
{
    if (!edit_buffer_delete(view->buffer, view->cursor))
    {
        return EDIT_NONE;
    }

    moved_in_line(view);
    return EDIT_DONE;
}

int edit_view_delete_line(struct edit_view * view)
{
    struct edit_buffer * buffer = view->buffer;
    uint32_t start = edit_buffer_line_start(buffer, view->cursor);
    uint32_t next = edit_buffer_next_line(buffer, view->cursor);
    uint32_t end = (next == EDIT_NO_LINE) ? edit_buffer_line_end(buffer, view->cursor) : next;

    if (end == start)
    {
        return EDIT_NONE;
    }

    edit_buffer_delete_range(buffer, start, end - start);
    view->cursor = start;
    moved_in_line(view);
    return EDIT_DONE;
}
