/* DESCRIPTION: E93 Mouse Packet Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef MOUSE_DECODE_H
#define MOUSE_DECODE_H

#include <stdint.h>

// The packets of the mice, without hardware access (tested on the host):
// the PS/2 mouse (drivers/mouse.c) and the Microsoft serial mouse, whose
// driver E93 does not have (the serial ports are the serial console's).

// The buttons, as in E93_MOUSE_ of user/syscalls.h
#define MOUSE_BUTTON_LEFT   0x01
#define MOUSE_BUTTON_RIGHT  0x02
#define MOUSE_BUTTON_MIDDLE 0x04

// A movement in screen directions (y grows downward) and the buttons held
struct mouse_packet
{
    int16_t dx;
    int16_t dy;
    uint8_t buttons;
};

// Collects the bytes of a packet
struct mouse_decoder
{
    uint8_t bytes[3];
    uint8_t count;
};

void mouse_decoder_reset(struct mouse_decoder * decoder);

// A byte of a PS/2 mouse (3-byte packets). Returns 1 when it ends a packet,
// which is written to packet. A first byte without its always-set bit 3 is
// dropped, so that a lost byte does not shift the packets after it; a
// packet whose counter overflowed keeps its buttons but does not move.
uint8_t mouse_ps2_byte(struct mouse_decoder * decoder, uint8_t byte, struct mouse_packet * packet);

// A byte of a Microsoft serial mouse (1200 baud, 7 data bits, 3-byte
// packets). The first byte of a packet has bit 6 set and starts a new
// packet; bytes without it before a first one are dropped.
uint8_t mouse_serial_byte(struct mouse_decoder * decoder, uint8_t byte, struct mouse_packet * packet);

// Where the pointer is and the buttons held
struct mouse_position
{
    int32_t x;
    int32_t y;
    uint8_t buttons;
};

// Moves the pointer by the packet and keeps it in 0..width-1 and
// 0..height-1 (at 0, 0 without an area). Returns 1 if the position or the
// buttons changed.
uint8_t mouse_apply(struct mouse_position * position, const struct mouse_packet * packet, int32_t width,
                    int32_t height);

#endif
