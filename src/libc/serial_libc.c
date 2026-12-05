/* DESCRIPTION: E93 C Library Serial Port Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "serial_libc.h"

#include "../drivers/isa_decode.h"
#include "../drivers/serial.h"
#include "io.h"
#include "pager.h"
#include "string.h"

#define LINE_SIZE 80

static void append_number(char * text, uint32_t value)
{
    char number[12];

    int_to_ascii((int32_t) value, number);
    strcat(text, number);
}

// Such as "COM1  3F8h  IRQ 4  16550A  9600 8N1", with "  console" for the
// port of the serial console and "  mouse" for the one of the serial mouse
static void format_port(uint8_t index, char * text)
{
    const struct serial_port * port = serial_get_port(index);
    char hex[9];
    char line[6];
    uint32_t baud;
    uint8_t lcr;

    serial_read_settings(index, &baud, &lcr);
    uart_format_line(lcr, line);
    isa_format_hex(port->base, 3, hex);

    text[0] = '\0';
    strcat(text, "COM");
    append_number(text, (uint32_t) index + 1);
    strcat(text, "  ");
    strcat(text, hex);
    strcat(text, "h  IRQ ");
    append_number(text, port->irq);
    strcat(text, "  ");
    strcat(text, (char *) uart_type_name(port->type));
    strcat(text, "  ");

    if (baud == 0)
    {
        strcat(text, "no baud rate");
    }
    else
    {
        append_number(text, baud);
    }

    strcat(text, " ");
    strcat(text, line);

    if (serial_console_port() == (int) index)
    {
        strcat(text, "  console");
    }

    if (serial_device_port() == (int) index)
    {
        strcat(text, "  mouse");
    }
}

void list_serial_devices(void)
{
    char text[LINE_SIZE];
    uint8_t count = serial_port_count();

    pager_start();

    if (count == 0)
    {
        pager_println("No serial ports were found.", OUTPUT_COLOR);
        return;
    }

    for (uint8_t i = 0; i < count; i++)
    {
        format_port(i, text);

        if (!pager_println(text, OUTPUT_COLOR))
        {
            return;
        }
    }
}
