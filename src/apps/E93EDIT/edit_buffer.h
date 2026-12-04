/* DESCRIPTION: E93 Text Editor Buffer Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef EDIT_BUFFER_H
#define EDIT_BUFFER_H

#include <stdint.h>

// The text of E93EDIT in a gap buffer: the bytes before the cursor are at
// the start of the memory, those after it at its end, and the free bytes
// (the gap) are between them, so typing and deleting at the cursor move
// nothing. The text has LF line endings; the file's own (CRLF or LF) is
// taken off when it is loaded and put back when it is saved. A CR that is
// not before an LF, a tab and the bytes 80h-FFh are kept as they are.
// The code has no system calls, so that it is tested on the host
// (tests/test_edit.c).

struct edit_buffer
{
    uint8_t * data;
    uint32_t capacity;
    uint32_t gap_start;     // The text is data[0, gap_start) and data[gap_end, capacity)
    uint32_t gap_end;
    uint32_t lines;         // The LFs of the text and 1
};

// The line endings of a file
#define EDIT_ENDING_LF   0
#define EDIT_ENDING_CRLF 1

// The tab stops are 8 columns apart
#define EDIT_TAB_WIDTH 8

// No such line
#define EDIT_NO_LINE 0xFFFFFFFF

// An empty text in the capacity bytes at data
void edit_buffer_init(struct edit_buffer * buffer, uint8_t * data, uint32_t capacity);

// The bytes of a file have been read into data[0, size), size being at
// most the capacity: makes them the text. The line ending is CRLF if
// most lines end with CRLF, or if no line has an ending; then each CRLF
// becomes an LF. Otherwise it is LF, and every byte is kept. Returns
// the EDIT_ENDING_.
uint8_t edit_buffer_load_raw(struct edit_buffer * buffer, uint32_t size);

uint32_t edit_buffer_length(const struct edit_buffer * buffer);

// The byte at an offset of the text, which is below its length
uint8_t edit_buffer_char_at(const struct edit_buffer * buffer, uint32_t offset);

// Moves the gap to an offset of the text (at most its length)
void edit_buffer_move_gap(struct edit_buffer * buffer, uint32_t offset);

// Puts a byte in at an offset; 0 if the buffer is full, or 1
int edit_buffer_insert(struct edit_buffer * buffer, uint32_t offset, uint8_t character);

// Deletes the byte at an offset (Delete), or the one before it
// (Backspace); 0 if there is none, or 1
int edit_buffer_delete(struct edit_buffer * buffer, uint32_t offset);
int edit_buffer_backspace(struct edit_buffer * buffer, uint32_t offset);

// Deletes count bytes from an offset (as many as there are)
void edit_buffer_delete_range(struct edit_buffer * buffer, uint32_t offset, uint32_t count);

// The line of an offset: where it starts, and where it ends (its LF, or
// the length of the text for the last line)
uint32_t edit_buffer_line_start(const struct edit_buffer * buffer, uint32_t offset);
uint32_t edit_buffer_line_end(const struct edit_buffer * buffer, uint32_t offset);

// The start of the line after or before the line of an offset, or
// EDIT_NO_LINE on the last or the first line
uint32_t edit_buffer_next_line(const struct edit_buffer * buffer, uint32_t offset);
uint32_t edit_buffer_previous_line(const struct edit_buffer * buffer, uint32_t offset);

// The column on the screen of an offset of the line that starts at
// line_start, with the tabs; and the offset of the line whose column is
// the last one not after column (the end of the line if it is shorter)
uint32_t edit_buffer_column_of(const struct edit_buffer * buffer, uint32_t line_start, uint32_t offset);
uint32_t edit_buffer_offset_at_column(const struct edit_buffer * buffer, uint32_t line_start, uint32_t column);

// Writing the text to a file a part at a time, with its line ending
struct edit_save
{
    uint32_t offset;        // The next byte of the text
    uint8_t lf_pending;     // The CR of a CRLF was written, its LF was not
};

void edit_save_start(struct edit_save * save);

// Writes the next bytes of the file, at most size, to out, with each LF
// as CRLF for EDIT_ENDING_CRLF. Returns their number, 0 at the end.
uint32_t edit_buffer_save_chunk(const struct edit_buffer * buffer, struct edit_save * save, uint8_t * out,
                                uint32_t size, uint8_t ending);

#endif
