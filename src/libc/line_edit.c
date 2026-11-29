/* DESCRIPTION: E93 C Library Line Editing Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "line_edit.h"

void line_edit_set(struct line_edit * line, const char * text)
{
    uint16_t length = 0;

    while (text[length] != '\0' && length < INPUT_BUFFER_SIZE - 1)
    {
        line->text[length] = text[length];
        length++;
    }

    line->text[length] = '\0';
    line->length = length;
    line->cursor = length;
}

uint8_t line_edit_insert(struct line_edit * line, char character)
{
    if (line->length >= INPUT_BUFFER_SIZE - 1)
    {
        return 0;
    }

    // The rest of the line, with its NUL, moves one place on
    for (uint16_t i = (uint16_t) (line->length + 1); i > line->cursor; i--)
    {
        line->text[i] = line->text[i - 1];
    }

    line->text[line->cursor++] = character;
    line->length++;

    return 1;
}

uint8_t line_edit_backspace(struct line_edit * line)
{
    if (line->cursor == 0)
    {
        return 0;
    }

    for (uint16_t i = (uint16_t) (line->cursor - 1); i < line->length; i++)
    {
        line->text[i] = line->text[i + 1];
    }

    line->cursor--;
    line->length--;

    return 1;
}

uint8_t line_edit_overwrite(struct line_edit * line, char character)
{
    if (line->cursor >= line->length)
    {
        return line_edit_insert(line, character);
    }

    line->text[line->cursor++] = character;
    return 1;
}

uint8_t line_edit_delete(struct line_edit * line)
{
    if (line->cursor >= line->length)
    {
        return 0;
    }

    // The rest of the line, with its NUL, moves one place back
    for (uint16_t i = line->cursor; i < line->length; i++)
    {
        line->text[i] = line->text[i + 1];
    }

    line->length--;

    return 1;
}

uint8_t line_edit_left(struct line_edit * line)
{
    if (line->cursor == 0)
    {
        return 0;
    }

    line->cursor--;
    return 1;
}

uint8_t line_edit_right(struct line_edit * line)
{
    if (line->cursor >= line->length)
    {
        return 0;
    }

    line->cursor++;
    return 1;
}
