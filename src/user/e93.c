/* DESCRIPTION: E93 User-Mode Library Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "e93.h"

// INT 80h with the number in EAX and up to three arguments in EBX, ECX
// and EDX; the result is in EAX
static uint32_t system_call(uint32_t number, uint32_t first, uint32_t second, uint32_t third)
{
    uint32_t result;

    asm volatile("int $0x80"
                 : "=a" (result)
                 : "a" (number), "b" (first), "c" (second), "d" (third)
                 : "memory");

    return result;
}

// The standard C library's functions for the end of the program: weak, so
// that a program without that library has none (the addresses are 0), and
// a program gets each one only with the part of the library that has it
extern void e93_clib_run_atexit(void) __attribute__((weak));
extern void e93_clib_flush_all(void) __attribute__((weak));

void e93_exit(int code)
{
    if (e93_clib_run_atexit)
    {
        e93_clib_run_atexit();
    }

    if (e93_clib_flush_all)
    {
        e93_clib_flush_all();
    }

    system_call(E93_SYS_EXIT, (uint32_t) code, 0, 0);

    // The kernel does not come back
    while (1)
    {
    }
}

void e93_write(const char * text, uint32_t length, uint8_t color)
{
    system_call(E93_SYS_WRITE, (uint32_t) text, length, color);
}

void e93_print(const char * text, uint8_t color)
{
    uint32_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    e93_write(text, length, color);
}

char e93_read_char(void)
{
    return (char) system_call(E93_SYS_READ_CHAR, 0, 0, 0);
}

void e93_move_cursor(int cells)
{
    system_call(E93_SYS_MOVE_CURSOR, (uint32_t) cells, 0, 0);
}

void e93_show_cursor(uint8_t start, uint8_t end)
{
    system_call(E93_SYS_SET_CURSOR, start, end, 0);
}

void e93_hide_cursor(void)
{
    system_call(E93_SYS_SET_CURSOR, E93_CURSOR_HIDDEN, 0, 0);
}

void e93_backspace(void)
{
    system_call(E93_SYS_BACKSPACE, 0, 0, 0);
}

void e93_screen_size(int * cols, int * rows)
{
    uint32_t size = system_call(E93_SYS_SCREEN_SIZE, 0, 0, 0);

    *cols = (int) (size & 0xFFFF);
    *rows = (int) (size >> 16);
}

void e93_put_text(int col, int row, const char * text, uint32_t length, uint8_t color)
{
    system_call(E93_SYS_PUT_TEXT, ((uint32_t) row << 16) | ((uint32_t) col & 0xFFFF), (uint32_t) text,
                ((uint32_t) color << 16) | (length & 0xFFFF));
}

void e93_set_cursor_pos(int col, int row)
{
    system_call(E93_SYS_SET_CURSOR_POS, (uint32_t) col, (uint32_t) row, 0);
}

uint32_t e93_arguments(char * buffer, uint32_t size)
{
    return system_call(E93_SYS_ARGUMENTS, (uint32_t) buffer, size, 0);
}

int e93_command(const char * name, const char * arguments)
{
    return (int) system_call(E93_SYS_COMMAND, (uint32_t) name, (uint32_t) arguments, 0);
}

int e93_run(const char * path, int * exit_code)
{
    uint32_t result;
    uint32_t code = 0;

    asm volatile("int $0x80"
                 : "=a" (result), "+d" (code)
                 : "a" (E93_SYS_RUN), "b" ((uint32_t) path)
                 : "memory");

    *exit_code = (int) code;
    return (int) result;
}

int e93_shell(void)
{
    return (int) system_call(E93_SYS_SHELL, 0, 0, 0);
}

int e93_shell_level(void)
{
    return (int) system_call(E93_SYS_SHELL_LEVEL, 0, 0, 0);
}

uint32_t e93_process_id(void)
{
    return system_call(E93_SYS_PROCESS_ID, 0, 0, 0);
}

uint32_t e93_parent_id(void)
{
    return system_call(E93_SYS_PARENT_ID, 0, 0, 0);
}

int e93_check_break(void)
{
    return (int) system_call(E93_SYS_CHECK_BREAK, 0, 0, 0);
}

int e93_mouse(struct e93_mouse * mouse, int wait)
{
    uint32_t result = system_call(E93_SYS_MOUSE, (uint32_t) mouse, wait ? E93_MOUSE_WAIT : 0, 0);

    return (result == E93_SYS_ERROR) ? -1 : (int) result;
}

int e93_time(struct e93_time * time)
{
    return (system_call(E93_SYS_TIME, (uint32_t) time, 0, 0) == E93_SYS_ERROR) ? -1 : 0;
}

uint32_t e93_clock(void)
{
    return system_call(E93_SYS_CLOCK, 0, 0, 0);
}
