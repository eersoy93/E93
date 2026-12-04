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

// Ends the program with the exit code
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

#endif
