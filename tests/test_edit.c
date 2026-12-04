/* DESCRIPTION: E93 Text Editor Unit Tests Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The buffer and the view of E93EDIT (src/apps/E93EDIT), on the host

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/apps/E93EDIT/edit_buffer.h"
#include "../src/apps/E93EDIT/edit_view.h"
#include "../src/drivers/keyboard.h"
#include "../src/user/syscalls.h"

static int failures = 0;

#define CHECK(condition)                                                    \
    do                                                                      \
    {                                                                       \
        if (!(condition))                                                   \
        {                                                                   \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);     \
            failures++;                                                     \
        }                                                                   \
    } while (0)

#define CAPACITY 4096

static uint8_t memory[CAPACITY];
static struct edit_buffer buffer;

// The text of the buffer as a NUL-terminated string
static const char * text_of(const struct edit_buffer * edit)
{
    static char text[CAPACITY + 1];
    uint32_t length = edit_buffer_length(edit);

    for (uint32_t i = 0; i < length; i++)
    {
        text[i] = (char) edit_buffer_char_at(edit, i);
    }

    text[length] = '\0';
    return text;
}

// Loads the bytes of a file into a buffer of the capacity
static uint8_t load(const char * file, uint32_t size, uint32_t capacity)
{
    edit_buffer_init(&buffer, memory, capacity);
    memcpy(memory, file, size);
    return edit_buffer_load_raw(&buffer, size);
}

// Saves the text in parts of part_size bytes
static uint32_t save(uint8_t ending, uint32_t part_size, char * out)
{
    struct edit_save state;
    uint32_t total = 0;
    uint32_t count;

    edit_save_start(&state);

    while ((count = edit_buffer_save_chunk(&buffer, &state, (uint8_t *) out + total, part_size, ending)) != 0)
    {
        CHECK(count <= part_size);
        total += count;
    }

    out[total] = '\0';
    return total;
}

static void test_gap_editing(void)
{
    edit_buffer_init(&buffer, memory, 8);
    CHECK(edit_buffer_length(&buffer) == 0);
    CHECK(buffer.lines == 1);

    for (const char * c = "hello"; *c != '\0'; c++)
    {
        CHECK(edit_buffer_insert(&buffer, edit_buffer_length(&buffer), (uint8_t) *c));
    }

    CHECK(strcmp(text_of(&buffer), "hello") == 0);
    CHECK(edit_buffer_insert(&buffer, 0, '>'));
    CHECK(edit_buffer_insert(&buffer, 3, '\n'));
    CHECK(strcmp(text_of(&buffer), ">he\nllo") == 0);
    CHECK(buffer.lines == 2);
    CHECK(edit_buffer_insert(&buffer, 7, '!'));
    // Full: 8 bytes
    CHECK(!edit_buffer_insert(&buffer, 2, 'x'));
    CHECK(strcmp(text_of(&buffer), ">he\nllo!") == 0);
    // Past the end
    CHECK(edit_buffer_delete(&buffer, 3));
    CHECK(!edit_buffer_insert(&buffer, 9, 'x'));
    CHECK(strcmp(text_of(&buffer), ">hello!") == 0);
    CHECK(buffer.lines == 1);
    CHECK(edit_buffer_backspace(&buffer, 1));
    CHECK(!edit_buffer_backspace(&buffer, 0));
    CHECK(!edit_buffer_delete(&buffer, 6));
    CHECK(strcmp(text_of(&buffer), "hello!") == 0);
    edit_buffer_delete_range(&buffer, 4, 10);
    CHECK(strcmp(text_of(&buffer), "hell") == 0);

    // The gap anywhere keeps the text
    for (uint32_t offset = 0; offset <= 4; offset++)
    {
        edit_buffer_move_gap(&buffer, 4 - offset);
        CHECK(strcmp(text_of(&buffer), "hell") == 0);
        edit_buffer_move_gap(&buffer, offset);
        CHECK(strcmp(text_of(&buffer), "hell") == 0);
    }
}

static void test_line_counts(void)
{
    edit_buffer_init(&buffer, memory, CAPACITY);

    for (const char * c = "a\nb\n\nc"; *c != '\0'; c++)
    {
        edit_buffer_insert(&buffer, edit_buffer_length(&buffer), (uint8_t) *c);
    }

    CHECK(buffer.lines == 4);
    CHECK(edit_buffer_line_start(&buffer, 5) == 5);
    CHECK(edit_buffer_line_start(&buffer, 3) == 2);
    CHECK(edit_buffer_line_end(&buffer, 0) == 1);
    CHECK(edit_buffer_line_end(&buffer, 4) == 4);
    CHECK(edit_buffer_line_end(&buffer, 5) == 6);
    CHECK(edit_buffer_next_line(&buffer, 0) == 2);
    CHECK(edit_buffer_next_line(&buffer, 5) == EDIT_NO_LINE);
    CHECK(edit_buffer_previous_line(&buffer, 5) == 4);
    CHECK(edit_buffer_previous_line(&buffer, 1) == EDIT_NO_LINE);
    // Deleting an LF joins two lines
    CHECK(edit_buffer_delete(&buffer, 3));
    CHECK(buffer.lines == 3);
    CHECK(edit_buffer_backspace(&buffer, 2));
    CHECK(buffer.lines == 2);
    CHECK(strcmp(text_of(&buffer), "ab\nc") == 0);
}

static void test_loads(void)
{
    char out[64];

    // CRLF: the CRs go, and come back when the text is saved
    CHECK(load("one\r\ntwo\r\n", 10, CAPACITY) == EDIT_ENDING_CRLF);
    CHECK(strcmp(text_of(&buffer), "one\ntwo\n") == 0);
    CHECK(buffer.lines == 3);
    CHECK(save(EDIT_ENDING_CRLF, 64, out) == 10 && strcmp(out, "one\r\ntwo\r\n") == 0);

    // LF: kept as it is
    CHECK(load("one\ntwo\nthree", 13, CAPACITY) == EDIT_ENDING_LF);
    CHECK(strcmp(text_of(&buffer), "one\ntwo\nthree") == 0);
    CHECK(buffer.lines == 3);
    CHECK(save(EDIT_ENDING_LF, 64, out) == 13 && strcmp(out, "one\ntwo\nthree") == 0);

    // Mixed: most lines decide; with LF, the CRs of the CRLFs are kept
    CHECK(load("a\r\nb\r\nc\n", 8, CAPACITY) == EDIT_ENDING_CRLF);
    CHECK(strcmp(text_of(&buffer), "a\nb\nc\n") == 0);
    CHECK(load("a\r\nb\nc\n", 7, CAPACITY) == EDIT_ENDING_LF);
    CHECK(strcmp(text_of(&buffer), "a\r\nb\nc\n") == 0);
    CHECK(save(EDIT_ENDING_LF, 64, out) == 7 && strcmp(out, "a\r\nb\nc\n") == 0);

    // A CR that is not before an LF stays, also at the end
    CHECK(load("a\rb\r\r\nc\r", 8, CAPACITY) == EDIT_ENDING_CRLF);
    CHECK(strcmp(text_of(&buffer), "a\rb\r\nc\r") == 0);
    CHECK(buffer.lines == 2);
    CHECK(save(EDIT_ENDING_CRLF, 64, out) == 8 && memcmp(out, "a\rb\r\r\nc\r", 8) == 0);

    // An empty file, and one without a line ending, get CRLF
    CHECK(load("", 0, CAPACITY) == EDIT_ENDING_CRLF);
    CHECK(edit_buffer_length(&buffer) == 0 && buffer.lines == 1);
    CHECK(save(EDIT_ENDING_CRLF, 64, out) == 0);
    CHECK(load("no newline", 10, CAPACITY) == EDIT_ENDING_CRLF);
    CHECK(buffer.lines == 1);
    CHECK(save(EDIT_ENDING_CRLF, 64, out) == 10 && strcmp(out, "no newline") == 0);

    // The bytes 80h-FFh and the tabs are kept
    CHECK(load("\xe9t\xe9\t\xff\n", 6, CAPACITY) == EDIT_ENDING_LF);
    CHECK(save(EDIT_ENDING_LF, 64, out) == 6 && memcmp(out, "\xe9t\xe9\t\xff\n", 6) == 0);
}

// The round trip of CRLF in parts of 1 to 3 bytes, which split the CRLFs
static void test_save_parts(void)
{
    const char * file = "line 1\r\nline 2\r\n\r\nend\r\n";
    char out[64];

    for (uint32_t part = 1; part <= 3; part++)
    {
        load(file, (uint32_t) strlen(file), CAPACITY);
        CHECK(save(EDIT_ENDING_CRLF, part, out) == strlen(file));
        CHECK(strcmp(out, file) == 0);
    }

    // The text as LF
    load(file, (uint32_t) strlen(file), CAPACITY);
    CHECK(save(EDIT_ENDING_LF, 2, out) == 19 && strcmp(out, "line 1\nline 2\n\nend\n") == 0);
}

static void test_capacity(void)
{
    static char file[16];

    // Exactly the capacity fits; the editor refuses one byte more before
    // loading, and the buffer is full then
    memset(file, 'x', sizeof(file));
    CHECK(load(file, 16, 16) == EDIT_ENDING_CRLF);
    CHECK(edit_buffer_length(&buffer) == 16);
    CHECK(!edit_buffer_insert(&buffer, 0, 'y'));
    CHECK(edit_buffer_delete(&buffer, 0));
    CHECK(edit_buffer_insert(&buffer, 0, 'y'));
    CHECK(!edit_buffer_insert(&buffer, 0, 'y'));

    // CRLFs leave room after loading
    memcpy(file, "a\r\nb\r\nc\r\nd\r\ne\r\nf\r\n", 16);
    CHECK(load(file, 16, 16) == EDIT_ENDING_CRLF);
    CHECK(edit_buffer_length(&buffer) == 11);
    CHECK(buffer.lines == 6);
}

static void test_columns(void)
{
    load("\tab\tc\n12345678\tx", 17, CAPACITY);
    CHECK(edit_buffer_column_of(&buffer, 0, 0) == 0);
    CHECK(edit_buffer_column_of(&buffer, 0, 1) == 8);
    CHECK(edit_buffer_column_of(&buffer, 0, 3) == 10);
    CHECK(edit_buffer_column_of(&buffer, 0, 4) == 16);
    CHECK(edit_buffer_column_of(&buffer, 0, 5) == 17);
    CHECK(edit_buffer_column_of(&buffer, 6, 15) == 16);
    // A column in a tab is the tab's offset; after the end, the end
    CHECK(edit_buffer_offset_at_column(&buffer, 0, 0) == 0);
    CHECK(edit_buffer_offset_at_column(&buffer, 0, 5) == 0);
    CHECK(edit_buffer_offset_at_column(&buffer, 0, 8) == 1);
    CHECK(edit_buffer_offset_at_column(&buffer, 0, 12) == 3);
    CHECK(edit_buffer_offset_at_column(&buffer, 0, 16) == 4);
    CHECK(edit_buffer_offset_at_column(&buffer, 0, 99) == 5);
    CHECK(edit_buffer_offset_at_column(&buffer, 6, 9) == 14);
    CHECK(edit_buffer_offset_at_column(&buffer, 6, 16) == 15);
}

// A text of count lines "0", "1", ..., without a final LF
static void numbered_lines(uint32_t count)
{
    edit_buffer_init(&buffer, memory, CAPACITY);

    for (uint32_t line = 0; line < count; line++)
    {
        char number[12];
        int length = snprintf(number, sizeof(number), (line + 1 < count) ? "%u\n" : "%u", line);

        for (int i = 0; i < length; i++)
        {
            edit_buffer_insert(&buffer, edit_buffer_length(&buffer), (uint8_t) number[i]);
        }
    }
}

// The view is right: its line, its top and the offsets agree
static int view_consistent(const struct edit_view * view)
{
    uint32_t line = 0;
    uint32_t top_line = 0;

    for (uint32_t i = 0; i < view->cursor; i++)
    {
        line += edit_buffer_char_at(view->buffer, i) == '\n';
    }

    for (uint32_t i = 0; i < view->top; i++)
    {
        top_line += edit_buffer_char_at(view->buffer, i) == '\n';
    }

    return line == view->line && top_line == view->top_line &&
           edit_buffer_line_start(view->buffer, view->top) == view->top && view->line >= view->top_line &&
           view->line < view->top_line + view->rows && edit_view_column(view) >= view->left &&
           edit_view_column(view) < view->left + view->cols;
}

static void test_movement(void)
{
    struct edit_view view;

    numbered_lines(3);
    edit_view_init(&view, &buffer, 23, 80);
    // Up on the first line and Left at the start stay
    edit_view_up(&view);
    edit_view_left(&view);
    CHECK(view.cursor == 0 && view.line == 0);
    edit_view_end(&view);
    CHECK(view.cursor == 1);
    edit_view_right(&view);
    CHECK(view.cursor == 2 && view.line == 1);
    edit_view_left(&view);
    CHECK(view.cursor == 1 && view.line == 0);
    edit_view_down(&view);
    edit_view_down(&view);
    CHECK(view.line == 2 && view.cursor == 5);
    // Down on the last line and Right at the end stay
    edit_view_down(&view);
    edit_view_right(&view);
    CHECK(view.line == 2 && view.cursor == 5);
    edit_view_home(&view);
    CHECK(view.cursor == 4);
    CHECK(view_consistent(&view));

    // Up and Down keep the column through a short line
    load("abcdef\nx\nabcdef", 15, CAPACITY);
    edit_view_init(&view, &buffer, 23, 80);
    edit_view_end(&view);
    edit_view_down(&view);
    CHECK(view.cursor == 8);
    edit_view_down(&view);
    CHECK(view.cursor == 15);
    edit_view_up(&view);
    edit_view_up(&view);
    CHECK(view.cursor == 6 && view.line == 0);

    // An empty text
    edit_buffer_init(&buffer, memory, CAPACITY);
    edit_view_init(&view, &buffer, 1, 1);
    edit_view_down(&view);
    edit_view_page_down(&view);
    edit_view_end(&view);
    edit_view_right(&view);
    edit_view_page_up(&view);
    CHECK(view.cursor == 0 && view.line == 0 && view.top == 0);
    CHECK(edit_view_backspace(&view) == EDIT_NONE);
    CHECK(edit_view_delete(&view) == EDIT_NONE);
    CHECK(edit_view_delete_line(&view) == EDIT_NONE);

    // The sizes are kept to the screens of E93
    edit_view_init(&view, &buffer, 0, 500);
    CHECK(view.rows == 1 && view.cols == EDIT_VIEW_COLS_MAX);
    edit_view_init(&view, &buffer, 100, 0);
    CHECK(view.rows == EDIT_VIEW_ROWS_MAX && view.cols == 1);
}

// Page Down and Page Up on a screen of text rows
static void check_pages(uint32_t rows, uint32_t cols)
{
    struct edit_view view;
    uint32_t lines = 3 * rows + 5;

    numbered_lines(lines);
    edit_view_init(&view, &buffer, rows, cols);
    edit_view_page_down(&view);
    CHECK(view.line == rows && view.top_line == rows);
    CHECK(view_consistent(&view));
    edit_view_page_down(&view);
    edit_view_page_down(&view);
    CHECK(view.line == 3 * rows);
    CHECK(view.top_line == ((3 * rows < lines - rows) ? 3 * rows : lines - rows));
    CHECK(view_consistent(&view));
    // The last screen shows the last line at its bottom
    for (uint32_t i = 0; i < lines; i++)
    {
        edit_view_page_down(&view);
    }

    CHECK(view.top_line == lines - rows);
    CHECK(view.line == lines - 1);
    CHECK(view_consistent(&view));
    edit_view_page_down(&view);
    CHECK(view.line == lines - 1 && view.top_line == lines - rows);
    edit_view_page_up(&view);
    CHECK(view.top_line == lines - 2 * rows && view.line == lines - 1 - rows);
    CHECK(view_consistent(&view));

    for (uint32_t i = 0; i < lines; i++)
    {
        edit_view_page_up(&view);
    }

    CHECK(view.top_line == 0 && view.top == 0 && view.line == 0);
    CHECK(view_consistent(&view));

    // Down past the last row scrolls by one line
    for (uint32_t i = 0; i < rows; i++)
    {
        edit_view_down(&view);
    }

    CHECK(view.line == rows && view.top_line == 1);
    CHECK(view_consistent(&view));
}

static void test_pages(void)
{
    check_pages(62, 160);
    check_pages(23, 80);
    check_pages(1, 40);
}

static void test_changes(void)
{
    struct edit_view view;

    edit_buffer_init(&buffer, memory, CAPACITY);
    edit_view_init(&view, &buffer, 3, 10);

    for (const char * c = "ab"; *c != '\0'; c++)
    {
        CHECK(edit_view_type(&view, (uint8_t) *c) == EDIT_DONE);
    }

    CHECK(edit_view_enter(&view) == EDIT_DONE);
    CHECK(edit_view_type(&view, 'c') == EDIT_DONE);
    CHECK(strcmp(text_of(&buffer), "ab\nc") == 0);
    CHECK(view.line == 1 && view.cursor == 4);

    // Enter in the middle of a line splits it
    edit_view_up(&view);
    CHECK(view.cursor == 1);
    CHECK(edit_view_enter(&view) == EDIT_DONE);
    CHECK(strcmp(text_of(&buffer), "a\nb\nc") == 0);
    CHECK(view.line == 1 && view.cursor == 2 && buffer.lines == 3);

    // Backspace at the start of a line joins it to the line before
    CHECK(edit_view_backspace(&view) == EDIT_DONE);
    CHECK(strcmp(text_of(&buffer), "ab\nc") == 0);
    CHECK(view.line == 0 && view.cursor == 1);
    CHECK(view_consistent(&view));

    // Overwrite types over the characters, but not over the line's end
    view.overwrite = 1;
    CHECK(edit_view_type(&view, 'X') == EDIT_DONE);
    CHECK(edit_view_type(&view, 'Y') == EDIT_DONE);
    CHECK(strcmp(text_of(&buffer), "aXY\nc") == 0);
    view.overwrite = 0;

    // F4 deletes the line with its end, and the text of the last line
    CHECK(edit_view_delete_line(&view) == EDIT_DONE);
    CHECK(strcmp(text_of(&buffer), "c") == 0);
    CHECK(view.cursor == 0 && view.line == 0 && buffer.lines == 1);
    CHECK(edit_view_delete_line(&view) == EDIT_DONE);
    CHECK(edit_buffer_length(&buffer) == 0);

    // A long line scrolls to the left and back
    for (int i = 0; i < 25; i++)
    {
        edit_view_type(&view, (uint8_t) ('a' + i));
    }

    CHECK(view.left == 16 && edit_view_column(&view) == 25);
    CHECK(view_consistent(&view));
    edit_view_home(&view);
    CHECK(view.left == 0);
    CHECK(edit_view_delete(&view) == EDIT_DONE);
    CHECK(text_of(&buffer)[0] == 'b');

    // A tab moves to the next stop
    CHECK(edit_view_type(&view, '\t') == EDIT_DONE);
    CHECK(edit_view_column(&view) == 8);

    // Scrolling down as lines are added, and back up when they are joined
    edit_buffer_init(&buffer, memory, CAPACITY);
    edit_view_init(&view, &buffer, 3, 10);

    for (int i = 0; i < 5; i++)
    {
        edit_view_enter(&view);
    }

    CHECK(view.line == 5 && view.top_line == 3);
    CHECK(view_consistent(&view));

    for (int i = 0; i < 5; i++)
    {
        edit_view_backspace(&view);
        CHECK(view_consistent(&view));
    }

    CHECK(view.line == 0 && view.top_line == 0 && edit_buffer_length(&buffer) == 0);

    // A full text
    edit_buffer_init(&buffer, memory, 2);
    edit_view_init(&view, &buffer, 3, 10);
    CHECK(edit_view_type(&view, 'a') == EDIT_DONE);
    CHECK(edit_view_enter(&view) == EDIT_DONE);
    CHECK(edit_view_type(&view, 'b') == EDIT_FULL);
    CHECK(edit_view_enter(&view) == EDIT_FULL);
    CHECK(view.cursor == 2 && view.line == 1);
}

// The keys that the programs get (user/syscalls.h) are those of the
// keyboard driver
static void test_key_codes(void)
{
    static const struct
    {
        char kernel;
        uint32_t program;
    } keys[] = {
        { KEY_CHAR_BREAK, E93_KEY_BREAK }, { KEY_CHAR_BACKSPACE, E93_KEY_BACKSPACE }, { '\t', E93_KEY_TAB },
        { KEY_CHAR_ENTER, E93_KEY_ENTER }, { KEY_CHAR_UP, E93_KEY_UP }, { KEY_CHAR_DOWN, E93_KEY_DOWN },
        { KEY_CHAR_LEFT, E93_KEY_LEFT }, { KEY_CHAR_RIGHT, E93_KEY_RIGHT }, { KEY_CHAR_INSERT, E93_KEY_INSERT },
        { KEY_CHAR_DELETE, E93_KEY_DELETE }, { KEY_CHAR_HOME, E93_KEY_HOME }, { KEY_CHAR_END, E93_KEY_END },
        { KEY_CHAR_PAGE_UP, E93_KEY_PAGE_UP }, { KEY_CHAR_PAGE_DOWN, E93_KEY_PAGE_DOWN },
        { KEY_CHAR_ESCAPE, E93_KEY_ESCAPE }, { KEY_CHAR_F1, E93_KEY_F1 }, { KEY_CHAR_F2, E93_KEY_F2 },
        { KEY_CHAR_F3, E93_KEY_F3 }, { KEY_CHAR_F4, E93_KEY_F4 },
    };

    for (uint32_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
    {
        CHECK((uint8_t) keys[i].kernel == keys[i].program);
    }
}

int main(void)
{
    test_key_codes();
    test_gap_editing();
    test_line_counts();
    test_loads();
    test_save_parts();
    test_capacity();
    test_columns();
    test_movement();
    test_pages();
    test_changes();

    if (failures != 0)
    {
        printf("%d check(s) failed\n", failures);
        return 1;
    }

    printf("All editor tests passed\n");
    return 0;
}
