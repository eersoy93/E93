/* DESCRIPTION: E93 C Library IDE Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "ide_libc.h"

#include "../drivers/ata_identify.h"
#include "../drivers/ide.h"
#include "../drivers/isa_decode.h"
#include "../fs/iso9660.h"
#include "../kernel/command_service.h"
#include "function.h"
#include "io.h"
#include "pager.h"
#include "pci_ids.h"
#include "string.h"
#include "switches.h"

// The switches of IDEDEVS, in the order of switches_parse()
#define IDEDEVS_SWITCH_V  0x01

// Room for a controller line with its vendor and device names
#define LINE_SIZE         320

struct ide_device get_ide_device_information(uint8_t device_number)
{
    return IDEDevices[device_number];
}

// The writer of ata_identify_describe() and ata_write_wrapped()
static boolean pager_line(void * context, char * line)
{
    UNUSED(context);
    return pager_println(line, OUTPUT_COLOR);
}

static void append_hex(char * text, uint32_t value, uint8_t digits)
{
    char hex[9];

    strcat(text, "0x");
    isa_format_hex(value, digits, hex);
    strcat(text, hex);
}

static void append_number(char * text, uint32_t value)
{
    char number[12];

    int_to_ascii((int32_t) value, number);
    strcat(text, number);
}

// "Device 0: Primary master, ATA disk"
static boolean print_header(uint8_t slot, struct ide_device * device)
{
    char text[LINE_SIZE] = "Device ";

    append_number(text, slot);
    strcat(text, ": ");
    strcat(text, ide_position_name(slot));
    strcat(text, ", ");
    strcat(text, ata_identify_kind(&device->identity));
    return pager_println(text, OUTPUT_COLOR);
}

static boolean print_summary(struct ide_device * device)
{
    char text[LINE_SIZE] = "Model: ";

    strcat(text, (device->Model[0] != '\0') ? device->Model : "not reported");

    if (!ata_write_wrapped(text, pager_line, NULL))
    {
        return FALSE;
    }

    if (device->Type != IDE_ATA)
    {
        return TRUE;
    }

    char capacity[48];

    ata_format_capacity(&device->identity, capacity);
    text[0] = '\0';
    strcat(text, "Size: ");
    strcat(text, capacity);
    return ata_write_wrapped(text, pager_line, NULL);
}

// "Channel: primary, compatibility mode, ports 0x1F0-0x1F7 and 0x3F6,
// IRQ 14, bus master ports 0xC040-0xC047"
static boolean print_channel(uint8_t channel)
{
    struct IDEChannelRegisters * registers = &IDEChannels[channel];
    struct ide_controller * controller = &IDEController;
    char text[LINE_SIZE] = "Channel: ";

    strcat(text, (channel == ATA_PRIMARY) ? "primary" : "secondary");

    if (controller->pci)
    {
        uint8_t switchable = (channel == ATA_PRIMARY) ? IDE_PROG_IF_PRIMARY_SWITCHABLE
                                                      : IDE_PROG_IF_SECONDARY_SWITCHABLE;

        strcat(text, registers->native ? ", PCI native mode" : ", compatibility mode");
        strcat(text, (controller->prog_if & switchable) ? " (switchable)" : " (fixed)");
    }

    strcat(text, ", ports ");
    append_hex(text, registers->base, 3);
    strcat(text, "-");
    append_hex(text, (uint32_t) registers->base + 7, 3);
    strcat(text, " and ");
    append_hex(text, registers->ctrl, 3);

    if (registers->irq != IDE_NO_IRQ)
    {
        strcat(text, ", IRQ ");
        append_number(text, registers->irq);
    }
    else
    {
        strcat(text, ", no IRQ (polled)");
    }

    if (registers->bmide != 0)
    {
        strcat(text, ", bus master ports ");
        append_hex(text, registers->bmide, 4);
        strcat(text, "-");
        append_hex(text, (uint32_t) registers->bmide + 7, 4);
    }

    return ata_write_wrapped(text, pager_line, NULL);
}

// "Controller: PCI 00:01.1, 8086:7010 Intel Corporation 82371SB PIIX3 IDE
// [Natoma/Triton II]", with the names when pci.ids has them
static boolean print_controller(struct pci_ids_entry * names, boolean names_found)
{
    struct ide_controller * controller = &IDEController;
    char text[LINE_SIZE] = "Controller: ";

    if (!controller->pci)
    {
        strcat(text, "no PCI IDE controller; the legacy ports are used");
        return ata_write_wrapped(text, pager_line, NULL);
    }

    char hex[9];

    strcat(text, "PCI ");
    isa_format_hex(controller->bus, 2, hex);
    strcat(text, hex);
    strcat(text, ":");
    isa_format_hex(controller->slot, 2, hex);
    strcat(text, hex);
    strcat(text, ".");
    isa_format_hex(controller->function, 1, hex);
    strcat(text, hex);
    strcat(text, ", ");
    isa_format_hex(controller->vendor_id, 4, hex);
    strcat(text, hex);
    strcat(text, ":");
    isa_format_hex(controller->device_id, 4, hex);
    strcat(text, hex);

    if (names_found && names->vendor_name[0] != '\0')
    {
        // The names are at most 127 bytes each; the line has room for them
        strcat(text, " ");
        strcat(text, names->vendor_name);

        if (names->device_name[0] != '\0')
        {
            strcat(text, " ");
            strcat(text, names->device_name);
        }
    }

    return ata_write_wrapped(text, pager_line, NULL);
}

static boolean print_details(struct ide_device * device, struct pci_ids_entry * names, boolean names_found)
{
    return print_channel(device->Channel) && print_controller(names, names_found)
           && ata_identify_describe(&device->identity, pager_line, NULL);
}

void list_ide_devices(char * arguments)
{
    uint32_t switches = 0;
    char * unknown = switches_parse(arguments, "V", &switches);

    if (unknown != NULL)
    {
        command_argument_error("IDEDEVS", unknown);
        return;
    }

    boolean verbose = (switches & IDEDEVS_SWITCH_V) != 0;

    // The names of the controller, for IDEDEVS /V
    static struct pci_ids_entry names;
    boolean names_found = FALSE;

    if (verbose && IDEController.pci)
    {
        names.vendor_id = IDEController.vendor_id;
        names.device_id = IDEController.device_id;
        names_found = pci_ids_lookup(&names, 1) == ISO9660_OK;
    }

    pager_start();

    uint8_t count = 0;

    for (uint8_t i = 0; i < IDE_DEVICE_SLOTS; i++)
    {
        struct ide_device * device = &IDEDevices[i];

        if (device->Reserved != 1)
        {
            continue;
        }

        // A blank line between the devices
        if (count > 0 && !pager_println("", OUTPUT_COLOR))
        {
            return;
        }

        if (!print_header(i, device))
        {
            return;
        }

        if (verbose ? !print_details(device, &names, names_found) : !print_summary(device))
        {
            return;
        }

        count++;
    }

    if (count == 0)
    {
        pager_println("No IDE devices were found.", OUTPUT_COLOR);
        return;
    }

    char text[32] = "IDE Devices Count: ";

    append_number(text, count);

    if (pager_println("", OUTPUT_COLOR))
    {
        pager_println(text, OUTPUT_COLOR);
    }
}
