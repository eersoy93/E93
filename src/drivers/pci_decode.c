/* DESCRIPTION: E93 PCI Configuration Space Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "pci_decode.h"

#include <stddef.h>

// The capability IDs, from the PCI Code and ID Assignment Specification
#define CAPABILITY_POWER_MANAGEMENT  0x01
#define CAPABILITY_AGP               0x02
#define CAPABILITY_MSI               0x05
#define CAPABILITY_PCI_X             0x07
#define CAPABILITY_VENDOR            0x09
#define CAPABILITY_BRIDGE_SUBSYSTEM  0x0D
#define CAPABILITY_PCI_EXPRESS       0x10
#define CAPABILITY_MSI_X             0x11

// Adds the text to the end of the text in the buffer, as much as fits
static void add_text(char text[PCI_TEXT_SIZE], const char * addition)
{
    uint16_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    while (*addition != '\0' && length < PCI_TEXT_SIZE - 1)
    {
        text[length++] = *addition++;
    }

    text[length] = '\0';
}

// Adds the value in upper case hex digits, digits of them
static void append_hex(char text[PCI_TEXT_SIZE], uint32_t value, uint8_t digits)
{
    static const char hex_digits[] = "0123456789ABCDEF";
    char hex[9];

    for (uint8_t i = 0; i < digits; i++)
    {
        hex[digits - 1 - i] = hex_digits[(value >> (4 * i)) & 0x0F];
    }

    hex[digits] = '\0';
    add_text(text, hex);
}

static void append_number(char text[PCI_TEXT_SIZE], uint32_t value)
{
    char digits[11];
    uint8_t count = 0;

    do
    {
        digits[count++] = (char) ('0' + value % 10);
        value /= 10;
    }
    while (value != 0);

    char number[11];

    for (uint8_t i = 0; i < count; i++)
    {
        number[i] = digits[count - 1 - i];
    }

    number[count] = '\0';
    add_text(text, number);
}

// Adds ", " unless the text is empty, then the name
static void append_item(char text[PCI_TEXT_SIZE], const char * name)
{
    if (text[0] != '\0')
    {
        add_text(text, ", ");
    }

    add_text(text, name);
}

// Adds the names of the set bits of the value; names[bit] is NULL for the
// bits without a name
static void append_bit_names(char text[PCI_TEXT_SIZE], uint16_t value, const char * const names[16])
{
    for (uint8_t bit = 0; bit < 16; bit++)
    {
        if ((value & (1 << bit)) && names[bit] != NULL)
        {
            append_item(text, names[bit]);
        }
    }
}

// Returns the lowest set bit of the value, which is the size of a BAR from
// the address bits that it read back; 0 for no bits
static uint64_t lowest_bit(uint64_t value)
{
    return value & (~value + 1);
}

char * pci_header_type_name(uint8_t header_type)
{
    switch (header_type & 0x7F)
    {
        case PCI_HEADER_DEVICE:
            return "device";
        case PCI_HEADER_BRIDGE:
            return "PCI-to-PCI bridge";
        case PCI_HEADER_CARDBUS:
            return "CardBus bridge";
        default:
            return NULL;
    }
}

uint8_t pci_bar_count(uint8_t header_type)
{
    switch (header_type & 0x7F)
    {
        case PCI_HEADER_DEVICE:
            return 6;
        case PCI_HEADER_BRIDGE:
            return 2;
        case PCI_HEADER_CARDBUS:
            return 1;
        default:
            return 0;
    }
}

uint8_t pci_rom_offset(uint8_t header_type)
{
    switch (header_type & 0x7F)
    {
        case PCI_HEADER_DEVICE:
            return 0x30;
        case PCI_HEADER_BRIDGE:
            return 0x38;
        default:
            return 0;
    }
}

boolean pci_bar_sizing_allowed(uint8_t class_id, uint8_t subclass_id, char ** reason)
{
    if (class_id == 0x06 && subclass_id == 0x00)
    {
        *reason = "host bridge";
        return FALSE;
    }

    if (class_id == 0x0C && subclass_id == 0x03)
    {
        *reason = "USB controller, the BIOS may use it";
        return FALSE;
    }

    return TRUE;
}

uint8_t pci_decode_bar(uint32_t value, uint32_t mask, boolean sized, boolean has_next, uint32_t next_value,
                       uint32_t next_mask, struct pci_bar * bar)
{
    bar->kind = PCI_BAR_NONE;
    bar->prefetchable = FALSE;
    bar->sized = sized;
    bar->base = 0;
    bar->size = 0;

    // An unimplemented BAR reads 0, and keeps reading 0 after all ones
    if ((sized && mask == 0) || (!sized && value == 0))
    {
        bar->sized = FALSE;
        return 1;
    }

    if (value & 0x01)
    {
        // I/O space: bit 1 is reserved. Devices that decode only 16 bits
        // read 0 in the upper half of the mask, which the lowest bit of the
        // address bits does not mind.
        if (value & 0x02)
        {
            bar->kind = PCI_BAR_BAD;
            bar->sized = FALSE;
            return 1;
        }

        bar->kind = PCI_BAR_IO;
        bar->base = value & 0xFFFFFFFC;
        bar->size = sized ? lowest_bit(mask & 0xFFFFFFFC) : 0;

        if (sized && bar->size == 0)
        {
            bar->kind = PCI_BAR_NONE;
            bar->sized = FALSE;
        }

        return 1;
    }

    bar->prefetchable = (value & 0x08) != 0;

    switch ((value >> 1) & 0x03)
    {
        case 0:
            bar->kind = PCI_BAR_MEMORY_32;
            break;
        case 1:
            bar->kind = PCI_BAR_MEMORY_1MB;
            break;
        case 2:
            bar->kind = PCI_BAR_MEMORY_64;
            break;
        default:
            bar->kind = PCI_BAR_BAD;
            bar->sized = FALSE;
            return 1;
    }

    uint64_t address = value & 0xFFFFFFF0;
    uint64_t address_mask = mask & 0xFFFFFFF0;
    uint8_t used = 1;

    if (bar->kind == PCI_BAR_MEMORY_64)
    {
        if (!has_next)
        {
            bar->kind = PCI_BAR_BAD;
            bar->sized = FALSE;
            return 1;
        }

        address |= (uint64_t) next_value << 32;
        address_mask |= (uint64_t) next_mask << 32;
        used = 2;
    }

    bar->base = address;
    bar->size = sized ? lowest_bit(address_mask) : 0;

    if (sized && bar->size == 0)
    {
        // The type bits are there, but no address bits: not implemented
        bar->kind = PCI_BAR_NONE;
        bar->sized = FALSE;
        bar->prefetchable = FALSE;
    }

    return used;
}

void pci_decode_rom(uint32_t value, uint32_t mask, boolean sized, struct pci_rom * rom)
{
    rom->base = value & 0xFFFFF800;
    rom->enabled = (value & 0x01) != 0;
    rom->sized = sized;
    rom->size = sized ? (uint32_t) lowest_bit(mask & 0xFFFFF800) : 0;
    rom->present = sized ? (rom->size != 0) : (rom->base != 0);

    if (!rom->present)
    {
        rom->sized = FALSE;
        rom->enabled = FALSE;
        rom->base = 0;
    }
}

void pci_decode_io_window(uint8_t base, uint8_t limit, uint16_t base_upper, uint16_t limit_upper,
                          struct pci_window * window)
{
    // The low four bits tell the decoding: 0 for 16 bits, 1 for 32 bits.
    // The window has 4 KB steps.
    window->wide = (base & 0x0F) == 0x01;
    window->first = (uint64_t) (base & 0xF0) << 8;
    window->last = ((uint64_t) (limit & 0xF0) << 8) | 0x0FFF;

    if (window->wide)
    {
        window->first |= (uint64_t) base_upper << 16;
        window->last |= (uint64_t) limit_upper << 16;
    }

    // Address bits that are all 0 give a window at port 0: no window
    window->enabled = (window->first != 0 || (window->last >> 12) != 0) && window->first <= window->last;
}

void pci_decode_memory_window(uint16_t base, uint16_t limit, struct pci_window * window)
{
    // Bits 15-4 are bits 31-20 of the address: the window has 1 MB steps
    window->wide = FALSE;
    window->first = (uint64_t) (base & 0xFFF0) << 16;
    window->last = ((uint64_t) (limit & 0xFFF0) << 16) | 0xFFFFF;
    window->enabled = (window->first != 0 || (window->last >> 20) != 0) && window->first <= window->last;
}

void pci_decode_prefetchable_window(uint16_t base, uint16_t limit, uint32_t base_upper, uint32_t limit_upper,
                                    struct pci_window * window)
{
    pci_decode_memory_window(base, limit, window);

    // The low four bits: 0 for 32-bit, 1 for 64-bit addresses
    window->wide = (base & 0x0F) == 0x01;

    if (window->wide)
    {
        window->first |= (uint64_t) base_upper << 32;
        window->last |= (uint64_t) limit_upper << 32;
        window->enabled = (window->first != 0 || (window->last >> 20) != 0) && window->first <= window->last;
    }
}

void pci_decode_cardbus_window(uint32_t base, uint32_t limit, boolean io, struct pci_window * window)
{
    if (io)
    {
        // 4-byte steps; bit 0 of the base tells whether all 32 bits are
        // decoded, otherwise only the low 16
        window->wide = (base & 0x01) != 0;
        window->first = base & 0xFFFFFFFC;
        window->last = (limit & 0xFFFFFFFC) | 0x03;

        if (!window->wide)
        {
            window->first &= 0xFFFF;
            window->last &= 0xFFFF;
        }
    }
    else
    {
        // 4 KB steps
        window->wide = FALSE;
        window->first = base & 0xFFFFF000;
        window->last = (limit & 0xFFFFF000) | 0x0FFF;
    }

    // Address bits that are all 0 give a window at address 0: no window
    window->enabled = (window->first != 0 || (window->last >> (io ? 2 : 12)) != 0)
                      && window->first <= window->last;
}

void pci_format_command(uint16_t command, char text[PCI_TEXT_SIZE])
{
    static const char * const names[16] = {
        "I/O", "memory", "bus master", "special cycles", "memory write and invalidate", "VGA palette snoop",
        "parity error response", "stepping", "SERR#", "fast back-to-back", "interrupts disabled",
        NULL, NULL, NULL, NULL, NULL
    };

    text[0] = '\0';
    append_bit_names(text, command, names);

    if (text[0] == '\0')
    {
        add_text(text, "none");
    }
}

void pci_format_status(uint16_t status, char text[PCI_TEXT_SIZE])
{
    static const char * const names[16] = {
        NULL, NULL, NULL, "interrupt pending", "capabilities", "66 MHz", "UDF", "fast back-to-back",
        "master data parity error", NULL, NULL, "signaled target abort", "received target abort",
        "received master abort", "signaled system error", "detected parity error"
    };
    static const char * const devsel[4] = {
        "DEVSEL fast", "DEVSEL medium", "DEVSEL slow", "DEVSEL reserved"
    };

    text[0] = '\0';
    append_bit_names(text, status, names);
    append_item(text, devsel[(status >> 9) & 0x03]);
}

void pci_format_bridge_control(uint16_t control, char text[PCI_TEXT_SIZE])
{
    static const char * const names[16] = {
        "parity error response", "SERR#", "ISA", "VGA", "VGA 16-bit decode", "master abort mode",
        "secondary bus reset", "fast back-to-back", "primary discard timeout", "secondary discard timeout",
        "discard timer status", "discard timer SERR#", NULL, NULL, NULL, NULL
    };

    text[0] = '\0';
    append_bit_names(text, control, names);

    if (text[0] == '\0')
    {
        add_text(text, "none");
    }
}

char * pci_interrupt_pin_name(uint8_t pin)
{
    static char * const names[4] = {"INTA#", "INTB#", "INTC#", "INTD#"};

    if (pin == 0)
    {
        return NULL;
    }

    if (pin > 4)
    {
        return "an invalid pin";
    }

    return names[pin - 1];
}

void pci_walk_capabilities(pci_config_reader read, void * context, struct pci_capability_list * list)
{
    list->count = 0;
    list->problems = 0;
    list->bad_pointer = 0;

    uint16_t status = (uint16_t) (read(context, PCI_REGISTER_STATUS)
                                  | (read(context, PCI_REGISTER_STATUS + 1) << 8));

    if (!(status & PCI_STATUS_CAPABILITIES))
    {
        return;
    }

    uint8_t header_type = read(context, PCI_REGISTER_HEADER_TYPE) & 0x7F;
    uint8_t pointer_offset;

    if (header_type == PCI_HEADER_DEVICE || header_type == PCI_HEADER_BRIDGE)
    {
        pointer_offset = PCI_REGISTER_CAPABILITIES;
    }
    else if (header_type == PCI_HEADER_CARDBUS)
    {
        pointer_offset = PCI_REGISTER_CARDBUS_CAPABILITIES;
    }
    else
    {
        return;
    }

    // One bit for each dword after the header, set when a capability there
    // has been read
    uint32_t seen[2] = {0, 0};
    uint8_t pointer = read(context, pointer_offset);

    // Each capability takes at least a dword, so a list without a loop
    // ends within PCI_CAPABILITIES_MAX steps
    for (uint8_t step = 0; step <= PCI_CAPABILITIES_MAX && pointer != 0; step++)
    {
        uint8_t offset = pointer & 0xFC;

        if (offset < PCI_HEADER_SIZE)
        {
            list->problems |= PCI_CAPABILITY_BAD_POINTER;
            list->bad_pointer = pointer;
            return;
        }

        uint8_t index = (uint8_t) ((offset - PCI_HEADER_SIZE) / 4);

        if (seen[index / 32] & ((uint32_t) 1 << (index % 32)))
        {
            list->problems |= PCI_CAPABILITY_LOOP;
            list->bad_pointer = pointer;
            return;
        }

        seen[index / 32] |= (uint32_t) 1 << (index % 32);

        list->items[list->count].offset = offset;
        list->items[list->count].id = read(context, offset);
        list->count++;

        pointer = read(context, (uint8_t) (offset + 1));
    }
}

char * pci_capability_name(uint8_t id)
{
    static char * const names[] = {
        NULL,                               // 0x00
        "Power Management",                 // 0x01
        "AGP",                              // 0x02
        "VPD",                              // 0x03
        "Slot Identification",              // 0x04
        "MSI",                              // 0x05
        "CompactPCI Hot Swap",              // 0x06
        "PCI-X",                            // 0x07
        "HyperTransport",                   // 0x08
        "Vendor Specific",                  // 0x09
        "Debug Port",                       // 0x0A
        "CompactPCI Central Resource Control",  // 0x0B
        "PCI Hot-Plug",                     // 0x0C
        "Bridge Subsystem Vendor ID",       // 0x0D
        "AGP 8x",                           // 0x0E
        "Secure Device",                    // 0x0F
        "PCI Express",                      // 0x10
        "MSI-X",                            // 0x11
        "SATA Data/Index Configuration",    // 0x12
        "Advanced Features",                // 0x13
        "Enhanced Allocation",              // 0x14
        "Flattening Portal Bridge",         // 0x15
    };

    if (id >= sizeof(names) / sizeof(names[0]))
    {
        return NULL;
    }

    return names[id];
}

// Returns the 16-bit register at the offset, or 0 if it is past the end of
// the configuration space
static uint16_t read_word(pci_config_reader read, void * context, uint16_t offset)
{
    if (offset + 1 >= PCI_CONFIG_SIZE)
    {
        return 0;
    }

    return (uint16_t) (read(context, (uint8_t) offset) | (read(context, (uint8_t) (offset + 1)) << 8));
}

static void power_management_details(pci_config_reader read, void * context, uint8_t offset,
                                     char text[PCI_TEXT_SIZE])
{
    uint16_t capabilities = read_word(read, context, (uint16_t) (offset + 2));
    uint16_t control = read_word(read, context, (uint16_t) (offset + 4));
    uint8_t version = capabilities & 0x07;

    // Version 1 is PCI PM 1.0, 2 is 1.1 and 3 is 1.2
    if (version >= 1 && version <= 3)
    {
        add_text(text, "version 1.");
        append_number(text, version - 1);
    }
    else
    {
        add_text(text, "version ");
        append_number(text, version);
    }

    if (capabilities & 0x0200)
    {
        add_text(text, ", D1");
    }

    if (capabilities & 0x0400)
    {
        add_text(text, ", D2");
    }

    add_text(text, ", now D");
    append_number(text, control & 0x03);
}

static void agp_details(pci_config_reader read, void * context, uint8_t offset, char text[PCI_TEXT_SIZE])
{
    uint8_t version = (uint8_t) read_word(read, context, (uint16_t) (offset + 2));
    uint16_t status = read_word(read, context, (uint16_t) (offset + 4));

    add_text(text, "version ");
    append_number(text, (version >> 4) & 0x0F);
    add_text(text, ".");
    append_number(text, version & 0x0F);

    // In the AGP 3.0 mode (bit 3), the rate bits are 4x and 8x
    static char * const rates[3] = {"1x", "2x", "4x"};
    static char * const rates_3[3] = {"4x", "8x", NULL};
    char * const * names = (status & 0x08) ? rates_3 : rates;
    boolean first = TRUE;

    for (uint8_t bit = 0; bit < 3; bit++)
    {
        if ((status & (1 << bit)) && names[bit] != NULL)
        {
            add_text(text, first ? ", rates " : " ");
            add_text(text, names[bit]);
            first = FALSE;
        }
    }
}

static void msi_details(pci_config_reader read, void * context, uint8_t offset, char text[PCI_TEXT_SIZE])
{
    uint16_t control = read_word(read, context, (uint16_t) (offset + 2));
    uint32_t vectors = (uint32_t) 1 << ((control >> 1) & 0x07);

    // Values above 5 (32 vectors) are reserved
    if (((control >> 1) & 0x07) > 5)
    {
        add_text(text, "reserved vector count");
    }
    else
    {
        append_number(text, vectors);
        add_text(text, (vectors == 1) ? " vector" : " vectors");
    }

    add_text(text, (control & 0x0080) ? ", 64-bit" : ", 32-bit");

    if (control & 0x0100)
    {
        add_text(text, ", maskable");
    }

    add_text(text, (control & 0x0001) ? ", enabled" : ", disabled");
}

static void msi_x_details(pci_config_reader read, void * context, uint8_t offset, char text[PCI_TEXT_SIZE])
{
    uint16_t control = read_word(read, context, (uint16_t) (offset + 2));
    uint16_t table = read_word(read, context, (uint16_t) (offset + 4));
    uint32_t vectors = (uint32_t) (control & 0x07FF) + 1;

    append_number(text, vectors);
    add_text(text, (vectors == 1) ? " vector" : " vectors");
    add_text(text, ", table in BAR ");
    append_number(text, table & 0x07);
    add_text(text, (control & 0x8000) ? ", enabled" : ", disabled");
}

static void pci_x_details(pci_config_reader read, void * context, uint8_t offset, char text[PCI_TEXT_SIZE])
{
    uint16_t status_high = read_word(read, context, (uint16_t) (offset + 6));

    add_text(text, (status_high & 0x0001) ? "64-bit" : "32-bit");

    if (status_high & 0x0002)
    {
        add_text(text, ", 133 MHz");
    }
}

static void pci_express_details(pci_config_reader read, void * context, uint8_t offset, char text[PCI_TEXT_SIZE])
{
    static char * const types[16] = {
        "endpoint", "legacy endpoint", NULL, NULL, "root port", "upstream switch port", "downstream switch port",
        "PCI Express-to-PCI bridge", "PCI-to-PCI Express bridge", "root complex integrated endpoint",
        "root complex event collector", NULL, NULL, NULL, NULL, NULL
    };
    static char * const speeds[6] = {NULL, "2.5", "5", "8", "16", "32"};

    uint16_t capabilities = read_word(read, context, (uint16_t) (offset + 2));
    uint8_t type = (capabilities >> 4) & 0x0F;

    if (types[type] != NULL)
    {
        add_text(text, types[type]);
    }
    else
    {
        add_text(text, "type ");
        append_number(text, type);
    }

    add_text(text, ", version ");
    append_number(text, capabilities & 0x0F);

    // Root complex parts have no link
    if (type == 9 || type == 10)
    {
        return;
    }

    uint16_t link_status = read_word(read, context, (uint16_t) (offset + 0x12));
    uint8_t speed = link_status & 0x0F;
    uint8_t width = (link_status >> 4) & 0x3F;

    if (width != 0)
    {
        add_text(text, ", link x");
        append_number(text, width);

        if (speed < 6 && speeds[speed] != NULL)
        {
            add_text(text, " ");
            add_text(text, speeds[speed]);
            add_text(text, " GT/s");
        }
    }
}

void pci_capability_details(pci_config_reader read, void * context, uint8_t offset, uint8_t id,
                            char text[PCI_TEXT_SIZE])
{
    text[0] = '\0';

    switch (id)
    {
        case CAPABILITY_POWER_MANAGEMENT:
            power_management_details(read, context, offset, text);
            break;
        case CAPABILITY_AGP:
            agp_details(read, context, offset, text);
            break;
        case CAPABILITY_MSI:
            msi_details(read, context, offset, text);
            break;
        case CAPABILITY_PCI_X:
            pci_x_details(read, context, offset, text);
            break;
        case CAPABILITY_VENDOR:
            append_number(text, read_word(read, context, (uint16_t) (offset + 2)) & 0xFF);
            add_text(text, " bytes");
            break;
        case CAPABILITY_BRIDGE_SUBSYSTEM:
            add_text(text, "subsystem ");
            append_hex(text, read_word(read, context, (uint16_t) (offset + 4)), 4);
            add_text(text, ":");
            append_hex(text, read_word(read, context, (uint16_t) (offset + 6)), 4);
            break;
        case CAPABILITY_PCI_EXPRESS:
            pci_express_details(read, context, offset, text);
            break;
        case CAPABILITY_MSI_X:
            msi_x_details(read, context, offset, text);
            break;
        default:
            break;
    }
}
