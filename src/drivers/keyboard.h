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
// the keypad keys 7, 8, 9, 4, 6, 1, 2, 3, 0 and the decimal point
#define HOME 0x47
#define PAGE_UP 0x49
#define END 0x4F
#define PAGE_DOWN 0x51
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
#define ESCAPE 0x01
// F1 to F4 (0x3B to 0x3E); the other function keys give no character
#define F1_KEY 0x3B
#define F4_KEY 0x3E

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
#define KEY_CHAR_HOME '\x17'
#define KEY_CHAR_END '\x18'
#define KEY_CHAR_PAGE_UP '\x19'
#define KEY_CHAR_PAGE_DOWN '\x1A'
#define KEY_CHAR_ESCAPE '\x1B'
// F1 to F4, one after another
#define KEY_CHAR_F1 '\x1C'
#define KEY_CHAR_F2 '\x1D'
#define KEY_CHAR_F3 '\x1E'
#define KEY_CHAR_F4 '\x1F'

// Size of the character ring buffer (must be a power of two)
#define KEYBOARD_BUFFER_SIZE 128

void keydown_handler(uint8_t scancode);
void keyup_handler(uint8_t scancode);

// Puts a key character into the buffer, as if it was typed (the serial
// console's keys); KEY_CHAR_BREAK also sets the break flag. Called with
// the interrupts off (from an IRQ handler).
void keyboard_put_char(char character);

// Returns the next buffered character, or 0 if the buffer is empty
char keyboard_get_char(void);

// Returns 1 if a character is buffered, without taking it
uint8_t keyboard_has_char(void);

// Whether a Ctrl key (left or right) is held down
uint8_t keyboard_ctrl_pressed(void);

// Returns 1 if Ctrl+C was pressed since the last call, or 0, and clears
// the flag
uint8_t keyboard_take_break(void);

// Starts the keyboard. Num Lock and Caps Lock start as the BIOS left them,
// and the keyboard LEDs show them.
void init_keyboard(void);

#endif
