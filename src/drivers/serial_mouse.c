/* DESCRIPTION: E93 Serial Mouse Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "serial_mouse.h"

#include "mouse.h"
#include "serial.h"
#include "../cpu/timer.h"

#include <stddef.h>

// The line control values: 7 or 8 data bits, no parity, 1 stop bit
#define LINE_7N1            0x02

// A mouse is off for a tenth of a second, and has a fifth of one to say
// what it is (a byte takes 8 ms)
#define OFF_TICKS           (TIMER_FREQUENCY / 10)
#define ANSWER_TICKS        (TIMER_FREQUENCY / 5)
#define ANSWER_SIZE         8

// After this many timer ticks without a byte the mouse has ended what it
// sent (its bytes are at most 10 ms apart)
#define IDLE_TICKS          3

static boolean listening = FALSE;
static uint8_t mouse_protocol = MOUSE_PROTOCOL_MICROSOFT;
static struct mouse_decoder decoder;
static uint8_t idle_ticks = 0;

// Called by the port's interrupt
static void receive(uint8_t byte)
{
    struct mouse_packet packet;

    idle_ticks = 0;

    uint8_t whole = (mouse_protocol == MOUSE_PROTOCOL_MOUSE_SYSTEMS)
                        ? mouse_systems_byte(&decoder, byte, &packet)
                        : mouse_serial_byte(&decoder, (uint8_t) (byte & 0x7F), &packet);

    if (whole)
    {
        mouse_report(&packet);
    }
}

// Reads what the mouse sends for the ticks, or until the answer is full.
// The UART holds one byte, so it is read all the time.
static uint8_t collect(uint32_t ticks, uint8_t * answer)
{
    uint32_t start = timer_get_ticks();
    uint8_t count = 0;

    while ((uint32_t) (timer_get_ticks() - start) < ticks && count < ANSWER_SIZE)
    {
        uint8_t byte;

        if (serial_device_read(&byte))
        {
            if (answer != NULL)
            {
                answer[count++] = byte;
            }
        }
    }

    return count;
}

// Opens the port and turns its mouse off and on. Returns what the mouse
// said then; *opened is FALSE if the port could not be taken.
static uint8_t power_on(uint8_t index, uint8_t line, boolean * opened)
{
    uint8_t answer[ANSWER_SIZE];

    *opened = serial_device_open(index, SERIAL_MOUSE_BAUD, line);

    if (!*opened)
    {
        return MOUSE_SERIAL_NONE;
    }

    collect(OFF_TICKS, NULL);
    serial_device_lines(TRUE);

    return mouse_serial_identify(answer, collect(ANSWER_TICKS, answer));
}

void serial_mouse_tick(void)
{
    struct mouse_packet packet;

    if (listening && mouse_protocol == MOUSE_PROTOCOL_MICROSOFT && idle_ticks < IDLE_TICKS &&
        ++idle_ticks == IDLE_TICKS && mouse_serial_idle(&decoder, &packet))
    {
        mouse_report(&packet);
    }
}

void serial_mouse_listen(uint8_t protocol, boolean wheel)
{
    mouse_protocol = protocol;
    mouse_decoder_reset(&decoder);
    decoder.wheel = wheel;
    idle_ticks = IDLE_TICKS;
    serial_device_listen(receive);
    listening = TRUE;
}

uint8_t serial_mouse_find(void)
{
    for (uint8_t index = 0; index < serial_port_count(); index++)
    {
        boolean opened;
        uint8_t kind = power_on(index, LINE_7N1, &opened);

        if (kind != MOUSE_SERIAL_NONE)
        {
            serial_mouse_listen(MOUSE_PROTOCOL_MICROSOFT, kind == MOUSE_SERIAL_WHEEL);
            return kind;
        }

        if (opened)
        {
            serial_device_close();
        }
    }

    return MOUSE_SERIAL_NONE;
}

boolean serial_mouse_start(uint8_t index, uint8_t protocol, uint8_t * kind)
{
    boolean opened;

    *kind = power_on(index, (protocol == MOUSE_PROTOCOL_MOUSE_SYSTEMS) ? SERIAL_MOUSE_LINE_8N1 : LINE_7N1, &opened);

    if (opened)
    {
        serial_mouse_listen(protocol, *kind == MOUSE_SERIAL_WHEEL);
    }

    return opened;
}
