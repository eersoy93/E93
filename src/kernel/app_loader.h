/* DESCRIPTION: E93 User-Mode Program Loader Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef APP_LOADER_H
#define APP_LOADER_H

#include <stdint.h>

#include "../cpu/usermode.h"

// Loads and runs the programs of user mode (cpu/usermode.h): the shell,
// which is in the kernel image (kernel/shell_image.asm), and the
// applications, which RUN loads from files.

// The memory of the shell, in the kernel's BSS, and its stack in it
#define SHELL_MEMORY_SIZE (64 * 1024)
#define SHELL_STACK_SIZE (16 * 1024)

// The memory of the application, which the kernel heap gives at the first
// RUN and which every application uses after that, and its stack in it
#define APP_MEMORY_SIZE (256 * 1024)
#define APP_STACK_SIZE (16 * 1024)

// The file name extension of the applications; RUN adds it to a name
// without one when there is no file of that name
#define APP_EXTENSION ".ELF"

// Starts the shell in user mode, and starts it again if it stops; does not
// return
void app_loader_start_shell(void) __attribute__((noreturn));

// The shell, while it runs
struct user_program * app_loader_shell(void);

// RUN: loads the application of the path (as the shell got it: the text up
// to its end, or a text in double quotes) and runs it until it ends.
// Returns E93_RUN_OK with its exit code in *exit_code, or E93_RUN_FAILED
// or E93_RUN_STOPPED (user/syscalls.h) after printing why.
uint32_t app_loader_run(char * arguments, uint32_t * exit_code);

#endif
