/* DESCRIPTION: E93 System Call Numbers Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SYSCALLS_H
#define SYSCALLS_H

// The system calls of E93, which the kernel (kernel/syscall.c) and the
// user-mode programs (user/e93.c) share.
//
// A program in user mode calls the kernel with INT 80h: EAX is the number
// of the call, EBX, ECX and EDX are its arguments, and the result is in
// EAX (and EDX for E93_SYS_RUN). Addresses are offsets in the program's
// own segments; the kernel checks that what they point at is in them.
// Other registers are kept.

#define E93_SYSCALL_INTERRUPT 0x80

// Ends the program; EBX is its exit code
#define E93_SYS_EXIT 0

// Prints ECX bytes from EBX with the color attribute in DL; NUL bytes are
// left out. UTF-8 is decoded as the console does it.
#define E93_SYS_WRITE 1

// Waits for a key and returns its character (libc/io.h: KEY_CHAR_...)
#define E93_SYS_READ_CHAR 2

// Moves the cursor by EBX cells (back if negative) without changing the text
#define E93_SYS_MOVE_CURSOR 3

// Shows the cursor from scan line EBX to ECX, or hides it if EBX is 0FFh
#define E93_SYS_SET_CURSOR 4
#define E93_CURSOR_HIDDEN 0xFF

// Goes back one cell and erases it
#define E93_SYS_BACKSPACE 5

// Returns the size of the console: the columns in bits 0-15, the rows in
// bits 16-31
#define E93_SYS_SCREEN_SIZE 6

// For the shell only: runs the command that EBX names (in upper case) with
// the arguments at ECX in the kernel (kernel/command_service.h). Returns 1
// if the kernel has the command, or 0.
#define E93_SYS_COMMAND 7

// For the shell only: runs the application of the path at EBX (as RUN
// takes it) in user mode and waits until it ends. Returns E93_RUN_OK with
// its exit code in EDX, or another E93_RUN_ result; the kernel has printed
// why then.
#define E93_SYS_RUN 8

// For a shell only: starts a new shell, which runs until END or EXIT
// ends it, and waits for it. Returns E93_RUN_OK, or E93_RUN_FAILED or
// E93_RUN_STOPPED after the kernel has printed why.
#define E93_SYS_SHELL 9

// Returns the level of the calling shell: 1 for the first shell, 2 for the
// one that it started, ...; 0 for an application
#define E93_SYS_SHELL_LEVEL 10

// Return the number (PID) of the calling process, and of the process that
// started it (0 for the first shell, which the kernel started)
#define E93_SYS_PROCESS_ID 11
#define E93_SYS_PARENT_ID  12

#define E93_RUN_OK      0
#define E93_RUN_FAILED  1   // It could not be loaded
#define E93_RUN_STOPPED 2   // It was stopped after an exception

// The result of an unknown call, of a call that the program may not make,
// and of a call with an address outside the program's segments
#define E93_SYS_ERROR 0xFFFFFFFF

#endif
