/* DESCRIPTION: E93 C Library ISA Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "isa_libc.h"

#include "../drivers/isa.h"
#include "io.h"
#include "pager.h"
#include "string.h"

#include <stddef.h>

// The lines end before the last column, so that the console does not
// break them
#define LINE_END        79

// The columns of the device table
#define COLUMN_IRQ_END  18
#define COLUMN_DMA_END  22
#define COLUMN_DEVICE   24

#define TEXT_SIZE       160

// The column that the next character goes to
static uint8_t column;

static boolean out_color(char * text, char attribute)
{
    column = (uint8_t) (column + strlen(text));
    return pager_print(text, attribute);
}

static boolean out(char * text)
{
    return out_color(text, OUTPUT_COLOR);
}

static boolean new_line(void)
{
    column = 0;
    return pager_println("", OUTPUT_COLOR);
}

static boolean pad_to(uint8_t wanted)
{
    while (column < wanted)
    {
        if (!out(" "))
        {
            return FALSE;
        }
    }

    return TRUE;
}

// Prints the text in the color from the column
static boolean out_at(uint8_t wanted, char * text, char attribute)
{
    return pad_to(wanted) && out_color(text, attribute);
}

// Prints the words of the text from the current column, going on at the
// indent column of the next lines when a word would not fit
static boolean out_wrapped(char * text, uint8_t indent)
{
    boolean need_space = FALSE;
    uint16_t i = 0;

    while (text[i] != '\0')
    {
        if (text[i] == ' ')
        {
            i++;
            continue;
        }

        uint16_t length = 0;

        while (text[i + length] != '\0' && text[i + length] != ' ')
        {
            length++;
        }

        if (column + (need_space ? 1 : 0) + length > LINE_END && column > indent)
        {
            if (!new_line() || !pad_to(indent))
            {
                return FALSE;
            }
        }
        else if (need_space && !out(" "))
        {
            return FALSE;
        }

        for (uint16_t j = 0; j < length; j++)
        {
            if (!pager_print_char(text[i + j], OUTPUT_COLOR))
            {
                return FALSE;
            }

            column++;
        }

        i = (uint16_t) (i + length);
        need_space = TRUE;
    }

    return TRUE;
}

// Prints a line that wraps at the indent
static boolean line(char * text, uint8_t indent)
{
    return out_wrapped(text, indent) && new_line();
}

static void append_hex(char * text, uint32_t value, uint8_t digits)
{
    char hex[9];

    isa_format_hex(value, digits, hex);
    strcat(text, hex);
}

static void append_number(char * text, uint32_t value)
{
    char number[12];

    int_to_ascii((int32_t) value, number);
    strcat(text, number);
}

static boolean print_bus(struct isa_bus_info * bus)
{
    char text[TEXT_SIZE] = "";

    if (bus->bridge)
    {
        strcat(text, "ISA bus: Yes, ");
        strcat(text, (bus->bridge_subclass == 0x02) ? "PCI-to-EISA" : "PCI-to-ISA");
        strcat(text, " bridge at ");
        append_hex(text, bus->bridge_bus, 2);
        strcat(text, ":");
        append_hex(text, bus->bridge_slot, 2);
        strcat(text, ".");
        append_hex(text, bus->bridge_function, 1);
        strcat(text, " (");
        append_hex(text, bus->bridge_vendor_id, 4);
        strcat(text, ":");
        append_hex(text, bus->bridge_device_id, 4);
        strcat(text, ")");
        return line(text, 2);
    }

    if (bus->pci)
    {
        return line("ISA bus: No PCI-to-ISA bridge; the devices may be on an LPC bus", 2);
    }

    return line(bus->eisa ? "ISA bus: Yes, EISA (no PCI bus)" : "ISA bus: Yes (no PCI bus)", 2);
}

static boolean print_number_column(uint8_t number, uint8_t end)
{
    char text[12] = "-";

    if (number != ISA_NONE)
    {
        int_to_ascii(number, text);
    }

    return pad_to((uint8_t) (end - strlen(text))) && out(text);
}

static boolean print_device(struct isa_device * device)
{
    char text[TEXT_SIZE] = "";
    char range[10];

    for (uint8_t i = 0; i < device->range_count; i++)
    {
        if (i > 0)
        {
            strcat(text, ",");
        }

        isa_format_range(device->ranges[i].first, device->ranges[i].last, range);
        strcat(text, range);
    }

    if (!out(text) || !print_number_column(device->irq, COLUMN_IRQ_END)
        || !print_number_column(device->dma, COLUMN_DMA_END))
    {
        return FALSE;
    }

    text[0] = '\0';
    strcat(text, device->name);

    if (device->details[0] != '\0')
    {
        strcat(text, ", ");
        strcat(text, device->details);
    }

    return pad_to(COLUMN_DEVICE) && line(text, COLUMN_DEVICE);
}

// The table of the devices that the probes found, with the ports in hex,
// after a blank line and with its heading in the variable color
static boolean print_devices(struct isa_scan_result * scan)
{
    if (!new_line() || !out_at(0, "I/O Ports", VARIABLE_COLOR) || !out_at(COLUMN_IRQ_END - 3, "IRQ", VARIABLE_COLOR)
        || !out_at(COLUMN_DMA_END - 3, "DMA", VARIABLE_COLOR) || !out_at(COLUMN_DEVICE, "Device", VARIABLE_COLOR)
        || !new_line())
    {
        return FALSE;
    }

    for (uint8_t i = 0; i < scan->device_count; i++)
    {
        if (!print_device(&scan->devices[i]))
        {
            return FALSE;
        }
    }

    // A blank line before the ISA Plug and Play lines
    return new_line();
}

static void append_resource_problems(char * text, uint8_t problems)
{
    static const char * names[7] = {
        "no end tag", "a tag too long", "bad checksum", "too many logical devices", "card too slow",
        "too long", "serial identifier differs"
    };
    boolean first = TRUE;

    for (uint8_t bit = 0; bit < 7; bit++)
    {
        if (problems & (1 << bit))
        {
            strcat(text, first ? " (resource data: " : ", ");
            strcat(text, (char *) names[bit]);
            first = FALSE;
        }
    }

    if (!first)
    {
        strcat(text, ")");
    }
}

static boolean print_pnp_device(uint8_t number, struct isapnp_device * device)
{
    char text[TEXT_SIZE] = "LDN ";

    append_number(text, number);
    strcat(text, ": ");
    strcat(text, device->id);

    if (device->compatible_id[0] != '\0')
    {
        strcat(text, " (compatible ");
        strcat(text, device->compatible_id);
        strcat(text, ")");
    }

    if (device->name[0] != '\0')
    {
        strcat(text, " ");
        strcat(text, device->name);
    }

    strcat(text, device->active ? ": active" : ": not active");

    boolean first = TRUE;

    for (uint8_t i = 0; i < ISAPNP_IO_COUNT; i++)
    {
        if (device->io[i] != 0)
        {
            strcat(text, first ? ", I/O " : " ");
            append_hex(text, device->io[i], 3);
            first = FALSE;
        }
    }

    first = TRUE;

    for (uint8_t i = 0; i < ISAPNP_IRQ_COUNT; i++)
    {
        if (device->irq[i] != 0)
        {
            strcat(text, first ? ", IRQ " : " ");
            append_number(text, device->irq[i]);
            first = FALSE;
        }
    }

    first = TRUE;

    for (uint8_t i = 0; i < ISAPNP_DMA_COUNT; i++)
    {
        if (device->dma[i] != ISAPNP_NO_DMA)
        {
            strcat(text, first ? ", DMA " : " ");
            append_number(text, device->dma[i]);
            first = FALSE;
        }
    }

    return out("  ") && line(text, 4);
}

static boolean print_pnp(struct isapnp_result * pnp)
{
    char text[TEXT_SIZE] = "ISA Plug and Play: ";

    switch (pnp->status)
    {
        case ISAPNP_STATUS_CARDS:
            append_number(text, pnp->card_count);
            strcat(text, (pnp->card_count == 1) ? " card" : " cards");
            break;
        case ISAPNP_STATUS_NO_READ_PORT:
            strcat(text, "Not tried: something answers at every free read port");
            break;
        case ISAPNP_STATUS_BAD_CHECKSUM:
            strcat(text, "Only bad checksums, a port conflict?");
            break;
        default:
            strcat(text, "No cards answered the isolation");
            break;
    }

    if (pnp->read_port != 0)
    {
        strcat(text, " (read port ");
        append_hex(text, pnp->read_port, 3);

        if (pnp->ports_tried > 1)
        {
            strcat(text, ", ");
            append_number(text, pnp->ports_tried);
            strcat(text, " tried");
        }

        strcat(text, ")");
    }

    strcat(text, pnp->more_cards ? "; more cards were left out" : "");

    if (!line(text, 2))
    {
        return FALSE;
    }

    for (uint8_t i = 0; i < pnp->card_count; i++)
    {
        struct isapnp_card * card = &pnp->cards[i];

        text[0] = '\0';
        strcat(text, "CSN ");
        append_number(text, card->csn);
        strcat(text, ": ");
        strcat(text, card->vendor_id);
        strcat(text, ", serial ");
        append_hex(text, card->serial_number, 8);

        if (card->pnp_version != 0)
        {
            strcat(text, ", PnP ");
            append_number(text, card->pnp_version >> 4);
            strcat(text, ".");
            append_number(text, card->pnp_version & 0x0F);
        }

        if (card->name[0] != '\0')
        {
            strcat(text, ": ");
            strcat(text, card->name);
        }

        append_resource_problems(text, card->resource_problems);

        if (!line(text, 2))
        {
            return FALSE;
        }

        for (uint8_t j = 0; j < card->device_count; j++)
        {
            if (!print_pnp_device(j, &card->devices[j]))
            {
                return FALSE;
            }
        }
    }

    return TRUE;
}

void list_isa_devices(void)
{
    struct isa_scan_result * scan = isa_scan();

    pager_start();
    column = 0;

    if (!print_bus(&scan->bus))
    {
        return;
    }

    if (scan->device_count == 0 && scan->pnp.card_count == 0)
    {
        if (!line("No ISA devices were found.", 0))
        {
            return;
        }
    }
    else if (scan->device_count > 0 && !print_devices(scan))
    {
        return;
    }

    print_pnp(&scan->pnp);
}
