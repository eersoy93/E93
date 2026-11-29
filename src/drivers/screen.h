/* DESCRIPTION: E93 Screen Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SCREEN_H
#define SCREEN_H

#include "screen_colors.h"

#include <stdint.h>

// Video Constants Definitions

#define VIDEO_ADDRESS (char *) 0xb8000
#define VIDEO_TYPE_ADDRESS (char *) 0x410

// The screen size before the first screen_set_mode() call (BIOS text mode)
#define BOOT_ROWS 25
#define BOOT_COLS 80

// Screen I/O Ports Definitions

#define PORT_SCREEN_CTRL 0x3d4
#define PORT_SCREEN_DATA 0x3d5

// Public Kernel API Declarations

void clear_screen(void);

void disable_cursor(void);
void enable_cursor(uint8_t cursor_start, uint8_t cursor_end);

uint8_t get_video_colored_type(void);

void printl_color(char * message, char color);
void printl_at_color(char * message, int col, int row, char color);

void printl_backspace(void);

// Moves the cursor by a number of cells, back if negative, along the rows
// and without changing the text. It stays on the screen.
void screen_move_cursor(int cells);

void set_cursor_column_and_row(int col, int row);

// Changes the VGA mode (see vga.h) and keeps the text on the screen: the
// lines up to the cursor are kept, the oldest ones are dropped if the new
// mode has fewer rows. Returns 0 if there is no such mode.
uint8_t screen_set_mode(uint8_t mode_index);

// Returns the current VGA mode, or -1 before the first screen_set_mode() call
int screen_get_mode(void);

// The size of the text console of the current mode
int screen_get_cols(void);
int screen_get_rows(void);

#endif
