/* DESCRIPTION: E93 Mouse Packet Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef MOUSE_DECODE_H
#define MOUSE_DECODE_H

#include <stdint.h>

// The packets of the mice, without hardware access: the PS/2 mouse
// (drivers/mouse.c), the serial mice (serial_mouse.c) and the bus mice
// (bus_mouse.c), with the mouse= parameter of the command line.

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
    uint8_t bytes[5];
    uint8_t count;
    uint8_t buttons;    // The buttons of the last serial packet
    uint8_t whole;      // A Microsoft packet has ended: a fourth byte may follow
    uint8_t wheel;      // The mouse said 'MZ': its fourth byte is a wheel mouse's
    uint8_t held;       // A fourth byte with bit 5 came: it tells a held button
};

void mouse_decoder_reset(struct mouse_decoder * decoder);

// A byte of a PS/2 mouse (3-byte packets). Returns 1 when it ends a packet,
// which is written to packet. A first byte without its always-set bit 3 is
// dropped, so that a lost byte does not shift the packets after it; a
// packet whose counter overflowed keeps its buttons but does not move.
uint8_t mouse_ps2_byte(struct mouse_decoder * decoder, uint8_t byte, struct mouse_packet * packet);

// A byte of a Microsoft serial mouse (1200 baud, 7 data bits, 3-byte
// packets). The first byte of a packet has bit 6 set and starts a new
// packet; bytes without it before a first one are dropped. A mouse with
// three buttons sends a fourth byte without bit 6 after some packets, for
// its middle button:
// - Logitech's sends 20h after each packet while the button is held, and
//   some send 00h when it is let go; others send nothing then, so
//   mouse_serial_idle() lets it go.
// - Others send 00h after the packet in which the button changed.
// - A wheel mouse (decoder->wheel) sends one after each packet, with the
//   button in bit 4.
uint8_t mouse_serial_byte(struct mouse_decoder * decoder, uint8_t byte, struct mouse_packet * packet);

// The mouse has sent nothing for some time. Returns 1 with a packet that
// lets the middle button go if a whole packet came without the fourth
// byte of a mouse that sends it while the button is held.
uint8_t mouse_serial_idle(struct mouse_decoder * decoder, struct mouse_packet * packet);

// A byte of a Mouse Systems serial mouse (1200 baud, 8 data bits, 5-byte
// packets). The first byte is 10000LMR, with a 0 for a button that is
// held; the other four are two movements of X and Y, which are added.
// Bytes that cannot be a first one are dropped before a packet.
uint8_t mouse_systems_byte(struct mouse_decoder * decoder, uint8_t byte, struct mouse_packet * packet);

// What a serial mouse sent when its power (DTR and RTS) came on
#define MOUSE_SERIAL_NONE       0   // No 'M': not a Microsoft compatible mouse
#define MOUSE_SERIAL_MICROSOFT  1   // 'M': two buttons
#define MOUSE_SERIAL_LOGITECH   2   // 'M3': three buttons
#define MOUSE_SERIAL_WHEEL      3   // 'MZ': three buttons and a wheel

uint8_t mouse_serial_identify(const uint8_t * bytes, uint8_t count);

// The protocols of the mouse= parameter
#define MOUSE_PROTOCOL_MICROSOFT      0   // Also Logitech's, with the fourth byte
#define MOUSE_PROTOCOL_MOUSE_SYSTEMS  1

// Reads the value of mouse= (comN, or comN with ,microsoft ,logitech or
// ,mousesystems; in any case; the end is a space or the end of the text):
// the port 1-4 and the protocol, Microsoft's without one. Returns 0 if
// the text is not such a value.
uint8_t mouse_parse_parameter(const char * text, uint8_t * port, uint8_t * protocol);

// The movement and the buttons of a Logitech bus mouse adapter (also of
// the Microsoft and Mouse Systems bus mice that work like it), from the
// four nibbles of its data port: the low and the high ones of X and of Y.
// Bits 7-5 of the last one are the left, middle and right buttons, 0 when
// held.
void mouse_bus_logitech(uint8_t x_low, uint8_t x_high, uint8_t y_low, uint8_t y_high,
                        struct mouse_packet * packet);

// The movement and the buttons of a Microsoft InPort mouse, from its
// status, X and Y registers: bits 2-0 of the status are the left, middle
// and right buttons, 1 when held.
void mouse_bus_inport(uint8_t status, uint8_t x, uint8_t y, struct mouse_packet * packet);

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
