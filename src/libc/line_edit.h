/* DESCRIPTION: E93 C Library Line Editing Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef LINE_EDIT_H
#define LINE_EDIT_H

#include <stdint.h>

#include "io.h"

// The line being typed and the place in it where typing goes. These keep
// only the text; the caller shows it on the screen (libc/io.c).
struct line_edit
{
    char text[INPUT_BUFFER_SIZE];  // NUL-terminated
    uint16_t length;
    uint16_t cursor;               // 0 to length
};

// Replaces the line (cut if it is too long), with the cursor at its end
void line_edit_set(struct line_edit * line, const char * text);

// Puts a character in at the cursor and moves past it. Returns 0 if the
// line is full.
uint8_t line_edit_insert(struct line_edit * line, char character);

// Puts a character in place of the one at the cursor and moves past it;
// at the end of the line, it is added. Returns 0 if the line is full.
uint8_t line_edit_overwrite(struct line_edit * line, char character);

// Removes the character before the cursor. Returns 0 at the start.
uint8_t line_edit_backspace(struct line_edit * line);

// Removes the character at the cursor (Delete). Returns 0 at the end.
uint8_t line_edit_delete(struct line_edit * line);

// Move the cursor by one character; return 0 at an end of the line
uint8_t line_edit_left(struct line_edit * line);
uint8_t line_edit_right(struct line_edit * line);

#endif
