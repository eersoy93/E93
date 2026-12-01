/* DESCRIPTION: E93 C Library PCI Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "pci_libc.h"

#include "../drivers/isa_decode.h"
#include "../drivers/pci.h"
#include "../drivers/pci_decode.h"
#include "../fs/iso9660.h"
#include "../kernel/command_service.h"
#include "io.h"
#include "memory_map.h"
#include "pager.h"
#include "pci_ids.h"
#include "string.h"
#include "switches.h"

// Every bus, slot and function number: 256 * 32 * 8
#define PCI_FUNCTION_NUMBERS  65536

// Devices whose names are looked up with one pass over pci.ids
#define PCI_LIST_BATCH_SIZE   32

// The switches of PCIDEVS, in the order of switches_parse()
#define PCIDEVS_SWITCH_V      0x01

// The lines of PCIDEVS /V end before the last column, so that the console
// does not break them, and their continuations are indented
#define LINE_END              79
#define INDENT_FIELD          2
#define INDENT_DEVICE         18
#define INDENT_MORE           4

static struct pci_ids_entry pci_list_entries[PCI_LIST_BATCH_SIZE];
static struct pci_ids_details pci_list_details[PCI_LIST_BATCH_SIZE];

// The function numbers of the entries (bus << 8 | slot << 3 | function)
static uint16_t pci_list_functions[PCI_LIST_BATCH_SIZE];

// The column that the next character goes to
static uint8_t column;

// Returns 0xFFFF if there is no device at the given function
static uint16_t pci_function_vendor_id(uint8_t bus, uint8_t slot, uint8_t func)
{
    return pci_config_read_word(bus, slot, func, 0);
}

// Returns how many functions to scan for the given slot
static uint8_t pci_function_count(uint8_t bus, uint8_t slot)
{
    uint8_t header_type = pci_config_read_word(bus, slot, 0, 0x0e) & 0xff;

    return (header_type & 0x80) ? 8 : 1;
}

// Reads the IDs that the names of PCIDEVS /V are looked up with
static void pci_read_detail_ids(uint8_t bus, uint8_t slot, uint8_t func, struct pci_ids_details * details)
{
    uint32_t class_register = pci_config_read_dword(bus, slot, func, 0x08);
    uint8_t header_type = (uint8_t) (pci_config_read_word(bus, slot, func, PCI_REGISTER_HEADER_TYPE) & 0x7F);
    uint32_t subsystem = 0;

    details->class_id = (uint8_t) (class_register >> 24);
    details->subclass_id = (uint8_t) (class_register >> 16);
    details->prog_if = (uint8_t) (class_register >> 8);

    // PCI-to-PCI bridges have no subsystem register
    if (header_type == PCI_HEADER_DEVICE)
    {
        subsystem = pci_config_read_dword(bus, slot, func, 0x2C);
    }
    else if (header_type == PCI_HEADER_CARDBUS)
    {
        subsystem = pci_config_read_dword(bus, slot, func, 0x40);
    }

    details->subsystem_vendor_id = (uint16_t) subsystem;
    details->subsystem_id = (uint16_t) (subsystem >> 16);
}

// Collects up to max devices, starting at the function number *position
// (bus << 8 | slot << 3 | function). Moves *position past the last one.
// With verbose, also reads the IDs of the details.
static uint32_t pci_collect_devices(uint32_t * position, uint32_t max, boolean verbose)
{
    uint32_t count = 0;

    while (*position < PCI_FUNCTION_NUMBERS && count < max)
    {
        uint8_t bus = (uint8_t) (*position >> 8);
        uint8_t slot = (uint8_t) ((*position >> 3) & 0x1F);
        uint8_t func = (uint8_t) (*position & 0x07);
        uint32_t next_slot = (*position | 0x07) + 1;

        uint16_t vendor_id = pci_function_vendor_id(bus, slot, func);

        if (vendor_id == 0xffff)
        {
            // Without function 0 the slot is empty
            *position = (func == 0) ? next_slot : *position + 1;
            continue;
        }

        pci_list_entries[count].vendor_id = vendor_id;
        pci_list_entries[count].device_id = pci_config_read_word(bus, slot, func, 2);
        pci_list_functions[count] = (uint16_t) *position;

        if (verbose)
        {
            pci_read_detail_ids(bus, slot, func, &pci_list_details[count]);
        }

        count++;

        if (func == 0 && pci_function_count(bus, slot) == 1)
        {
            *position = next_slot;
        }
        else
        {
            *position = *position + 1;
        }
    }

    return count;
}

// Prints the name of the entry: the vendor and the device
static boolean print_names(struct pci_ids_entry * entry)
{
    if (entry->vendor_name[0] == '\0')
    {
        return pager_println("Unknown Vendor and Device", OUTPUT_COLOR);
    }

    if (!pager_print(entry->vendor_name, OUTPUT_COLOR) || !pager_print(" ", OUTPUT_COLOR))
    {
        return FALSE;
    }

    return pager_println((entry->device_name[0] == '\0') ? "Unknown Device" : entry->device_name, OUTPUT_COLOR);
}

static boolean print_pci_device(struct pci_ids_entry * entry)
{
    char vendor_hex_str[11] = "";
    char device_hex_str[11] = "";

    hex_to_ascii(entry->vendor_id, vendor_hex_str);
    hex_to_ascii(entry->device_id, device_hex_str);

    if (!pager_print(vendor_hex_str, OUTPUT_COLOR) || !pager_print(":", OUTPUT_COLOR)
        || !pager_print(device_hex_str, OUTPUT_COLOR) || !pager_print(" ", OUTPUT_COLOR))
    {
        return FALSE;
    }

    return print_names(entry);
}

// The output of PCIDEVS /V, with the column counted. A UTF-8 character
// takes one column.

static boolean out_char(char character)
{
    if (((uint8_t) character & 0xC0) != 0x80)
    {
        column++;
    }

    return pager_print_char(character, OUTPUT_COLOR);
}

static boolean out(char * text)
{
    for (uint16_t i = 0; text[i] != '\0'; i++)
    {
        if (!out_char(text[i]))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static boolean new_line(void)
{
    column = 0;
    return pager_print_char('\n', OUTPUT_COLOR);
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

// Returns the columns of the word of length bytes
static uint16_t word_columns(char * word, uint16_t length)
{
    uint16_t columns = 0;

    for (uint16_t i = 0; i < length; i++)
    {
        if (((uint8_t) word[i] & 0xC0) != 0x80)
        {
            columns++;
        }
    }

    return columns;
}

// Prints the words of the text from the current column, going on at the
// indent column of the next lines when a word would not fit. A word longer
// than a whole line is broken.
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

        uint16_t columns = word_columns(text + i, length);

        if (column + (need_space ? 1 : 0) + columns > LINE_END && column > indent)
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
            if (column >= LINE_END && ((uint8_t) text[i + j] & 0xC0) != 0x80
                && (!new_line() || !pad_to(indent)))
            {
                return FALSE;
            }

            if (!out_char(text[i + j]))
            {
                return FALSE;
            }
        }

        i = (uint16_t) (i + length);
        need_space = TRUE;
    }

    return TRUE;
}

// Prints a field line: two spaces, the text, and its continuations
// indented further
static boolean field(char * text)
{
    return pad_to(INDENT_FIELD) && out_wrapped(text, INDENT_MORE) && new_line();
}

// Prints a line of a list under a field
static boolean list_item(char * text)
{
    return pad_to(INDENT_FIELD + 2) && out_wrapped(text, INDENT_MORE + 2) && new_line();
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

// Adds a memory address as "0x" and 8 hex digits, or 16 above 4 GB
static void append_address(char * text, uint64_t address)
{
    char hex[19];

    memory_format_hex(address, (address >> 32) ? 16 : 8, hex);
    strcat(text, hex);
}

// Adds a range of a bridge window, or "none"
static void append_window(char * text, struct pci_window * window, boolean io)
{
    if (!window->enabled)
    {
        strcat(text, "none");
        return;
    }

    if (io)
    {
        strcat(text, "0x");
        append_hex(text, (uint32_t) window->first, 4);
        strcat(text, "-0x");
        append_hex(text, (uint32_t) window->last, 4);
    }
    else
    {
        // Both ends with as many digits
        uint8_t digits = (window->last >> 32) ? 16 : 8;
        char hex[19];

        memory_format_hex(window->first, digits, hex);
        strcat(text, hex);
        strcat(text, "-");
        memory_format_hex(window->last, digits, hex);
        strcat(text, hex);
    }
}

// The reader of the capability functions for the function at the context
// (its function number)
static uint8_t read_config_byte(void * context, uint8_t offset)
{
    uint16_t function = *(uint16_t *) context;
    uint32_t value = pci_config_read_dword((uint8_t) (function >> 8), (uint8_t) ((function >> 3) & 0x1F),
                                           (uint8_t) (function & 0x07), offset);

    return (uint8_t) (value >> (8 * (offset & 0x03)));
}

static boolean print_device_line(uint16_t function, struct pci_ids_entry * entry)
{
    char text[PCI_TEXT_SIZE] = "";

    append_hex(text, function >> 8, 2);
    strcat(text, ":");
    append_hex(text, (function >> 3) & 0x1F, 2);
    strcat(text, ".");
    append_hex(text, function & 0x07, 1);
    strcat(text, " ");
    append_hex(text, entry->vendor_id, 4);
    strcat(text, ":");
    append_hex(text, entry->device_id, 4);

    if (!out(text) || !out(" "))
    {
        return FALSE;
    }

    text[0] = '\0';

    if (entry->vendor_name[0] == '\0')
    {
        strcat(text, "Unknown Vendor and Device");
    }
    else
    {
        strcat(text, entry->vendor_name);
        strcat(text, " ");
        strcat(text, (entry->device_name[0] == '\0') ? "Unknown Device" : entry->device_name);
    }

    return out_wrapped(text, INDENT_DEVICE) && new_line();
}

// Adds the ID, and the name when it is known
static void append_class_part(char * text, char * label, uint8_t id, char * name)
{
    strcat(text, label);
    append_hex(text, id, 2);

    if (name[0] != '\0')
    {
        strcat(text, " ");
        strcat(text, name);
    }
}

static boolean print_identity(struct pci_ids_details * details, uint8_t header_type, uint8_t revision)
{
    char text[3 * PCI_IDS_NAME_SIZE + 64] = "";

    append_class_part(text, "Class: ", details->class_id, details->class_name);
    append_class_part(text, "; subclass ", details->subclass_id, details->subclass_name);
    append_class_part(text, "; interface ", details->prog_if, details->prog_if_name);

    if (!field(text))
    {
        return FALSE;
    }

    char * type_name = pci_header_type_name(header_type);

    text[0] = '\0';
    strcat(text, "Revision: ");
    append_hex(text, revision, 2);
    strcat(text, "; header type ");
    append_hex(text, header_type, 2);
    strcat(text, ": ");
    strcat(text, (type_name != NULL) ? type_name : "unknown");

    if (header_type & PCI_HEADER_MULTIFUNCTION)
    {
        strcat(text, ", multi-function");
    }

    if (!field(text))
    {
        return FALSE;
    }

    if (details->subsystem_vendor_id == 0 && details->subsystem_id == 0)
    {
        return TRUE;
    }

    text[0] = '\0';
    strcat(text, "Subsystem: ");
    append_hex(text, details->subsystem_vendor_id, 4);
    strcat(text, ":");
    append_hex(text, details->subsystem_id, 4);

    if (details->subsystem_vendor_name[0] != '\0')
    {
        strcat(text, " ");
        strcat(text, details->subsystem_vendor_name);
    }

    if (details->subsystem_name[0] != '\0')
    {
        strcat(text, " ");
        strcat(text, details->subsystem_name);
    }

    return field(text);
}

static boolean print_registers(uint16_t command, uint16_t status, uint32_t interrupt)
{
    char names[PCI_TEXT_SIZE];
    char text[PCI_TEXT_SIZE + 32] = "Command: 0x";

    pci_format_command(command, names);
    append_hex(text, command, 4);
    strcat(text, " (");
    strcat(text, names);
    strcat(text, ")");

    if (!field(text))
    {
        return FALSE;
    }

    pci_format_status(status, names);
    text[0] = '\0';
    strcat(text, "Status: 0x");
    append_hex(text, status, 4);
    strcat(text, " (");
    strcat(text, names);
    strcat(text, ")");

    if (!field(text))
    {
        return FALSE;
    }

    uint8_t line = (uint8_t) interrupt;
    char * pin = pci_interrupt_pin_name((uint8_t) (interrupt >> 8));

    text[0] = '\0';
    strcat(text, "Interrupt: ");

    if (pin == NULL)
    {
        strcat(text, "none");
    }
    else
    {
        strcat(text, pin);

        if (line == 0xFF)
        {
            strcat(text, ", no IRQ");
        }
        else
        {
            strcat(text, ", IRQ ");
            append_number(text, line);
        }
    }

    return field(text);
}

// Prints the bus numbers and the windows of a PCI-to-PCI bridge
static boolean print_bridge(uint16_t function)
{
    uint8_t bus = (uint8_t) (function >> 8);
    uint8_t slot = (uint8_t) ((function >> 3) & 0x1F);
    uint8_t func = (uint8_t) (function & 0x07);

    uint32_t buses = pci_config_read_dword(bus, slot, func, 0x18);
    uint32_t io = pci_config_read_dword(bus, slot, func, 0x1C);
    uint32_t memory = pci_config_read_dword(bus, slot, func, 0x20);
    uint32_t prefetchable = pci_config_read_dword(bus, slot, func, 0x24);
    uint32_t prefetchable_base_upper = pci_config_read_dword(bus, slot, func, 0x28);
    uint32_t prefetchable_limit_upper = pci_config_read_dword(bus, slot, func, 0x2C);
    uint32_t io_upper = pci_config_read_dword(bus, slot, func, 0x30);
    uint16_t control = (uint16_t) (pci_config_read_dword(bus, slot, func, 0x3C) >> 16);

    char text[PCI_TEXT_SIZE + 32] = "Buses: primary ";
    struct pci_window window;

    append_hex(text, buses & 0xFF, 2);
    strcat(text, ", secondary ");
    append_hex(text, (buses >> 8) & 0xFF, 2);
    strcat(text, ", subordinate ");
    append_hex(text, (buses >> 16) & 0xFF, 2);

    if (!field(text))
    {
        return FALSE;
    }

    pci_decode_io_window((uint8_t) io, (uint8_t) (io >> 8), (uint16_t) io_upper, (uint16_t) (io_upper >> 16),
                         &window);
    text[0] = '\0';
    strcat(text, "I/O window: ");
    append_window(text, &window, TRUE);
    strcat(text, (window.enabled && window.wide) ? ", 32-bit" : "");

    if (!field(text))
    {
        return FALSE;
    }

    pci_decode_memory_window((uint16_t) memory, (uint16_t) (memory >> 16), &window);
    text[0] = '\0';
    strcat(text, "Memory window: ");
    append_window(text, &window, FALSE);

    if (!field(text))
    {
        return FALSE;
    }

    pci_decode_prefetchable_window((uint16_t) prefetchable, (uint16_t) (prefetchable >> 16),
                                   prefetchable_base_upper, prefetchable_limit_upper, &window);
    text[0] = '\0';
    strcat(text, "Prefetchable window: ");
    append_window(text, &window, FALSE);
    strcat(text, (window.enabled && window.wide) ? ", 64-bit" : "");

    if (!field(text))
    {
        return FALSE;
    }

    char names[PCI_TEXT_SIZE];

    pci_format_bridge_control(control, names);
    text[0] = '\0';
    strcat(text, "Bridge control: 0x");
    append_hex(text, control, 4);
    strcat(text, " (");
    strcat(text, names);
    strcat(text, ")");

    return field(text);
}

// Prints the bus numbers and the windows of a CardBus bridge
static boolean print_cardbus(uint16_t function)
{
    uint8_t bus = (uint8_t) (function >> 8);
    uint8_t slot = (uint8_t) ((function >> 3) & 0x1F);
    uint8_t func = (uint8_t) (function & 0x07);

    uint32_t buses = pci_config_read_dword(bus, slot, func, 0x18);
    char text[PCI_TEXT_SIZE] = "Buses: PCI ";

    append_hex(text, buses & 0xFF, 2);
    strcat(text, ", CardBus ");
    append_hex(text, (buses >> 8) & 0xFF, 2);
    strcat(text, ", subordinate ");
    append_hex(text, (buses >> 16) & 0xFF, 2);

    if (!field(text))
    {
        return FALSE;
    }

    // Two memory windows from 0x1C, then two I/O windows from 0x2C
    for (uint8_t i = 0; i < 4; i++)
    {
        boolean io = i >= 2;
        uint8_t offset = (uint8_t) (0x1C + 8 * i);
        struct pci_window window;

        pci_decode_cardbus_window(pci_config_read_dword(bus, slot, func, offset),
                                  pci_config_read_dword(bus, slot, func, (uint8_t) (offset + 4)), io, &window);
        text[0] = '\0';
        strcat(text, io ? "I/O window " : "Memory window ");
        append_number(text, i % 2);
        strcat(text, ": ");
        append_window(text, &window, io);

        if (!field(text))
        {
            return FALSE;
        }
    }

    return TRUE;
}

// Adds the size of a BAR or the ROM, or that it was not read
static void append_size(char * text, boolean sized, uint64_t size, boolean io)
{
    if (!sized)
    {
        strcat(text, "size not read");
    }
    else if (io)
    {
        append_number(text, (uint32_t) size);
        strcat(text, (size == 1) ? " port" : " ports");
    }
    else
    {
        char size_text[16];

        memory_format_size(size, size_text);
        strcat(text, size_text);
    }
}

static boolean print_bar(uint8_t index, struct pci_bar * bar, uint32_t value)
{
    char text[PCI_TEXT_SIZE] = "BAR ";

    append_number(text, index);
    strcat(text, ": ");

    if (bar->kind == PCI_BAR_BAD)
    {
        strcat(text, "invalid, 0x");
        append_hex(text, value, 8);
        return field(text);
    }

    boolean io = bar->kind == PCI_BAR_IO;

    strcat(text, io ? "I/O" : "memory");

    if (bar->base == 0)
    {
        strcat(text, ", ");
        append_size(text, bar->sized, bar->size, io);
        strcat(text, ", no address");
    }
    else
    {
        strcat(text, " at ");

        if (io)
        {
            strcat(text, "0x");
            append_hex(text, (uint32_t) bar->base, 4);
        }
        else
        {
            append_address(text, bar->base);
        }

        strcat(text, ", ");
        append_size(text, bar->sized, bar->size, io);
    }

    if (bar->kind == PCI_BAR_MEMORY_32)
    {
        strcat(text, ", 32-bit");
    }
    else if (bar->kind == PCI_BAR_MEMORY_1MB)
    {
        strcat(text, ", below 1 MB");
    }
    else if (bar->kind == PCI_BAR_MEMORY_64)
    {
        strcat(text, ", 64-bit");
    }

    if (bar->prefetchable)
    {
        strcat(text, ", prefetchable");
    }

    return field(text);
}

static boolean print_rom(struct pci_rom * rom)
{
    char text[PCI_TEXT_SIZE] = "ROM: ";

    if (rom->base == 0)
    {
        append_size(text, rom->sized, rom->size, FALSE);
        strcat(text, ", no address");
    }
    else
    {
        strcat(text, "at ");
        append_address(text, rom->base);
        strcat(text, ", ");
        append_size(text, rom->sized, rom->size, FALSE);
    }

    strcat(text, rom->enabled ? ", enabled" : ", disabled");

    return field(text);
}

// Sizes and prints the BARs and the expansion ROM
static boolean print_bars(uint16_t function, uint8_t header_type, struct pci_ids_details * details)
{
    char * reason = "";
    boolean size = pci_bar_sizing_allowed(details->class_id, details->subclass_id, &reason);
    struct pci_bar_registers registers;

    pci_read_bars((uint8_t) (function >> 8), (uint8_t) ((function >> 3) & 0x1F), (uint8_t) (function & 0x07),
                  header_type, size, &registers);

    boolean any = FALSE;

    if (!size && registers.count > 0)
    {
        char text[PCI_TEXT_SIZE] = "BAR sizes: not read (";

        strcat(text, reason);
        strcat(text, ")");

        if (!field(text))
        {
            return FALSE;
        }
    }

    for (uint8_t i = 0; i < registers.count;)
    {
        struct pci_bar bar;
        boolean has_next = i + 1 < registers.count;
        uint8_t used = pci_decode_bar(registers.values[i], registers.masks[i], registers.sized, has_next,
                                      has_next ? registers.values[i + 1] : 0,
                                      has_next ? registers.masks[i + 1] : 0, &bar);

        if (bar.kind != PCI_BAR_NONE)
        {
            any = TRUE;

            if (!print_bar(i, &bar, registers.values[i]))
            {
                return FALSE;
            }
        }

        i = (uint8_t) (i + used);
    }

    if (registers.has_rom)
    {
        struct pci_rom rom;

        pci_decode_rom(registers.rom_value, registers.rom_mask, registers.sized, &rom);

        if (rom.present)
        {
            any = TRUE;

            if (!print_rom(&rom))
            {
                return FALSE;
            }
        }
    }

    return any || registers.count == 0 || field("BARs: none");
}

static boolean print_capabilities(uint16_t function)
{
    struct pci_capability_list list;
    char text[PCI_TEXT_SIZE + 64];

    pci_walk_capabilities(read_config_byte, &function, &list);

    if (list.count == 0 && list.problems == 0)
    {
        return field("Capabilities: none");
    }

    if (!field("Capabilities:"))
    {
        return FALSE;
    }

    for (uint8_t i = 0; i < list.count; i++)
    {
        struct pci_capability * capability = &list.items[i];
        char * name = pci_capability_name(capability->id);
        char details[PCI_TEXT_SIZE];

        pci_capability_details(read_config_byte, &function, capability->offset, capability->id, details);

        text[0] = '\0';
        append_hex(text, capability->offset, 2);
        strcat(text, ": ");

        if (name != NULL)
        {
            strcat(text, name);
        }
        else
        {
            strcat(text, "ID 0x");
            append_hex(text, capability->id, 2);
        }

        if (details[0] != '\0')
        {
            strcat(text, ", ");
            strcat(text, details);
        }

        if (!list_item(text))
        {
            return FALSE;
        }
    }

    if (list.problems != 0)
    {
        text[0] = '\0';
        strcat(text, (list.problems & PCI_CAPABILITY_LOOP) ? "The list loops back to 0x"
                                                            : "The list points into the header, to 0x");
        append_hex(text, list.bad_pointer, 2);
        strcat(text, "; the walk stops there");

        if (!list_item(text))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static boolean print_pci_device_details(uint16_t function, struct pci_ids_entry * entry,
                                        struct pci_ids_details * details)
{
    uint8_t bus = (uint8_t) (function >> 8);
    uint8_t slot = (uint8_t) ((function >> 3) & 0x1F);
    uint8_t func = (uint8_t) (function & 0x07);

    uint32_t command_status = pci_config_read_dword(bus, slot, func, PCI_REGISTER_COMMAND);
    uint8_t revision = (uint8_t) pci_config_read_dword(bus, slot, func, 0x08);
    uint8_t header_type = (uint8_t) (pci_config_read_dword(bus, slot, func, 0x0C) >> 16);
    uint32_t interrupt = pci_config_read_dword(bus, slot, func, 0x3C);

    if (!print_device_line(function, entry) || !print_identity(details, header_type, revision)
        || !print_registers((uint16_t) command_status, (uint16_t) (command_status >> 16), interrupt))
    {
        return FALSE;
    }

    if ((header_type & 0x7F) == PCI_HEADER_BRIDGE && !print_bridge(function))
    {
        return FALSE;
    }

    if ((header_type & 0x7F) == PCI_HEADER_CARDBUS && !print_cardbus(function))
    {
        return FALSE;
    }

    return print_bars(function, header_type, details) && print_capabilities(function);
}

void list_pci_devices(char * arguments)
{
    uint32_t switches = 0;
    char * unknown = switches_parse(arguments, "V", &switches);

    if (unknown != NULL)
    {
        command_argument_error("PCIDEVS", unknown);
        return;
    }

    boolean verbose = (switches & PCIDEVS_SWITCH_V) != 0;
    uint16_t pci_devices_count = 0;
    uint32_t position = 0;
    uint8_t names_missing = 0;

    pager_start();
    column = 0;

    while (1)
    {
        uint32_t count = pci_collect_devices(&position, PCI_LIST_BATCH_SIZE, verbose);

        if (count == 0)
        {
            break;
        }

        uint8_t result = verbose ? pci_ids_lookup_details(pci_list_entries, pci_list_details, count)
                                 : pci_ids_lookup(pci_list_entries, count);

        if (result != ISO9660_OK && !names_missing)
        {
            names_missing = 1;

            if (!pager_print("Device names are not available: ", ERROR_COLOR)
                || !pager_print((char *) iso9660_error_string(result), ERROR_COLOR)
                || !pager_println(" (" PCI_IDS_PATH ")", ERROR_COLOR))
            {
                return;
            }
        }

        for (uint32_t i = 0; i < count; i++)
        {
            if (verbose)
            {
                // A blank line between the devices
                if ((pci_devices_count + i > 0 && !new_line())
                    || !print_pci_device_details(pci_list_functions[i], &pci_list_entries[i], &pci_list_details[i]))
                {
                    return;
                }
            }
            else if (!print_pci_device(&pci_list_entries[i]))
            {
                return;
            }
        }

        pci_devices_count = (uint16_t) (pci_devices_count + count);
    }

    char line_to_print_2[32] = "PCI Devices Count: ";

    char pci_devices_count_str[12] = "";

    int_to_ascii(pci_devices_count, pci_devices_count_str);
    strcat(line_to_print_2, pci_devices_count_str);

    if (pager_println("", OUTPUT_COLOR))
    {
        pager_println(line_to_print_2, OUTPUT_COLOR);
    }
}
