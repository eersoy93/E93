/* DESCRIPTION: E93 Keyboard Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdint.h>

// Scancodes (set 1)
#define BACKSPACE 0x0E
#define ENTER 0x1C
#define LEFT_SHIFT 0x2A
#define RIGHT_SHIFT 0x36
#define CAPS_LOCK 0x3A
#define EXTENDED_PREFIX 0xE0

// Scancodes that follow EXTENDED_PREFIX
#define ARROW_UP 0x48
#define ARROW_DOWN 0x50
#define ARROW_LEFT 0x4B
#define ARROW_RIGHT 0x4D

#define SCANCODE_MAX 57

// Characters produced by special keys
#define KEY_CHAR_ENTER '\n'
#define KEY_CHAR_BACKSPACE '\b'
// Control characters that no other key produces
#define KEY_CHAR_UP '\x11'
#define KEY_CHAR_DOWN '\x12'
#define KEY_CHAR_LEFT '\x13'
#define KEY_CHAR_RIGHT '\x14'

// Size of the character ring buffer (must be a power of two)
#define KEYBOARD_BUFFER_SIZE 128

void keydown_handler(uint8_t scancode);
void keyup_handler(uint8_t scancode);

// Returns the next buffered character, or 0 if the buffer is empty
char keyboard_get_char(void);

void init_keyboard(void);

#endif
