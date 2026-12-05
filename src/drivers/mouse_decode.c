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

// The fourth byte: bit 5 is the middle button of a Logitech mouse, bit 4
// that of a wheel mouse
#define SERIAL_MIDDLE       0x20
#define SERIAL_WHEEL_MIDDLE 0x10

// The first byte of a Mouse Systems packet: 10000 and the left, middle
// and right buttons, each 0 when it is held
#define SYSTEMS_FIRST_MASK  0xF8
#define SYSTEMS_FIRST       0x80
#define SYSTEMS_LEFT        0x04
#define SYSTEMS_MIDDLE      0x02
#define SYSTEMS_RIGHT       0x01

// The last nibble of a Logitech bus adapter: the buttons, 0 when held
#define BUS_LEFT        0x80
#define BUS_MIDDLE      0x40
#define BUS_RIGHT       0x20

// The status register of the InPort chip: the buttons, 1 when held
#define INPORT_LEFT     0x04
#define INPORT_MIDDLE   0x02
#define INPORT_RIGHT    0x01

void mouse_decoder_reset(struct mouse_decoder * decoder)
{
    decoder->count = 0;
    decoder->buttons = 0;
    decoder->whole = 0;
    decoder->wheel = 0;
    decoder->held = 0;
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
        if (!decoder->whole)
        {
            return 0;
        }

        // The fourth byte: only the middle button changes
        uint8_t middle;

        if (decoder->wheel)
        {
            middle = (byte & SERIAL_WHEEL_MIDDLE) != 0;
        }
        else if (byte & SERIAL_MIDDLE)
        {
            decoder->held = 1;
            middle = 1;
        }
        else
        {
            // Let go, or the other state for a mouse that tells changes
            middle = !decoder->held && !(decoder->buttons & MOUSE_BUTTON_MIDDLE);
        }

        decoder->whole = 0;
        decoder->buttons = (uint8_t) ((decoder->buttons & ~MOUSE_BUTTON_MIDDLE) |
                                      (middle ? MOUSE_BUTTON_MIDDLE : 0));
        packet->buttons = decoder->buttons;
        packet->dx = 0;
        packet->dy = 0;
        return 1;
    }

    decoder->whole = 0;
    decoder->bytes[decoder->count++] = byte;

    if (decoder->count < 3)
    {
        return 0;
    }

    decoder->count = 0;
    decoder->whole = 1;

    uint8_t first = decoder->bytes[0];

    decoder->buttons = (uint8_t) ((decoder->buttons & MOUSE_BUTTON_MIDDLE) |
                                  ((first & SERIAL_LEFT) ? MOUSE_BUTTON_LEFT : 0) |
                                  ((first & SERIAL_RIGHT) ? MOUSE_BUTTON_RIGHT : 0));
    packet->buttons = decoder->buttons;
    // Eight-bit two's complement numbers; Y counts downward already
    packet->dx = (int8_t) (((first & 0x03) << 6) | (decoder->bytes[1] & SERIAL_LOW_BITS));
    packet->dy = (int8_t) (((first & 0x0C) << 4) | (decoder->bytes[2] & SERIAL_LOW_BITS));
    return 1;
}

uint8_t mouse_serial_idle(struct mouse_decoder * decoder, struct mouse_packet * packet)
{
    if (!decoder->whole || !decoder->held || !(decoder->buttons & MOUSE_BUTTON_MIDDLE))
    {
        return 0;
    }

    decoder->whole = 0;
    decoder->buttons = (uint8_t) (decoder->buttons & ~MOUSE_BUTTON_MIDDLE);
    packet->buttons = decoder->buttons;
    packet->dx = 0;
    packet->dy = 0;
    return 1;
}

