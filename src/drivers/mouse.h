/* DESCRIPTION: E93 PS/2 Mouse Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef MOUSE_H
#define MOUSE_H

#include <stdint.h>

#include "../libc/boolean.h"

// The PS/2 mouse on the auxiliary port of the keyboard controller (8042),
// through IRQ 12. Its packets are decoded by mouse_decode.c; the pointer
// stays in the area that mouse_set_limits() gives (the application's
// graphics mode).

// The state that E93_SYS_MOUSE gives: the pointer, the buttons held
// (MOUSE_BUTTON_ of mouse_decode.h) and a counter that grows at each change
struct mouse_state
{
    int32_t x;
    int32_t y;
    uint8_t buttons;
    uint32_t sequence;
};

// Starts the mouse if the BIOS equipment word reports one: with the
// interrupts off, before init_keyboard()
void mouse_init(void);

// Whether a mouse was started
boolean mouse_present(void);

// The pointer moves in 0..width-1, 0..height-1 and is put at the center;
// with a width or a height of 0 (a text mode), it stays at 0, 0
void mouse_set_limits(int32_t width, int32_t height);

void mouse_get_state(struct mouse_state * state);

// A byte that the keyboard's interrupt found to be the mouse's (bit 5 of
// the controller's status)
void mouse_take_byte(uint8_t byte);

#endif
