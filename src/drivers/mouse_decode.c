/* DESCRIPTION: E93 Mouse Packet Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "mouse_decode.h"

// The first byte of a PS/2 packet: the buttons in bits 0-2, bit 3 always
// set, the sign bits of the X and Y movements (the ninth bits) and their
// overflow bits
#define PS2_BUTTONS     0x07
#define PS2_ALWAYS_SET  0x08
#define PS2_X_SIGN      0x10
#define PS2_Y_SIGN      0x20
#define PS2_X_OVERFLOW  0x40
#define PS2_Y_OVERFLOW  0x80

// The first byte of a Microsoft serial packet: bit 6 marks it, bits 5 and
// 4 are the left and the right buttons, bits 3-2 the top two bits of the Y
// movement and bits 1-0 those of the X movement; the other two bytes have
// the low 6 bits
#define SERIAL_FIRST    0x40
#define SERIAL_LEFT     0x20
#define SERIAL_RIGHT    0x10
#define SERIAL_LOW_BITS 0x3F

void mouse_decoder_reset(struct mouse_decoder * decoder)
{
    decoder->count = 0;
}

uint8_t mouse_ps2_byte(struct mouse_decoder * decoder, uint8_t byte, struct mouse_packet * packet)
{
    if (decoder->count == 0 && (byte & PS2_ALWAYS_SET) == 0)
    {
        return 0;
    }

    decoder->bytes[decoder->count++] = byte;

    if (decoder->count < 3)
    {
        return 0;
    }

    decoder->count = 0;

    uint8_t first = decoder->bytes[0];

    packet->buttons = first & PS2_BUTTONS;

    if (first & (PS2_X_OVERFLOW | PS2_Y_OVERFLOW))
    {
        packet->dx = 0;
        packet->dy = 0;
        return 1;
    }

    // Nine-bit two's complement numbers; the mouse counts Y upward
    int16_t dx = (int16_t) decoder->bytes[1] - ((first & PS2_X_SIGN) ? 0x100 : 0);
    int16_t dy = (int16_t) decoder->bytes[2] - ((first & PS2_Y_SIGN) ? 0x100 : 0);

    packet->dx = dx;
    packet->dy = (int16_t) -dy;
    return 1;
}

uint8_t mouse_serial_byte(struct mouse_decoder * decoder, uint8_t byte, struct mouse_packet * packet)
{
    if (byte & SERIAL_FIRST)
    {
        decoder->count = 0;
    }
    else if (decoder->count == 0)
    {
        return 0;
    }

    decoder->bytes[decoder->count++] = byte;

    if (decoder->count < 3)
    {
        return 0;
    }

    decoder->count = 0;

    uint8_t first = decoder->bytes[0];

    packet->buttons = (uint8_t) (((first & SERIAL_LEFT) ? MOUSE_BUTTON_LEFT : 0) |
                                 ((first & SERIAL_RIGHT) ? MOUSE_BUTTON_RIGHT : 0));
    // Eight-bit two's complement numbers; Y counts downward already
    packet->dx = (int8_t) (((first & 0x03) << 6) | (decoder->bytes[1] & SERIAL_LOW_BITS));
    packet->dy = (int8_t) (((first & 0x0C) << 4) | (decoder->bytes[2] & SERIAL_LOW_BITS));
    return 1;
}

static int32_t keep_between(int32_t value, int32_t limit)
{
    if (value < 0 || limit <= 0)
    {
        return 0;
    }

    return (value >= limit) ? limit - 1 : value;
}

uint8_t mouse_apply(struct mouse_position * position, const struct mouse_packet * packet, int32_t width,
                    int32_t height)
{
    int32_t x = keep_between(position->x + packet->dx, width);
    int32_t y = keep_between(position->y + packet->dy, height);
    uint8_t changed = (x != position->x || y != position->y || packet->buttons != position->buttons);

    position->x = x;
    position->y = y;
    position->buttons = packet->buttons;
    return changed;
}
