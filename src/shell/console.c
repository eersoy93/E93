/* DESCRIPTION: E93 Shell Console Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The shell runs in user mode, so it reaches the console only through
// system calls. These are the console functions of the kernel's C library
// (libc/io.h, drivers/screen.h) that the shell and the code it shares with
// the kernel (libc/pager.c, libc/line_edit.c) use, made with the system
// calls of user/e93.h.

#include "../drivers/screen.h"
#include "../libc/io.h"
#include "../user/e93.h"

void print_char(char character, char attribute)
{
    e93_write(&character, 1, (uint8_t) attribute);
}

void print(char * str, char attribute)
{
    e93_print(str, (uint8_t) attribute);
}

void println(char * str, char attribute)
{
    print(str, attribute);
    print_char('\n', attribute);
}

char read_char(void)
{
    return e93_read_char();
}

void printl_backspace(void)
{
    e93_backspace();
}

void screen_move_cursor(int cells)
{
    e93_move_cursor(cells);
}

void enable_cursor(uint8_t cursor_start, uint8_t cursor_end)
{
    e93_show_cursor(cursor_start, cursor_end);
}

void disable_cursor(void)
{
    e93_hide_cursor();
}

int screen_get_cols(void)
{
    int cols = 0;
    int rows = 0;

    e93_screen_size(&cols, &rows);
    return cols;
}

int screen_get_rows(void)
{
    int cols = 0;
    int rows = 0;

    e93_screen_size(&cols, &rows);
    return rows;
}
