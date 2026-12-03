/* DESCRIPTION: E93 C Library Memory Map Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "memory_map.h"

#include "string.h"

#include <stddef.h>

// Ranges end at most here, so that base + length never wraps around
#define MEMORY_LAST_ADDRESS 0xFFFFFFFFFFFFFFFFULL

// The heap ends at most at the last page of the 32-bit address space
#define MEMORY_HEAP_HIGHEST_END 0xFFFFF000

static const char hex_digits[] = "0123456789ABCDEF";

// The map is little endian, and its entries need not be aligned
static uint32_t read_32(const uint8_t * bytes)
{
    return (uint32_t) bytes[0] | ((uint32_t) bytes[1] << 8) | ((uint32_t) bytes[2] << 16)
           | ((uint32_t) bytes[3] << 24);
}

static uint64_t read_64(const uint8_t * bytes)
{
    return (uint64_t) read_32(bytes) | ((uint64_t) read_32(bytes + 4) << 32);
}

uint64_t memory_range_end(struct memory_range * range)
{
    return range->base + range->length;
}

// Where two entries overlap, the type that is less safe to use as RAM
// wins: available RAM is the weakest claim, bad memory the strongest
static uint8_t type_rank(uint32_t type)
{
    switch (type)
    {
        case MEMORY_TYPE_AVAILABLE:
            return 0;
        case MEMORY_TYPE_ACPI:
            return 1;
        case MEMORY_TYPE_ACPI_NVS:
            return 3;
        case MEMORY_TYPE_BAD:
            return 4;
        default:
            return 2;   // Reserved, and the types that E93 does not know
    }
}

// Puts the address into the sorted list of count boundaries, if it is not
// there yet; returns the new count
static uint32_t add_boundary(uint64_t boundaries[], uint32_t count, uint64_t address)
{
    uint32_t i = count;

    while (i > 0 && boundaries[i - 1] > address)
    {
        i--;
    }

    if (i > 0 && boundaries[i - 1] == address)
    {
        return count;
    }

    for (uint32_t j = count; j > i; j--)
    {
        boundaries[j] = boundaries[j - 1];
    }

    boundaries[i] = address;
    return count + 1;
}

// Makes the ranges of the map from the entries, in any order and maybe
// overlapping. Every boundary of an entry starts a new piece; each piece
// gets the strongest type of the entries over it, and pieces next to each
// other of the same type are joined again.
static void build_ranges(struct memory_map * map, struct memory_range entries[], uint32_t entry_count)
{
    uint64_t boundaries[2 * MEMORY_MAP_MAX_ENTRIES];
    uint32_t boundary_count = 0;

    map->count = 0;

    for (uint32_t i = 0; i < entry_count; i++)
    {
        boundary_count = add_boundary(boundaries, boundary_count, entries[i].base);
        boundary_count = add_boundary(boundaries, boundary_count, memory_range_end(&entries[i]));

        for (uint32_t j = 0; j < i; j++)
        {
            if (entries[i].base < memory_range_end(&entries[j])
                && entries[j].base < memory_range_end(&entries[i]))
            {
                map->problems |= MEMORY_PROBLEM_OVERLAP;
            }
        }
    }

    for (uint32_t k = 0; k + 1 < boundary_count; k++)
    {
        uint64_t start = boundaries[k];
        uint64_t end = boundaries[k + 1];
        int32_t best = -1;

        for (uint32_t i = 0; i < entry_count; i++)
        {
            if (entries[i].base > start || memory_range_end(&entries[i]) <= start)
            {
                continue;
            }

            if (best < 0 || type_rank(entries[i].type) > type_rank(entries[best].type)
                || (type_rank(entries[i].type) == type_rank(entries[best].type)
                    && entries[i].type > entries[best].type))
            {
                best = (int32_t) i;
            }
        }

        // A hole between the entries
        if (best < 0)
        {
            continue;
        }

        struct memory_range * last = (map->count > 0) ? &map->ranges[map->count - 1] : NULL;

        if (last != NULL && last->type == entries[best].type && memory_range_end(last) == start)
        {
            last->length += end - start;
            continue;
        }

        // There are fewer pieces than boundaries, so this always fits
        map->ranges[map->count].base = start;
        map->ranges[map->count].length = end - start;
        map->ranges[map->count].type = entries[best].type;
        map->count++;
    }
}

void memory_map_read(struct memory_map * map, const uint8_t * buffer, uint32_t length)
{
    struct memory_range entries[MEMORY_MAP_MAX_ENTRIES];
    uint32_t count = 0;
    uint32_t offset = 0;

    map->source = MEMORY_SOURCE_BIOS_MAP;
    map->problems = 0;
    map->entry_count = 0;
    map->count = 0;

    while (offset < length)
    {
        if (length - offset < 4)
        {
            map->problems |= MEMORY_PROBLEM_CUT_ENTRY;
            break;
        }

        uint32_t size = read_32(buffer + offset);

        // A wrong size would make every entry after it wrong too
        if (size < MEMORY_MAP_ENTRY_SIZE)
        {
            map->problems |= MEMORY_PROBLEM_BAD_SIZE;
            break;
        }

        if (size > length - offset - 4)
        {
            map->problems |= MEMORY_PROBLEM_CUT_ENTRY;
            break;
        }

        const uint8_t * entry = buffer + offset + 4;
        uint64_t base = read_64(entry);
        uint64_t entry_length = read_64(entry + 8);
        uint32_t type = read_32(entry + 16);

        offset += 4 + size;
        map->entry_count++;

        if (entry_length > MEMORY_LAST_ADDRESS - base)
        {
            map->problems |= MEMORY_PROBLEM_WRAPS;
            entry_length = MEMORY_LAST_ADDRESS - base;
        }

        if (entry_length == 0)
        {
            map->problems |= MEMORY_PROBLEM_EMPTY;
            continue;
        }

        // A map of a wrong length could go on for a long time
        if (count == MEMORY_MAP_MAX_ENTRIES)
        {
            map->problems |= MEMORY_PROBLEM_TOO_MANY;
            break;
        }

        if (count > 0 && base < entries[count - 1].base)
        {
            map->problems |= MEMORY_PROBLEM_UNSORTED;
        }

        entries[count].base = base;
        entries[count].length = entry_length;
        entries[count].type = type;
        count++;
    }

    build_ranges(map, entries, count);
}

void memory_map_from_sizes(struct memory_map * map, uint32_t lower_kb, uint32_t upper_kb)
{
    map->source = MEMORY_SOURCE_SIZES;
    map->problems = 0;
    map->entry_count = 0;
    map->count = 0;

    // The memory below 1 MB ends at 640 KB, where the video memory starts
    if (lower_kb > 640)
    {
        map->problems |= MEMORY_PROBLEM_LOWER_SIZE;
        lower_kb = 640;
    }

    if (lower_kb > 0)
    {
        map->ranges[map->count].base = 0;
        map->ranges[map->count].length = (uint64_t) lower_kb * 1024;
        map->ranges[map->count].type = MEMORY_TYPE_AVAILABLE;
        map->count++;
    }

    if (upper_kb > 0)
    {
        map->ranges[map->count].base = MEMORY_1_MB;
        map->ranges[map->count].length = (uint64_t) upper_kb * 1024;
        map->ranges[map->count].type = MEMORY_TYPE_AVAILABLE;
        map->count++;
    }
}

uint64_t memory_map_available(struct memory_map * map, uint64_t start, uint64_t end)
{
    uint64_t bytes = 0;

    for (uint32_t i = 0; i < map->count; i++)
    {
        struct memory_range * range = &map->ranges[i];

        if (range->type != MEMORY_TYPE_AVAILABLE)
        {
            continue;
        }

        uint64_t from = (range->base > start) ? range->base : start;
        uint64_t to = (memory_range_end(range) < end) ? memory_range_end(range) : end;

        if (from < to)
        {
            bytes += to - from;
        }
    }

    return bytes;
}

int32_t memory_map_find(struct memory_map * map, uint64_t address)
{
    for (uint32_t i = 0; i < map->count; i++)
    {
        if (map->ranges[i].base <= address && address < memory_range_end(&map->ranges[i]))
        {
            return (int32_t) i;
        }
    }

    return -1;
}

uint32_t memory_heap_limit(struct memory_map * map, uint32_t kernel_start, uint32_t kernel_end)
{
    int32_t index = memory_map_find(map, kernel_start);

    if (index < 0 || map->ranges[index].type != MEMORY_TYPE_AVAILABLE)
    {
        return kernel_end;
    }

    uint64_t end = memory_range_end(&map->ranges[index]);

    if (end > MEMORY_HEAP_HIGHEST_END)
    {
        end = MEMORY_HEAP_HIGHEST_END;
    }

    return (end > kernel_end) ? (uint32_t) end : kernel_end;
}

// Returns the KB of the bytes, rounded up
static uint32_t kb_rounded_up(uint32_t bytes)
{
    return (bytes >> 10) + ((bytes & 0x3FF) != 0);
}

void memory_usage_count(struct memory_map * map, uint32_t kernel_start, uint32_t kernel_end,
                        uint32_t heap_start, uint32_t heap_next, uint32_t heap_end, struct memory_usage * usage)
{
    usage->total = memory_map_available(map, 0, MEMORY_4_GB);
    usage->low = memory_map_available(map, 0, MEMORY_1_MB);
    usage->above_4gb = memory_map_available(map, MEMORY_4_GB, MEMORY_LAST_ADDRESS);

    // At most 4 GB, so at most 2^22 KB
    usage->total_kb = (uint32_t) (usage->total >> 10);
    usage->low_kb = (uint32_t) (usage->low >> 10);

    usage->kernel_kb = (kernel_end > kernel_start) ? kb_rounded_up(kernel_end - kernel_start) : 0;
    usage->modules_kb = (heap_start > kernel_end) ? kb_rounded_up(heap_start - kernel_end) : 0;
    usage->heap_kb = (heap_next > heap_start) ? kb_rounded_up(heap_next - heap_start) : 0;
    usage->used_kb = usage->kernel_kb + usage->modules_kb + usage->heap_kb;
    usage->free_kb = (usage->total_kb > usage->used_kb) ? usage->total_kb - usage->used_kb : 0;
    usage->heap_free_kb = (heap_end > heap_next) ? (heap_end - heap_next) >> 10 : 0;
}

char * memory_type_name(uint32_t type)
{
    switch (type)
    {
        case MEMORY_TYPE_AVAILABLE:
            return "Available";
        case MEMORY_TYPE_RESERVED:
            return "Reserved";
        case MEMORY_TYPE_ACPI:
            return "ACPI reclaimable";
        case MEMORY_TYPE_ACPI_NVS:
            return "ACPI NVS";
        case MEMORY_TYPE_BAD:
            return "Bad memory";
        case MEMORY_TYPE_DISABLED:
            return "Disabled";
        case MEMORY_TYPE_PERSISTENT:
            return "Persistent memory";
        default:
            return NULL;
    }
}

void memory_format_size(uint64_t bytes, char text[16])
{
    static char * units[] = { "KB", "MB", "GB", "TB", "PB", "EB" };

    if (bytes < 1024)
    {
        int_to_ascii((int32_t) bytes, text);
        strcat(text, (bytes == 1) ? " byte" : " bytes");
        return;
    }

    // The largest unit that gives at least 1, then the size in tenths of
    // it, rounded; the shifts need no 64-bit division
    uint8_t unit = 0;
    uint8_t shift = 10;

    while (unit < 5 && (bytes >> shift) >= 1024)
    {
        unit++;
        shift += 10;
    }

    uint64_t fraction = bytes & ((1ULL << shift) - 1);
    uint32_t tenths = (uint32_t) (bytes >> shift) * 10
                      + (uint32_t) ((fraction * 10 + (1ULL << (shift - 1))) >> shift);

    // 1023.95 KB and more round up to 1 MB
    if (tenths >= 10240 && unit < 5)
    {
        unit++;
        tenths = 10;
    }

    int_to_ascii((int32_t) (tenths / 10), text);

    if (tenths % 10 != 0)
    {
        char decimal[3] = { '.', (char) ('0' + tenths % 10), '\0' };
        strcat(text, decimal);
    }

    strcat(text, " ");
    strcat(text, units[unit]);
}

void memory_format_hex(uint64_t value, uint8_t digits, char text[19])
{
    text[0] = '0';
    text[1] = 'x';

    for (uint8_t i = 0; i < digits; i++)
    {
        text[2 + i] = hex_digits[(value >> (4 * (digits - 1 - i))) & 0xF];
    }

    text[2 + digits] = '\0';
}
