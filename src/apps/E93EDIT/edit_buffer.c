/* DESCRIPTION: E93 Text Editor Buffer Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "edit_buffer.h"

#define CR '\r'
#define LF '\n'
#define TAB '\t'

void edit_buffer_init(struct edit_buffer * buffer, uint8_t * data, uint32_t capacity)
{
    buffer->data = data;
    buffer->capacity = capacity;
    buffer->gap_start = 0;
    buffer->gap_end = capacity;
    buffer->lines = 1;
}

uint8_t edit_buffer_load_raw(struct edit_buffer * buffer, uint32_t size)
{
    uint8_t * data = buffer->data;
    uint32_t crlf_count = 0;
    uint32_t lf_count = 0;

    for (uint32_t i = 0; i < size; i++)
    {
        if (data[i] == LF)
        {
            if (i > 0 && data[i - 1] == CR)
            {
                crlf_count++;
            }
            else
            {
                lf_count++;
            }
        }
    }

    // A new file or one line without an ending gets the ending of DOS
    uint8_t ending = (crlf_count > lf_count || crlf_count + lf_count == 0) ? EDIT_ENDING_CRLF : EDIT_ENDING_LF;
    uint32_t length = size;

    if (ending == EDIT_ENDING_CRLF)
    {
        // Take the CR of each CRLF off, from the front, so that each byte
        // is read before it is written
        length = 0;

        for (uint32_t i = 0; i < size; i++)
        {
            if (data[i] != CR || i + 1 >= size || data[i + 1] != LF)
            {
                data[length++] = data[i];
            }
        }
    }

    buffer->gap_start = length;
    buffer->gap_end = buffer->capacity;
    buffer->lines = crlf_count + lf_count + 1;
    return ending;
}

uint32_t edit_buffer_length(const struct edit_buffer * buffer)
{
    return buffer->capacity - (buffer->gap_end - buffer->gap_start);
}

uint8_t edit_buffer_char_at(const struct edit_buffer * buffer, uint32_t offset)
{
    return (offset < buffer->gap_start) ? buffer->data[offset]
                                        : buffer->data[offset + (buffer->gap_end - buffer->gap_start)];
}

void edit_buffer_move_gap(struct edit_buffer * buffer, uint32_t offset)
{
    uint8_t * data = buffer->data;

    // The bytes between the offset and the gap go to the other side of it
    while (buffer->gap_start > offset)
    {
        data[--buffer->gap_end] = data[--buffer->gap_start];
    }

    while (buffer->gap_start < offset)
    {
        data[buffer->gap_start++] = data[buffer->gap_end++];
    }
}

int edit_buffer_insert(struct edit_buffer * buffer, uint32_t offset, uint8_t character)
{
    if (buffer->gap_start == buffer->gap_end || offset > edit_buffer_length(buffer))
    {
        return 0;
    }

    edit_buffer_move_gap(buffer, offset);
    buffer->data[buffer->gap_start++] = character;

    if (character == LF)
    {
        buffer->lines++;
    }

    return 1;
}

int edit_buffer_delete(struct edit_buffer * buffer, uint32_t offset)
{
    if (offset >= edit_buffer_length(buffer))
    {
        return 0;
    }

    edit_buffer_move_gap(buffer, offset);

    if (buffer->data[buffer->gap_end] == LF)
    {
        buffer->lines--;
    }

    buffer->gap_end++;
    return 1;
}

int edit_buffer_backspace(struct edit_buffer * buffer, uint32_t offset)
{
    return (offset == 0) ? 0 : edit_buffer_delete(buffer, offset - 1);
}

void edit_buffer_delete_range(struct edit_buffer * buffer, uint32_t offset, uint32_t count)
{
    while (count > 0 && edit_buffer_delete(buffer, offset))
    {
        count--;
    }
}

uint32_t edit_buffer_line_start(const struct edit_buffer * buffer, uint32_t offset)
{
    while (offset > 0 && edit_buffer_char_at(buffer, offset - 1) != LF)
    {
        offset--;
    }

    return offset;
}

uint32_t edit_buffer_line_end(const struct edit_buffer * buffer, uint32_t offset)
{
    uint32_t length = edit_buffer_length(buffer);

    while (offset < length && edit_buffer_char_at(buffer, offset) != LF)
    {
        offset++;
    }

    return offset;
}

uint32_t edit_buffer_next_line(const struct edit_buffer * buffer, uint32_t offset)
{
    uint32_t end = edit_buffer_line_end(buffer, offset);

    return (end < edit_buffer_length(buffer)) ? end + 1 : EDIT_NO_LINE;
}

uint32_t edit_buffer_previous_line(const struct edit_buffer * buffer, uint32_t offset)
{
    uint32_t start = edit_buffer_line_start(buffer, offset);

    return (start == 0) ? EDIT_NO_LINE : edit_buffer_line_start(buffer, start - 1);
}

// The column after a byte that starts at column
static uint32_t column_after(uint8_t character, uint32_t column)
{
    return (character == TAB) ? (column / EDIT_TAB_WIDTH + 1) * EDIT_TAB_WIDTH : column + 1;
}

uint32_t edit_buffer_column_of(const struct edit_buffer * buffer, uint32_t line_start, uint32_t offset)
{
    uint32_t column = 0;

    for (uint32_t i = line_start; i < offset; i++)
    {
        column = column_after(edit_buffer_char_at(buffer, i), column);
    }

    return column;
}

uint32_t edit_buffer_offset_at_column(const struct edit_buffer * buffer, uint32_t line_start, uint32_t column)
{
    uint32_t end = edit_buffer_line_end(buffer, line_start);
    uint32_t offset = line_start;
    uint32_t current = 0;

    while (offset < end)
    {
        uint32_t next = column_after(edit_buffer_char_at(buffer, offset), current);

        if (next > column)
        {
            break;
        }

        current = next;
        offset++;
    }

    return offset;
}

void edit_save_start(struct edit_save * save)
{
    save->offset = 0;
    save->lf_pending = 0;
}

uint32_t edit_buffer_save_chunk(const struct edit_buffer * buffer, struct edit_save * save, uint8_t * out,
                                uint32_t size, uint8_t ending)
{
    uint32_t length = edit_buffer_length(buffer);
    uint32_t used = 0;

    while (used < size)
    {
        if (save->lf_pending)
        {
            out[used++] = LF;
            save->lf_pending = 0;
            continue;
        }

        if (save->offset >= length)
        {
            break;
        }

        uint8_t character = edit_buffer_char_at(buffer, save->offset++);

        if (character == LF && ending == EDIT_ENDING_CRLF)
        {
            out[used++] = CR;
            save->lf_pending = 1;
        }
        else
        {
            out[used++] = character;
        }
    }

    return used;
}
