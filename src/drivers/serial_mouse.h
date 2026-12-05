/* DESCRIPTION: E93 Serial Mouse Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SERIAL_MOUSE_H
#define SERIAL_MOUSE_H

#include <stdint.h>

#include "../libc/boolean.h"
#include "mouse_decode.h"

// The serial mice, on a port of serial.c that is not the serial
// console's, at 1200 baud: the Microsoft mouse and the mice that work
// like it (7 data bits; Logitech's with three buttons and wheel mice too),
// which say 'M'
// when DTR and RTS turn them on, and the Mouse Systems mouse (8 data
// bits), which says nothing and is started only by mouse=comN,mousesystems.
// Their packets are decoded by mouse_decode.c and given to mouse.c.
// The functions wait with the timer, so the interrupts must be on.

// Turns the mouse of each free port off and on, the lowest port first,
// and starts the first one that says 'M'. Returns its MOUSE_SERIAL_ kind,
// or MOUSE_SERIAL_NONE; the ports without a mouse are as they were.
uint8_t serial_mouse_find(void);

// Starts a mouse of the protocol (MOUSE_PROTOCOL_) on the port with the
// index, whether it says 'M' or not. Returns FALSE if the port is not
// there or is the console's; otherwise *kind is what the mouse said.
boolean serial_mouse_start(uint8_t index, uint8_t protocol, uint8_t * kind);

// The port that serial.c has open gives its bytes to the decoder of the
// protocol from here on (bus_mouse.c: the Mouse Systems bus mouse is a
// serial one on a UART of its own). wheel: a Microsoft mouse said 'MZ'.
void serial_mouse_listen(uint8_t protocol, boolean wheel);

// Called by the timer interrupt: a Logitech mouse that has gone quiet has
// let its middle button go
void serial_mouse_tick(void);

// What the mice need at the UART: 1200 baud, and for the Mouse Systems
// protocol 8 data bits, no parity and 1 stop bit
#define SERIAL_MOUSE_BAUD      1200
#define SERIAL_MOUSE_LINE_8N1  0x03

#endif
