/* DESCRIPTION: E93 Keyboard Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2024 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdint.h>

#define BACKSPACE 0x0E
#define ENTER 0x1C

#define SCANCODE_MAX 57

extern volatile uint8_t current_scancode;

enum current_modes
{
    KEYDOWN = 0,
    KEYUP = 1
};

extern volatile enum current_modes current_mode;

extern const char * scancode_name[];
extern const char scancode_ascii[];

void keydown_handler(uint8_t scancode);
void keyup_handler(uint8_t scancode);

void init_keyboard(void);

#endif

