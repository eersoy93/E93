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

// Waits for a key and returns its character: a printable character, Tab,
// or one of E93_KEY_ below (drivers/keyboard.h: KEY_CHAR_...). The other
// processes go on meanwhile. Only the process in the foreground gets the
// keys: one in the background waits until TASKKILL ends it.
#define E93_SYS_READ_CHAR 2

// The keys that are not characters, and Ctrl+C
#define E93_KEY_BREAK     0x03
#define E93_KEY_BACKSPACE 0x08
#define E93_KEY_TAB       0x09
#define E93_KEY_ENTER     0x0A
#define E93_KEY_UP        0x11
#define E93_KEY_DOWN      0x12
#define E93_KEY_LEFT      0x13
#define E93_KEY_RIGHT     0x14
#define E93_KEY_INSERT    0x15
#define E93_KEY_DELETE    0x16
#define E93_KEY_HOME      0x17
#define E93_KEY_END       0x18
#define E93_KEY_PAGE_UP   0x19
#define E93_KEY_PAGE_DOWN 0x1A
#define E93_KEY_ESCAPE    0x1B
#define E93_KEY_F1        0x1C
#define E93_KEY_F2        0x1D
#define E93_KEY_F3        0x1E
#define E93_KEY_F4        0x1F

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

// The files, for every program (the shells and the applications, in the
// background too). Paths are NUL-terminated, as the user types them: "X:"
// chooses a drive, and a path without it is on the current drive, from
// its current directory unless it starts with '\' or '/'. A file is used
// through a handle (1, 2, ...) that only the program that opened it can
// use; a program has at most E93_FILE_HANDLES_PER_PROCESS open, and the
// kernel closes them when it ends. A file that is open cannot be deleted,
// renamed or overwritten (DEL, MOVE and COPY of the shell say so too).
//
// The results are a number (a handle, a count, a position) or an error:
// e93_is_error() of user/e93.h. E93_SYS_ERROR is the error of an address
// outside the program's memory, and E93_FILE_ERROR(code) the others. The
// calls print nothing.

// Opens the file or the directory of the path at EBX with the E93_OPEN_
// flags in ECX, and returns its handle. Many handles may read a file at
// the same time, or one may write it: an open that does not fit with the
// others is E93_FILE_ERROR_BUSY. A directory can only be opened for
// reading (for E93_SYS_FILE_READ_DIR). Writing needs a writable drive
// (E93_FILE_ERROR_READ_ONLY on a CD) and a file without the read-only
// attribute (E93_FILE_ERROR_ACCESS_DENIED).
#define E93_SYS_FILE_OPEN 17
#define E93_OPEN_READ     0x01   // Read from the position, which starts at 0
#define E93_OPEN_WRITE    0x02   // Write: the bytes are always added at the end of the file
#define E93_OPEN_CREATE   0x04   // Make the file if it is not there (opens it for writing)
#define E93_OPEN_TRUNCATE 0x08   // Make an existing file empty (opens it for writing)
#define E93_OPEN_NEW      0x10   // Make the file, E93_FILE_ERROR_EXISTS if it is there (opens it for writing)

// Reads up to EDX bytes of the file of handle EBX from its position to
// ECX, and returns the number read: 0 at the end of the file
#define E93_SYS_FILE_READ 18

// Adds EDX bytes from ECX at the end of the file of handle EBX, and
// returns the number written
#define E93_SYS_FILE_WRITE 19

// Closes the handle EBX; returns 0
#define E93_SYS_FILE_CLOSE 20

// Moves the read position of the file of handle EBX by ECX (signed) bytes
// from EDX: E93_SEEK_SET, _CUR or _END, and returns the new position. A
// position after the end is the end.
#define E93_SYS_FILE_SEEK 21
#define E93_SEEK_SET 0
#define E93_SEEK_CUR 1
#define E93_SEEK_END 2

// Writes the next entry of the directory of handle EBX to the struct
// e93_dir_entry at ECX and returns 1, or returns 0 after the last one.
// "." and ".." are left out.
#define E93_SYS_FILE_READ_DIR 22

// Writes the entry of the path at EBX to the struct e93_dir_entry at ECX;
// returns 0
#define E93_SYS_FILE_STAT 23

// Delete the file, make or remove the directory (which must be empty) of
// the path at EBX; return 0
#define E93_SYS_FILE_DELETE 24
#define E93_SYS_FILE_MKDIR  25
#define E93_SYS_FILE_RMDIR  26

// Renames or moves the file or the directory of the path at EBX to the
// path at ECX, on the same drive; returns 0
#define E93_SYS_FILE_RENAME 27

#define E93_FILE_HANDLES_PER_PROCESS 8

