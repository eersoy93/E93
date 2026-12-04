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

// The color text memory; screen.c uses the one of the current mode
#define VIDEO_ADDRESS (char *) 0xb8000
#define VIDEO_TYPE_ADDRESS (char *) 0x410

// The screen size before the first screen_set_mode() call (BIOS text mode)
#define BOOT_ROWS 25
#define BOOT_COLS 80

// Screen I/O Ports Definitions (color; screen.c uses the ports of the mode)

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

// Puts length characters (Unicode code points below 256, one byte each,
// as Latin-1) in the cells of the row from the column, with the color
// attribute. What does not fit in the row is left out; the cursor does
// not move and the screen does not scroll. Returns the number of cells
// written.
int screen_put_text_at(int col, int row, const uint8_t * text, int length, char attribute);

// Changes the video mode (the numbers of display.h) and keeps the text on
// the screen: the lines up to the cursor are kept, the oldest ones are
// dropped if the new mode has fewer rows. Returns 0 if there is no such
// mode, or if the BIOS could not set it; the default mode is set then.
uint8_t screen_set_mode(uint16_t mode_number);

// Sends the screen's text to the serial console again (when it starts,
// and after a mode change); graphics are not sent
void screen_mirror_serial(void);

// Returns the current video mode, or -1 before the first screen_set_mode() call
int screen_get_mode(void);

// The size of the text console of the current mode
int screen_get_cols(void);
int screen_get_rows(void);

#endif
