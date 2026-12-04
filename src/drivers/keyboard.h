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
// Left Ctrl; after EXTENDED_PREFIX, right Ctrl
#define CTRL 0x1D
#define LEFT_SHIFT 0x2A
#define RIGHT_SHIFT 0x36
#define CAPS_LOCK 0x3A
#define NUM_LOCK 0x45
#define EXTENDED_PREFIX 0xE0
// Pause sends E1 1D 45 E1 9D C5: two bytes follow each E1
#define PAUSE_PREFIX 0xE1

// The keypad keys from 7 to the decimal point (0x47 to 0x53), and *
#define KEYPAD_FIRST 0x47
#define KEYPAD_LAST 0x53
#define KEYPAD_MULTIPLY 0x37

// Scancodes that follow EXTENDED_PREFIX; without it, the same ones are
// the keypad keys 8, 2, 4, 6, 0 and the decimal point
#define ARROW_UP 0x48
#define ARROW_DOWN 0x50
#define ARROW_LEFT 0x4B
#define ARROW_RIGHT 0x4D
#define INSERT 0x52
#define DELETE 0x53
// Keypad / after EXTENDED_PREFIX
#define KEYPAD_DIVIDE 0x35
// The bit of a key's scancode when it is let go
#define KEY_RELEASED 0x80
// The C key, for Ctrl+C
#define KEY_C 0x2E

// What the keyboard answers to a command
#define KEYBOARD_ACK 0xFA
#define KEYBOARD_RESEND 0xFE

#define SCANCODE_MAX 57

// Characters produced by special keys
#define KEY_CHAR_ENTER '\n'
#define KEY_CHAR_BACKSPACE '\b'
// Ctrl+C, which also sets the break flag (keyboard_take_break())
#define KEY_CHAR_BREAK '\x03'
// Control characters that no other key produces
#define KEY_CHAR_UP '\x11'
#define KEY_CHAR_DOWN '\x12'
#define KEY_CHAR_LEFT '\x13'
#define KEY_CHAR_RIGHT '\x14'
#define KEY_CHAR_INSERT '\x15'
#define KEY_CHAR_DELETE '\x16'

// Size of the character ring buffer (must be a power of two)
#define KEYBOARD_BUFFER_SIZE 128

void keydown_handler(uint8_t scancode);
void keyup_handler(uint8_t scancode);

// Returns the next buffered character, or 0 if the buffer is empty
char keyboard_get_char(void);

// Whether a Ctrl key (left or right) is held down
uint8_t keyboard_ctrl_pressed(void);

// Returns 1 if Ctrl+C was pressed since the last call, or 0, and clears
// the flag
uint8_t keyboard_take_break(void);

// Starts the keyboard. Num Lock and Caps Lock start as the BIOS left them,
// and the keyboard LEDs show them.
void init_keyboard(void);

#endif
