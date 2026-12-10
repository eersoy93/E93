/* DESCRIPTION: E93 User-Mode Library Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef E93_H
#define E93_H

#include <stdint.h>

#include "../drivers/screen_colors.h"
#include "syscalls.h"

// What the programs in user mode (the shell and the applications in
// src/apps) have from the kernel. A program starts at main() (user/start.asm),
// and its return value is its exit code.
//
// The programs are ELF files linked at address 0 (user/user.ld), which the
// kernel loads into pages of their own, in an address space of their own:
// their code, data and stack segments start there and end after their
// stack, so a program cannot reach the kernel's memory or other programs'.
// They run in ring 3, where the I/O ports and the privileged instructions
// cannot be used either; an exception stops the program. The programs run
// at the same time, each as a process.

int main(void);

// Ends the program with the exit code. A program linked with the standard
// C library (src/clib, E93CLIB.a) first runs its atexit() functions and
// writes what its streams keep, as exit() does, also when main() returns.
void e93_exit(int code) __attribute__((noreturn));

// Prints length bytes of text, or a NUL-terminated text, in the color
// (screen_colors.h, such as OUTPUT_COLOR)
void e93_write(const char * text, uint32_t length, uint8_t color);
void e93_print(const char * text, uint8_t color);

// Waits for a key and returns its character; in the background, until
// TASKKILL ends the program
char e93_read_char(void);

// The cursor: moved by a number of cells (back if negative), shown from
// one scan line to another, or hidden. e93_backspace() goes back one cell
// and erases it.
void e93_move_cursor(int cells);
void e93_show_cursor(uint8_t start, uint8_t end);
void e93_hide_cursor(void);
void e93_backspace(void);

// The size of the console in characters
void e93_screen_size(int * cols, int * rows);

// The text screen, for full-screen applications in the foreground (not
// the shells): e93_put_text() puts length bytes of Latin-1 text (one
// cell each) at a column and a row in the color, clipped to the row,
// without moving the cursor or scrolling; e93_set_cursor_pos() puts the
// cursor at a column and a row (from 0)
void e93_put_text(int col, int row, const char * text, uint32_t length, uint8_t color);
void e93_set_cursor_pos(int col, int row);

// Writes the text after the application's path on its RUN line (its
// arguments, "" without them) NUL-terminated to the size bytes of buffer,
// and returns its length: size or more if it was cut to fit
uint32_t e93_arguments(char * buffer, uint32_t size);

// For the shell: runs a command in the kernel (1, or 0 if the kernel does
// not have it), and runs an application (E93_RUN_OK with its exit code in
// *exit_code, or another E93_RUN_ result after the kernel printed why;
// "/B" before the path runs it in the background)
int e93_command(const char * name, const char * arguments);
int e93_run(const char * path, int * exit_code);

// For the shell: starts a new shell and waits until it ends (E93_RUN_OK,
// or another E93_RUN_ result after the kernel printed why), and the level
// of this shell (1 for the first one, 0 in an application)
int e93_shell(void);
int e93_shell_level(void);

// The number (PID) of this process, and of the process that started it
// (0 for the first shell)
uint32_t e93_process_id(void);
uint32_t e93_parent_id(void);

// Returns 1 if Ctrl+C was pressed since the last call, and clears it; 0
// in the background
int e93_check_break(void);

// The mouse, for applications in the foreground in a graphics mode
// (E93_SYS_MOUSE of syscalls.h): writes the pointer's position, the
// buttons held and the counter of the changes to *mouse, and returns the
// E93_MOUSE_EVENT_ bits (MOUSE: the counter differs from the sequence that
// *mouse had; KEY: a key waits for e93_read_char()). With wait, it first
// waits for one of them. Returns -1 without a mouse or in a text mode; with
// wait, it then waits for a key and returns E93_MOUSE_EVENT_KEY without
// writing *mouse.
int e93_mouse(struct e93_mouse * mouse, int wait);

// The date and the time of the real-time clock (usually local time):
// returns 0, or -1 if the clock does not give a valid date. The ticks
// since the process started, E93_TICKS_PER_SECOND a second.
int e93_time(struct e93_time * time);
uint32_t e93_clock(void);

// The files (user/file.c; E93_SYS_FILE_ of syscalls.h). The results are a
// handle, a count or a position, or an error that e93_is_error() tells:
// E93_SYS_ERROR for an address outside the program's memory, or one of
// E93_FILE_ERROR_. e93_open() takes the E93_OPEN_ flags; writing always
// adds at the end of the file, and e93_seek() moves where e93_read()
// reads. e93_read_dir() gives the entries of a directory that was opened
// with E93_OPEN_READ: 1 for an entry, 0 after the last one. The kernel
// closes the files that are still open when the program ends.
static inline int e93_is_error(uint32_t result)
{
    return result >= E93_FILE_ERROR_BASE;
}

uint32_t e93_open(const char * path, uint32_t flags);
uint32_t e93_read(uint32_t handle, void * buffer, uint32_t size);
uint32_t e93_file_write(uint32_t handle, const void * buffer, uint32_t size);
uint32_t e93_close(uint32_t handle);
uint32_t e93_seek(uint32_t handle, int32_t offset, uint32_t whence);
uint32_t e93_read_dir(uint32_t handle, struct e93_dir_entry * entry);
uint32_t e93_stat(const char * path, struct e93_dir_entry * entry);
uint32_t e93_delete(const char * path);
uint32_t e93_mkdir(const char * path);
uint32_t e93_rmdir(const char * path);
uint32_t e93_rename(const char * source, const char * destination);

#endif
