/* DESCRIPTION: E93 C Library Memory Information Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "mem_libc.h"

#include "../drivers/ramdisk.h"
#include "../kernel/command_service.h"
#include "io.h"
#include "memory.h"
#include "pager.h"
#include "string.h"
#include "switches.h"

#include <stddef.h>

// The parts of the kernel image, defined in link.ld, and the stack, in
// the BSS (shell_entry.asm)
extern uint8_t kernel_start[];
extern uint8_t kernel_rodata_start[];
extern uint8_t kernel_data_start[];
extern uint8_t kernel_end[];
extern uint8_t kernel_stack[];
extern uint8_t kernel_stack_end[];

// Kept in the BSS, so that it stays after the boot loader's memory is used
static struct memory_map memory_map;

void memory_init(uint32_t map_address, uint32_t map_length, boolean has_sizes, uint32_t lower_kb,
                 uint32_t upper_kb)
{
    uint32_t problems = 0;
    boolean have_map = FALSE;

    memory_map.source = MEMORY_SOURCE_NONE;
    memory_map.problems = 0;
    memory_map.entry_count = 0;
    memory_map.count = 0;

    // A map that would wrap around the end of the address space is wrong
    if (map_address != 0 && map_length != 0 && map_address + map_length > map_address)
    {
        memory_map_read(&memory_map, (const uint8_t *) map_address, map_length);
        have_map = memory_map_available(&memory_map, 0, MEMORY_4_GB) != 0;

        if (!have_map)
        {
            problems = memory_map.problems | MEMORY_PROBLEM_NO_RAM;
        }
    }

    if (!have_map && has_sizes)
    {
        memory_map_from_sizes(&memory_map, lower_kb, upper_kb);
        memory_map.problems |= problems;
    }

    memory_heap_end = memory_heap_limit(&memory_map, (uint32_t) kernel_start, (uint32_t) kernel_end);
}

struct memory_map * memory_get_map(void)
{
    return &memory_map;
}

// Prints the text after spaces, so that it ends at the width
static boolean print_right(char * text, uint16_t width)
{
    for (uint16_t length = strlen(text); length < width; length++)
    {
        if (!pager_print(" ", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    return pager_print(text, OUTPUT_COLOR);
}

static boolean print_left(char * text, uint16_t width)
{
    if (!pager_print(text, OUTPUT_COLOR))
    {
        return FALSE;
    }

    for (uint16_t length = strlen(text); length < width; length++)
    {
        if (!pager_print(" ", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static boolean print_size(uint64_t bytes)
{
    char text[16] = "";

    memory_format_size(bytes, text);
    return pager_print(text, OUTPUT_COLOR);
}

// Prints a line of MEM: the label, the KB and, from 1 MB on, the size in
// a larger unit
static boolean print_kb_line(char * label, uint32_t kb, char * comment)
{
    char text[12] = "";

    int_to_ascii((int32_t) kb, text);

    if (!print_left(label, 16) || !print_right(text, 7) || !pager_print(" KB", OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (kb >= 1024 && (!pager_print(" (", OUTPUT_COLOR) || !print_size((uint64_t) kb * 1024)
                       || !pager_print(")", OUTPUT_COLOR)))
    {
        return FALSE;
    }

    if (comment != NULL && (!pager_print(" ", OUTPUT_COLOR) || !pager_print(comment, OUTPUT_COLOR)))
    {
        return FALSE;
    }

    return pager_println("", OUTPUT_COLOR);
}

// The heap, from the end of the kernel image or after the boot modules
static uint32_t heap_start(void)
{
    return (memory_heap_start != 0) ? memory_heap_start : (uint32_t) kernel_end;
}

static uint32_t heap_next(void)
{
    return (free_memory_address != 0) ? free_memory_address : heap_start();
}

// The bit of /V from switches_parse()
#define MEM_SWITCH_V 0x01

void memory_command(char * arguments)
{
    uint32_t switches = 0;
    char * unknown = switches_parse(arguments, "V", &switches);

    if (unknown != NULL)
    {
        command_argument_error("MEM", unknown);
        return;
    }

    // MEM /V shows the same as MEMMAP
    if (switches & MEM_SWITCH_V)
    {
        memory_map_command();
        return;
    }

    struct memory_usage usage;

    memory_usage_count(&memory_map, (uint32_t) kernel_start, (uint32_t) kernel_end, heap_start(), heap_next(),
                       memory_heap_end, &usage);

    pager_start();

    if (memory_map.source == MEMORY_SOURCE_NONE)
    {
        if (!pager_println("The boot loader gave no memory information.", OUTPUT_COLOR))
        {
            return;
        }
    }
    else if (!print_kb_line("Total memory:", usage.total_kb, NULL)
             || !print_kb_line("  Below 1 MB:", usage.low_kb, NULL)
             || !print_kb_line("  From 1 MB up:", usage.total_kb - usage.low_kb, NULL))
    {
        return;
    }

    // A blank line between the groups of lines
    if (!pager_println("", OUTPUT_COLOR) || !print_kb_line("Used memory:", usage.used_kb, NULL)
        || !print_kb_line("  Kernel image:", usage.kernel_kb, "(code, data, BSS and stack)")
        || !print_kb_line("  Boot modules:", usage.modules_kb,
                          (ramdisk_size() != 0) ? "(the shell and the RAM disk)" : "(the shell)")
        || !print_kb_line("  Kernel heap:", usage.heap_kb, "(given by kmalloc)"))
    {
        return;
    }

    if (memory_map.source != MEMORY_SOURCE_NONE
        && (!pager_println("", OUTPUT_COLOR) || !print_kb_line("Free memory:", usage.free_kb, NULL)
            || !print_kb_line("  For the heap:", usage.heap_free_kb, NULL)))
    {
        return;
    }

    if (usage.above_4gb != 0)
    {
        if (pager_println("", OUTPUT_COLOR) && pager_print("Above 4 GB:     ", OUTPUT_COLOR)
            && print_size(usage.above_4gb))
        {
            pager_println(", not in Total: E93 cannot use it without PAE", OUTPUT_COLOR);
        }
    }
}

// The type of a range, as MEMMAP shows it
static boolean print_type(uint32_t type)
{
    char * name = memory_type_name(type);

    if (name != NULL)
    {
        return pager_print(name, OUTPUT_COLOR);
    }

    char text[12] = "";

    if (type <= 0x7FFFFFFF)
    {
        int_to_ascii((int32_t) type, text);
    }
    else
    {
        hex_to_ascii(type, text);
    }

    return pager_print("Unknown (type ", OUTPUT_COLOR) && pager_print(text, OUTPUT_COLOR)
           && pager_print(")", OUTPUT_COLOR);
}

// Prints "0x...-0x..." for the bytes from start up to end; for an empty
// range, only the start
static boolean print_address_range(uint64_t start, uint64_t end, uint8_t digits)
{
    char text[19] = "";

    memory_format_hex(start, digits, text);

    if (!pager_print(text, OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (end <= start)
    {
        return TRUE;
    }

    memory_format_hex(end - 1, digits, text);
    return pager_print("-", OUTPUT_COLOR) && pager_print(text, OUTPUT_COLOR);
}

// A line of the kernel image: the label, the range and its size
static boolean print_image_line(char * label, uint32_t start, uint32_t end, char * comment)
{
    if (!print_left(label, 18) || !print_address_range(start, end, 8) || !pager_print(", ", OUTPUT_COLOR)
        || !print_size(end - start))
    {
        return FALSE;
    }

    if (comment != NULL && !pager_print(comment, OUTPUT_COLOR))
    {
        return FALSE;
    }

    return pager_println("", OUTPUT_COLOR);
}

static boolean print_ranges(uint8_t digits)
{
    int32_t kernel_range = memory_map_find(&memory_map, (uint32_t) kernel_start);

    // The heading, in the variable color; the address column is as wide as
    // "0x...-0x..."
    if (!pager_print("  ", OUTPUT_COLOR) || !pager_print("Address Range", VARIABLE_COLOR))
    {
        return FALSE;
    }

    for (uint16_t length = strlen("Address Range"); length < 2 * (2 + digits) + 1; length++)
    {
        if (!pager_print(" ", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    if (!pager_print("        Size", VARIABLE_COLOR) || !pager_print("  ", OUTPUT_COLOR)
        || !pager_println("Type", VARIABLE_COLOR))
    {
        return FALSE;
    }

    for (uint32_t i = 0; i < memory_map.count; i++)
    {
        struct memory_range * range = &memory_map.ranges[i];
        char size[16] = "";

        memory_format_size(range->length, size);

        if (!pager_print("  ", OUTPUT_COLOR)
            || !print_address_range(range->base, memory_range_end(range), digits)
            || !print_right(size, 12) || !pager_print("  ", OUTPUT_COLOR) || !print_type(range->type))
        {
            return FALSE;
        }

        if ((int32_t) i == kernel_range && !pager_print(", has E93", OUTPUT_COLOR))
        {
            return FALSE;
        }

        if (!pager_println("", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    return TRUE;
}

// What memory_map_read() has found wrong in the BIOS map
static char * problem_notes[] = {
    "An entry has a size below 20 bytes; it and the ones after it are left out.",
    "The last entry goes past the end of the map; it is left out.",
    "The map has more than 32 entries; the others are left out.",
    "Entries of 0 bytes are left out.",
    "Entries that go past the 64-bit address space are cut at its end.",
    "The entries were out of order; they are sorted.",
    "Entries overlap; overlapping parts get the type that is not available RAM.",
    "The map has no available RAM; the sizes from the BIOS are used instead.",
    "The BIOS gives more than 640 KB below 1 MB; 640 KB is used."
};

#define PROBLEM_NOTE_COUNT (sizeof(problem_notes) / sizeof(problem_notes[0]))

static boolean print_problems(void)
{
    for (uint32_t i = 0; i < PROBLEM_NOTE_COUNT; i++)
    {
        if ((memory_map.problems & ((uint32_t) 1 << i)) != 0
            && (!pager_print("Note: ", WARNING_COLOR) || !pager_println(problem_notes[i], WARNING_COLOR)))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static boolean print_source(void)
{
    char text[12] = "";

    if (memory_map.source == MEMORY_SOURCE_BIOS_MAP)
    {
        int_to_ascii((int32_t) memory_map.entry_count, text);
        return pager_print("BIOS memory map (INT 15h, E820h) from the boot loader, ", OUTPUT_COLOR)
               && pager_print(text, OUTPUT_COLOR) && pager_println(" entries:", OUTPUT_COLOR);
    }

    if (memory_map.problems & MEMORY_PROBLEM_NO_RAM)
    {
        return pager_println("Memory from the sizes that the BIOS gives:", OUTPUT_COLOR);
    }

    return pager_println("No BIOS memory map; memory from the sizes that the BIOS gives:", OUTPUT_COLOR);
}

static boolean print_kernel(void)
{
    uint32_t start = (uint32_t) kernel_start;
    uint32_t end = (uint32_t) kernel_end;
    uint32_t next = heap_next();

    if (!print_image_line("E93 kernel image:", start, end, NULL)
        || !print_image_line("  Code:", start, (uint32_t) kernel_rodata_start, NULL)
        || !print_image_line("  Read-only data:", (uint32_t) kernel_rodata_start, (uint32_t) kernel_data_start,
                             NULL)
        || !print_image_line("  Data and BSS:", (uint32_t) kernel_data_start, end, NULL)
        || !print_image_line("  Stack:", (uint32_t) kernel_stack, (uint32_t) kernel_stack_end, ", in the BSS"))
    {
        return FALSE;
    }

    // The boot modules (the shell's ELF file and the RAM disk) that the
    // boot loader put after the kernel image, up to the next 4 KB; the
    // heap starts there
    uint32_t start_of_heap = heap_start();

    if (start_of_heap > end && !print_image_line("Boot modules:", end, start_of_heap,
                                                 (ramdisk_size() != 0) ? ", the shell and the RAM disk" : ", the shell"))
    {
        return FALSE;
    }

    if (memory_heap_end <= end)
    {
        return pager_println("Kernel heap:      none: the kernel is not in available RAM", OUTPUT_COLOR);
    }

    if (memory_heap_end <= start_of_heap)
    {
        return pager_println("Kernel heap:      none: the boot modules fill the RAM", OUTPUT_COLOR);
    }

    return print_left("Kernel heap:", 18) && print_address_range(start_of_heap, memory_heap_end, 8)
           && pager_print(", ", OUTPUT_COLOR) && print_size(next - start_of_heap)
           && pager_println(" given", OUTPUT_COLOR);
}

void memory_map_command(void)
{
    pager_start();

    if (memory_map.source == MEMORY_SOURCE_NONE)
    {
        if (!pager_println("The boot loader gave no memory information.", OUTPUT_COLOR))
        {
            return;
        }
    }
    else
    {
        // 64-bit addresses only when a range goes past 4 GB
        uint8_t digits = 8;

        for (uint32_t i = 0; i < memory_map.count; i++)
        {
            if (memory_range_end(&memory_map.ranges[i]) > MEMORY_4_GB)
            {
                digits = 16;
            }
        }

        // A blank line between the first line and the table
        if (!print_source() || !pager_println("", OUTPUT_COLOR) || !print_ranges(digits) || !print_problems())
        {
            return;
        }
    }

    // A blank line between the memory map and the kernel image
    if (pager_println("", OUTPUT_COLOR))
    {
        print_kernel();
    }
}
