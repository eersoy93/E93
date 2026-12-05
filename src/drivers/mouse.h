/* DESCRIPTION: E93 Mouse Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef MOUSE_H
#define MOUSE_H

#include <stdint.h>

#include "../libc/boolean.h"

#include "mouse_decode.h"

// The mouse: the PS/2 mouse on the auxiliary port of the keyboard
// controller (8042), through IRQ 12, which this file drives itself, or
// else a bus mouse (bus_mouse.c) or a serial mouse (serial_mouse.c).
// E93 uses one mouse, the first that it finds in that order; mouse=comN
// or mouse=comN,protocol on the command line names a serial mouse
// instead (the only way for a Mouse Systems one, which cannot be found).
// The packets are decoded by mouse_decode.c; the pointer stays in the
// area that mouse_set_limits() gives (the application's graphics mode).

// The mice of mouse_kind()
#define MOUSE_KIND_NONE             0
#define MOUSE_KIND_PS2              1
#define MOUSE_KIND_BUS_LOGITECH     2   // Also the first Microsoft bus mouse
#define MOUSE_KIND_BUS_INPORT       3
#define MOUSE_KIND_BUS_SYSTEMS      4   // A UART of its own, not a serial port
#define MOUSE_KIND_SERIAL_MICROSOFT 5
#define MOUSE_KIND_SERIAL_LOGITECH  6
#define MOUSE_KIND_SERIAL_SYSTEMS   7

// The state that E93_SYS_MOUSE gives: the pointer, the buttons held
// (MOUSE_BUTTON_ of mouse_decode.h) and a counter that grows at each change
struct mouse_state
{
    int32_t x;
    int32_t y;
    uint8_t buttons;
    uint32_t sequence;
};

// The value of mouse= on the command line, before mouse_init(). Returns
// FALSE (and changes nothing) if it is not comN or comN,protocol.
boolean mouse_set_parameter(const char * value);

// Starts the PS/2 mouse if the BIOS equipment word reports one: with the
// interrupts off, before init_keyboard(). Not with mouse=.
void mouse_init(void);

// Without a PS/2 mouse, looks for a bus mouse and then for a serial one,
// or starts the serial mouse of mouse=. It waits with the timer: call it
// with the interrupts on, after serial_init().
void mouse_init_ports(void);

// Whether a mouse was started, which one (MOUSE_KIND_), and its name
// with its port, such as "Microsoft serial mouse on COM1"
boolean mouse_present(void);
uint8_t mouse_kind(void);
const char * mouse_name(void);

// A movement and the buttons from the bus or the serial mouse driver,
// with the interrupts off
void mouse_report(const struct mouse_packet * packet);

// Called by the timer interrupt, for the mice that need the time: a bus
// mouse without an IRQ is read then
void mouse_tick(void);

// The pointer moves in 0..width-1, 0..height-1 and is put at the center;
// with a width or a height of 0 (a text mode), it stays at 0, 0
void mouse_set_limits(int32_t width, int32_t height);

void mouse_get_state(struct mouse_state * state);

// A byte that the keyboard's interrupt found to be the mouse's (bit 5 of
// the controller's status)
void mouse_take_byte(uint8_t byte);

#endif
