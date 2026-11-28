/* DESCRIPTION: E93 C Library PCI Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "pci_libc.h"

#include "../drivers/pci.h"
#include "../fs/iso9660.h"
#include "io.h"
#include "pci_ids.h"
#include "string.h"

// Every bus, slot and function number: 256 * 32 * 8
#define PCI_FUNCTION_NUMBERS  65536

// Devices whose names are looked up with one pass over pci.ids
#define PCI_LIST_BATCH_SIZE   32

static struct pci_ids_entry pci_list_entries[PCI_LIST_BATCH_SIZE];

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

// Collects up to max devices, starting at the function number *position
// (bus << 8 | slot << 3 | function). Moves *position past the last one.
static uint32_t pci_collect_devices(uint32_t * position, struct pci_ids_entry * entries, uint32_t max)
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

        entries[count].vendor_id = vendor_id;
        entries[count].device_id = pci_config_read_word(bus, slot, func, 2);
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

static void print_pci_device(struct pci_ids_entry * entry)
{
    char vendor_hex_str[11] = "";
    char device_hex_str[11] = "";

    hex_to_ascii(entry->vendor_id, vendor_hex_str);
    hex_to_ascii(entry->device_id, device_hex_str);

    print(vendor_hex_str, OUTPUT_COLOR);
    print(":", OUTPUT_COLOR);
    print(device_hex_str, OUTPUT_COLOR);
    print(" ", OUTPUT_COLOR);

    if (entry->vendor_name[0] == '\0')
    {
        println("Unknown Vendor and Device", OUTPUT_COLOR);
        return;
    }

    print(entry->vendor_name, OUTPUT_COLOR);
    print(" ", OUTPUT_COLOR);

    if (entry->device_name[0] == '\0')
    {
        println("Unknown Device", OUTPUT_COLOR);
    }
    else
    {
        println(entry->device_name, OUTPUT_COLOR);
    }
}

void list_pci_devices(void)
{
    uint16_t pci_devices_count = 0;
    uint32_t position = 0;
    uint8_t names_missing = 0;

    while (1)
    {
        uint32_t count = pci_collect_devices(&position, pci_list_entries, PCI_LIST_BATCH_SIZE);

        if (count == 0)
        {
            break;
        }

        uint8_t result = pci_ids_lookup(pci_list_entries, count);

        if (result != ISO9660_OK && !names_missing)
        {
            names_missing = 1;
            print("Device names are not available: ", ERROR_COLOR);
            print((char *) iso9660_error_string(result), ERROR_COLOR);
            println(" (" PCI_IDS_PATH ")", ERROR_COLOR);
        }

        for (uint32_t i = 0; i < count; i++)
        {
            print_pci_device(&pci_list_entries[i]);
        }

        pci_devices_count += count;
    }

    char line_to_print_2[32] = "PCI Devices Count: ";

    char pci_devices_count_str[12] = "";

    int_to_ascii(pci_devices_count, pci_devices_count_str);
    strcat(line_to_print_2, pci_devices_count_str);

    println("", OUTPUT_COLOR);
    println(line_to_print_2, OUTPUT_COLOR);
}