// Names are UTF-8
#define E93_NAME_SIZE       768
#define E93_SHORT_NAME_SIZE 40

struct e93_dir_entry
{
    char name[E93_NAME_SIZE];               // The long name, or the short name; "" for a root directory
    char short_name[E93_SHORT_NAME_SIZE];   // FAT: the 8.3 name, "README.TXT"; "" for the others
    uint32_t size_low;                      // The size in bytes (0 for most directories)
    uint32_t size_high;
    uint8_t attributes;                     // E93_ATTRIBUTE_
    uint8_t is_directory;
    uint16_t year;                          // When it was written; 0 if it has no time
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    uint8_t reserved[3];
};

// The attributes of FAT, which exFAT and FATX have too
#define E93_ATTRIBUTE_READ_ONLY 0x01
#define E93_ATTRIBUTE_HIDDEN    0x02
#define E93_ATTRIBUTE_SYSTEM    0x04
#define E93_ATTRIBUTE_DIRECTORY 0x10
#define E93_ATTRIBUTE_ARCHIVE   0x20

// The errors of the file calls: the result codes of the kernel's file
// systems (fs/vfs.h), and
// those of the handles
#define E93_FILE_ERROR_BASE 0xFFFFFF00
#define E93_FILE_ERROR(code) (E93_FILE_ERROR_BASE | (uint32_t) (code))

#define E93_FILE_ERROR_NOT_FOUND       E93_FILE_ERROR(2)
#define E93_FILE_ERROR_NOT_DIRECTORY   E93_FILE_ERROR(3)
#define E93_FILE_ERROR_IS_DIRECTORY    E93_FILE_ERROR(4)
#define E93_FILE_ERROR_NOT_EMPTY       E93_FILE_ERROR(5)
#define E93_FILE_ERROR_EXISTS          E93_FILE_ERROR(6)
#define E93_FILE_ERROR_INVALID_NAME    E93_FILE_ERROR(7)
#define E93_FILE_ERROR_READ_ONLY       E93_FILE_ERROR(8)    // The drive cannot be written
#define E93_FILE_ERROR_DISK_FULL       E93_FILE_ERROR(9)
#define E93_FILE_ERROR_ROOT_FULL       E93_FILE_ERROR(10)
#define E93_FILE_ERROR_DIRECTORY_FULL  E93_FILE_ERROR(11)
#define E93_FILE_ERROR_IO              E93_FILE_ERROR(12)
#define E93_FILE_ERROR_NO_MEDIUM       E93_FILE_ERROR(13)
#define E93_FILE_ERROR_MEDIA_CHANGED   E93_FILE_ERROR(14)   // The disk was changed while the file was open
#define E93_FILE_ERROR_CORRUPT         E93_FILE_ERROR(15)
#define E93_FILE_ERROR_UNSUPPORTED     E93_FILE_ERROR(16)
#define E93_FILE_ERROR_INVALID_DRIVE   E93_FILE_ERROR(17)
#define E93_FILE_ERROR_NO_FILE_SYSTEM  E93_FILE_ERROR(18)
#define E93_FILE_ERROR_PATH_TOO_LONG   E93_FILE_ERROR(19)
#define E93_FILE_ERROR_IS_ROOT         E93_FILE_ERROR(20)
#define E93_FILE_ERROR_IS_CURRENT      E93_FILE_ERROR(21)
#define E93_FILE_ERROR_NO_DRIVE        E93_FILE_ERROR(22)
#define E93_FILE_ERROR_ACCESS_DENIED   E93_FILE_ERROR(23)   // A read-only file
#define E93_FILE_ERROR_INTO_ITSELF     E93_FILE_ERROR(24)
#define E93_FILE_ERROR_TOO_LARGE       E93_FILE_ERROR(25)
#define E93_FILE_ERROR_SAME_FILE       E93_FILE_ERROR(26)
#define E93_FILE_ERROR_OTHER_DRIVE     E93_FILE_ERROR(27)
#define E93_FILE_ERROR_IN_USE          E93_FILE_ERROR(28)   // Delete, rename or remove what is open
#define E93_FILE_ERROR_BAD_POSITION    E93_FILE_ERROR(29)   // Seek before the start
#define E93_FILE_ERROR_BAD_HANDLE      E93_FILE_ERROR(0xF0) // Not a handle of this program
#define E93_FILE_ERROR_TOO_MANY_OPEN   E93_FILE_ERROR(0xF1) // E93_FILE_HANDLES_PER_PROCESS, or all of the kernel's
#define E93_FILE_ERROR_WRONG_MODE      E93_FILE_ERROR(0xF2) // Not opened for this, or wrong E93_OPEN_ flags
#define E93_FILE_ERROR_BUSY            E93_FILE_ERROR(0xF3) // Another handle has the file open

