/* DESCRIPTION: E93 Bus Mouse Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef BUS_MOUSE_H
#define BUS_MOUSE_H

#include <stdint.h>

// The bus mice: a mouse on an adapter card of its own. E93 knows three
// adapters:
// - Logitech's, at 23Ch or 238h (the first Microsoft bus mouse works like
//   it). Its IRQ is not used: the timer interrupt reads the counters
//   (bus_mouse_poll(), 50 times a second).
// - The Microsoft InPort chip, at 23Ch or 238h. It interrupts 30 times a
//   second on an IRQ that a jumper sets, which E93 finds by letting the
//   chip interrupt; if no free line answers, the timer reads it too.
// - The Mouse Systems bus mouse: a UART at 238h or 338h that is not a
//   serial port, with a Mouse Systems serial mouse behind it. Its IRQ is
//   found in the same way, and serial.c and serial_mouse.c drive it.
// The values are decoded by mouse_decode.c and given to mouse.c.

#define BUS_MOUSE_NONE      0
#define BUS_MOUSE_LOGITECH  1
#define BUS_MOUSE_INPORT    2
#define BUS_MOUSE_SYSTEMS   3

// Looks for an adapter and sets it up. Returns its BUS_MOUSE_ kind. It
// waits with the timer: call it with the interrupts on, after
// serial_init().
uint8_t bus_mouse_find(void);

// The base port of the adapter that was found, and its IRQ (0 if the
// timer reads it)
uint16_t bus_mouse_base(void);
uint8_t bus_mouse_irq(void);

// Reads the movement since the last call and the buttons of an adapter
// that the timer reads, and gives them to mouse_report(): with the
// interrupts off
void bus_mouse_poll(void);

#endif