uint8_t mouse_systems_byte(struct mouse_decoder * decoder, uint8_t byte, struct mouse_packet * packet)
{
    if (decoder->count == 0 && (byte & SYSTEMS_FIRST_MASK) != SYSTEMS_FIRST)
    {
        return 0;
    }

    decoder->bytes[decoder->count++] = byte;

    if (decoder->count < 5)
    {
        return 0;
    }

    decoder->count = 0;

    uint8_t first = decoder->bytes[0];

    packet->buttons = (uint8_t) (((first & SYSTEMS_LEFT) ? 0 : MOUSE_BUTTON_LEFT) |
                                 ((first & SYSTEMS_MIDDLE) ? 0 : MOUSE_BUTTON_MIDDLE) |
                                 ((first & SYSTEMS_RIGHT) ? 0 : MOUSE_BUTTON_RIGHT));
    // Two movements since the last packet, each an eight-bit two's
    // complement number; the mouse counts Y upward
    packet->dx = (int16_t) ((int8_t) decoder->bytes[1] + (int8_t) decoder->bytes[3]);
    packet->dy = (int16_t) -((int8_t) decoder->bytes[2] + (int8_t) decoder->bytes[4]);
    return 1;
}

uint8_t mouse_serial_identify(const uint8_t * bytes, uint8_t count)
{
    for (uint8_t i = 0; i < count; i++)
    {
        // The line has 7 data bits; an eighth one is not looked at
        if ((bytes[i] & 0x7F) == 'M')
        {
            uint8_t next = (i + 1 < count) ? (bytes[i + 1] & 0x7F) : 0;

            return (next == '3') ? MOUSE_SERIAL_LOGITECH
                                 : (next == 'Z') ? MOUSE_SERIAL_WHEEL : MOUSE_SERIAL_MICROSOFT;
        }
    }

    return MOUSE_SERIAL_NONE;
}

static char lower_case(char character)
{
    return (character >= 'A' && character <= 'Z') ? (char) (character - 'A' + 'a') : character;
}

// Whether the value goes on with the word (in lower case) and ends there
static uint8_t value_is(const char * text, const char * word)
{
    while (*word != '\0')
    {
        if (lower_case(*text) != *word)
        {
            return 0;
        }

        text++;
        word++;
    }

    return *text == '\0' || *text == ' ';
}

uint8_t mouse_parse_parameter(const char * text, uint8_t * port, uint8_t * protocol)
{
    if (lower_case(text[0]) != 'c' || lower_case(text[1]) != 'o' || lower_case(text[2]) != 'm' ||
        text[3] < '1' || text[3] > '4')
    {
        return 0;
    }

    *port = (uint8_t) (text[3] - '0');
    *protocol = MOUSE_PROTOCOL_MICROSOFT;

    if (text[4] == '\0' || text[4] == ' ')
    {
        return 1;
    }

    if (text[4] != ',')
    {
        return 0;
    }

    if (value_is(text + 5, "mousesystems"))
    {
        *protocol = MOUSE_PROTOCOL_MOUSE_SYSTEMS;
        return 1;
    }

    return value_is(text + 5, "microsoft") || value_is(text + 5, "logitech");
}

static uint8_t nibbles(uint8_t low, uint8_t high)
{
    return (uint8_t) (((high & 0x0F) << 4) | (low & 0x0F));
}

void mouse_bus_logitech(uint8_t x_low, uint8_t x_high, uint8_t y_low, uint8_t y_high,
                        struct mouse_packet * packet)
{
    // Eight-bit two's complement numbers; Y counts downward already
    packet->dx = (int8_t) nibbles(x_low, x_high);
    packet->dy = (int8_t) nibbles(y_low, y_high);
    packet->buttons = (uint8_t) (((y_high & BUS_LEFT) ? 0 : MOUSE_BUTTON_LEFT) |
                                 ((y_high & BUS_MIDDLE) ? 0 : MOUSE_BUTTON_MIDDLE) |
                                 ((y_high & BUS_RIGHT) ? 0 : MOUSE_BUTTON_RIGHT));
}

void mouse_bus_inport(uint8_t status, uint8_t x, uint8_t y, struct mouse_packet * packet)
{
    packet->dx = (int8_t) x;
    packet->dy = (int8_t) y;
    packet->buttons = (uint8_t) (((status & INPORT_LEFT) ? MOUSE_BUTTON_LEFT : 0) |
                                 ((status & INPORT_MIDDLE) ? MOUSE_BUTTON_MIDDLE : 0) |
                                 ((status & INPORT_RIGHT) ? MOUSE_BUTTON_RIGHT : 0));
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