// The text screen of a full-screen application in the foreground (not
// of the shells, nor of those in the background); E93_SYS_ERROR otherwise.
//
// Puts the bytes at ECX on the screen from the column in bits 0-15 of EBX
// and the row in bits 16-31: their number is in bits 0-15 of EDX, the
// color attribute in bits 16-23. Each byte is one cell, a character of
// Latin-1 (ISO 8859-1, the first 256 of Unicode), not UTF-8. What is past
// the end of the row is not shown; the cursor does not move and the
// screen does not scroll. Returns the number of cells written.
#define E93_SYS_PUT_TEXT 28

// Puts the cursor at the column EBX and the row ECX (from 0), which are
// kept on the screen
#define E93_SYS_SET_CURSOR_POS 29

// For every program: writes the text that came after the application's
// path on the line that started it (RUN, or its name typed as a command),
// without the blanks around it, NUL-terminated to the ECX bytes at EBX ("" for
// a shell). Returns its length, which is ECX or more when it does not fit:
// then the part that fits is written. RUN refuses a text of
// E93_ARGUMENTS_SIZE characters or more.
#define E93_SYS_ARGUMENTS 30
#define E93_ARGUMENTS_SIZE 128

// Returns 1 if Ctrl+C was pressed since the last call, or 0, and clears
// it. Only the process in the foreground gets it (0 in the background).
// Ctrl+C also gives the key KEY_CHAR_BREAK (03h) to E93_SYS_READ_CHAR.
#define E93_SYS_CHECK_BREAK 31

// The mouse, for applications in the foreground in a graphics mode (as
// the graphics calls): writes the pointer's position on the screen (from
// 0, 0 to the width and the height less one; it starts at the center of
// each mode that the application sets), the buttons held and the counter
// of the changes to the struct e93_mouse at EBX, and returns the
// E93_MOUSE_EVENT_ bits: MOUSE if the counter differs from the sequence
// that the struct had before the call, KEY if a key waits for
// E93_SYS_READ_CHAR. With E93_MOUSE_WAIT in ECX, the call first waits
// until one of them is so, while the other processes go on.
// Returns E93_SYS_ERROR without a mouse (a PS/2, bus or serial one) and
// in a text mode; a call with E93_MOUSE_WAIT waits for a key then, and
// returns E93_MOUSE_EVENT_KEY without writing the struct.
#define E93_SYS_MOUSE 32
#define E93_MOUSE_WAIT 0x01

#define E93_MOUSE_EVENT_MOUSE 0x01
#define E93_MOUSE_EVENT_KEY   0x02

#define E93_MOUSE_LEFT   0x01
#define E93_MOUSE_RIGHT  0x02
#define E93_MOUSE_MIDDLE 0x04

struct e93_mouse
{
    int16_t x;
    int16_t y;
    uint8_t buttons;         // E93_MOUSE_LEFT, _RIGHT and _MIDDLE
    uint8_t reserved;
    uint16_t reserved2;
    uint32_t sequence;       // Grows at each change of the position or the buttons
};

// Keeps what the application draws from now on with E93_SYS_GFX_FILL_RECT
// and E93_SYS_GFX_TEXT within a rectangle: EBX is its x and y, ECX its
// width and height, as in E93_SYS_GFX_FILL_RECT. With a width or a height
// of 0 the whole screen is drawn on again, as after E93_SYS_GFX_SET_MODE.
// For applications in the foreground, as the other graphics calls;
// E93_SYS_ERROR in a text mode.
#define E93_SYS_GFX_CLIP 33

// Writes the date and the time of the real-time clock (the time that the
// BIOS keeps, usually local time) to the struct e93_time at EBX; returns
// 0, or E93_SYS_ERROR if the clock does not give a valid date
#define E93_SYS_TIME 34

struct e93_time
{
    uint16_t year;     // 1980-2079
    uint8_t month;     // 1-12
    uint8_t day;       // 1-31
    uint8_t hour;      // 0-23
    uint8_t minute;
    uint8_t second;
    uint8_t reserved;
};

// Returns the timer ticks since the process started, E93_TICKS_PER_SECOND
// a second
#define E93_SYS_CLOCK 35
#define E93_TICKS_PER_SECOND 50

#define E93_RUN_OK      0
#define E93_RUN_FAILED  1   // It could not be loaded
#define E93_RUN_STOPPED 2   // It was stopped after an exception

// The result of an unknown call, of a call that the program may not make,
// and of a call with an address outside the program's segments
#define E93_SYS_ERROR 0xFFFFFFFF

#endif
