/* DESCRIPTION: E93 Text Editor View Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef EDIT_VIEW_H
#define EDIT_VIEW_H

#include <stdint.h>

#include "edit_buffer.h"

// The cursor of E93EDIT in its text and the part of the text that the
// screen shows: the rows of text between the title row and the status
// row, from a line (top), and the columns from a column (left), which
// follows the cursor in long lines. The moves and the changes of the
// text at the cursor keep the cursor on the screen. Without system calls,
// as edit_buffer.c.

// The text rows (a screen of at most 64 rows has 62) and the columns
#define EDIT_VIEW_ROWS_MAX 62
#define EDIT_VIEW_COLS_MAX 160

struct edit_view
{
    struct edit_buffer * buffer;
    uint32_t cursor;            // The offset of the cursor in the text
    uint32_t line;              // The line of the cursor, from 0
    uint32_t wanted_column;     // The column that Up and Down keep to
    uint32_t top;               // The offset of the first line shown
    uint32_t top_line;          // Its number
    uint32_t left;              // The first column shown
    uint32_t rows;              // The rows of text
    uint32_t cols;
    uint8_t overwrite;          // Typing replaces the character at the cursor (Insert)
};

// A view of the text from its start, with rows of text and columns (kept
// from 1 to EDIT_VIEW_ROWS_MAX and EDIT_VIEW_COLS_MAX)
void edit_view_init(struct edit_view * view, struct edit_buffer * buffer, uint32_t rows, uint32_t cols);

// The column of the cursor on its line, with the tabs
uint32_t edit_view_column(const struct edit_view * view);

// The moves of the keys
void edit_view_left(struct edit_view * view);
void edit_view_right(struct edit_view * view);
void edit_view_up(struct edit_view * view);
void edit_view_down(struct edit_view * view);
void edit_view_home(struct edit_view * view);
void edit_view_end(struct edit_view * view);
void edit_view_page_up(struct edit_view * view);
void edit_view_page_down(struct edit_view * view);

// The changes at the cursor. They return EDIT_DONE, or EDIT_NONE when
// there is nothing to delete, or EDIT_FULL when the text has no room;
// nothing is changed then.
#define EDIT_NONE 0
#define EDIT_DONE 1
#define EDIT_FULL 2

// Types a character (a tab too), over the one at the cursor in overwrite
// mode, except at the end of a line
int edit_view_type(struct edit_view * view, uint8_t character);

// Enter: splits the line at the cursor
int edit_view_enter(struct edit_view * view);
int edit_view_backspace(struct edit_view * view);
int edit_view_delete(struct edit_view * view);

// Deletes the line of the cursor with its ending (the text of the last
// line); the cursor goes to the start of the line after it
int edit_view_delete_line(struct edit_view * view);

#endif
