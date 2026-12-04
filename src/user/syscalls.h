/* DESCRIPTION: E93 System Call Numbers Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SYSCALLS_H
#define SYSCALLS_H

#include <stdint.h>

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

// Waits for a key and returns its character (libc/io.h: KEY_CHAR_...).
// The other processes go on meanwhile. Only the process in the
// foreground gets the keys: one in the background waits until TASKKILL
// ends it.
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
// why then. With "/B" before the path, the application runs in the
// background: the call returns E93_RUN_OK with the exit code 0 once it
// has started.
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

// Graphics, for applications in the foreground only (user/gfx.h). The colors are the 16
// console colors (screen_colors.h); a mode with fewer colors draws the
// nearest one. Coordinates are pixels from the top left corner; what is
// off the screen is not drawn. When an application that has used these
// calls ends, the kernel sets the mode that it found again, which also
// shows the console's text again.

// Writes struct e93_gfx_info of the current mode to EBX
#define E93_SYS_GFX_INFO 13

// Sets the video mode EBX (a VIDMODE number), or with E93_GFX_DEFAULT_MODE
// the default graphics mode of the display. Returns the mode number, or
// E93_SYS_ERROR (then the display has its default text mode).
#define E93_SYS_GFX_SET_MODE 14
#define E93_GFX_DEFAULT_MODE 0xFFFFFFFF

// Fills a rectangle: EBX is x (bits 0-15) and y (bits 16-31), signed;
// ECX the width and the height in the same way, EDX the color
#define E93_SYS_GFX_FILL_RECT 15

// Draws the NUL-terminated UTF-8 text at ECX with the console's font at
// the pixel position in EBX (as in E93_SYS_GFX_FILL_RECT): the foreground
// color in bits 0-7 of EDX, the background in bits 8-15, and with
// E93_GFX_TRANSPARENT the background is not drawn
#define E93_SYS_GFX_TEXT 16
#define E93_GFX_TRANSPARENT 0x10000

// The graphics calls return E93_SYS_ERROR in a text mode
struct e93_gfx_info
{
    int32_t mode;            // The VIDMODE number
    uint16_t width;          // Pixels; 0 in a text mode
    uint16_t height;
    uint8_t graphics;        // 1 in a graphics mode, 0 in a text mode
    uint8_t colors;          // The colors shown apart: 2, 4 or 16 (0 in a text mode)
    uint8_t char_width;      // The cell of E93_SYS_GFX_TEXT in pixels
    uint8_t char_height;
};

#define E93_RUN_OK      0
#define E93_RUN_FAILED  1   // It could not be loaded
#define E93_RUN_STOPPED 2   // It was stopped after an exception

// The result of an unknown call, of a call that the program may not make,
// and of a call with an address outside the program's segments
#define E93_SYS_ERROR 0xFFFFFFFF

#endif
