/* DESCRIPTION: E93 C Library Unit Tests
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../src/cpu/cpu_decode.h"
#include "../src/drivers/acpi_decode.h"
#include "../src/drivers/ata_identify.h"
#include "../src/drivers/block.h"
#include "../src/drivers/floppy_decode.h"
#include "../src/drivers/isa_decode.h"
#include "../src/drivers/isapnp.h"
#include "../src/drivers/keyboard.h"
#include "../src/drivers/mouse_decode.h"
#include "../src/drivers/pci_decode.h"
#include "../src/drivers/sb16_decode.h"
#include "../src/drivers/uart_decode.h"
#include "../src/drivers/video_decode.h"
#include "../src/apps/E93PAINT/canvas.h"
#include "../src/fs/path.h"
#include "../src/fs/vfs.h"
#include "../src/fs/vfs_file.h"
#include "../src/kernel/app_elf.h"
#include "../src/libc/batch.h"
#include "../src/libc/line_edit.h"
#include "../src/libc/shell_history.h"
#include "../src/libc/memory.h"
#include "../src/libc/memory_map.h"
#include "../src/libc/string.h"
#include "../src/libc/switches.h"
#include "../src/libc/utf8.h"
#include "../src/user/syscalls.h"

// Compiling this header checks its on-disk structure sizes (_Static_assert)
#include "../src/fs/iso9660.h"

// kmalloc() starts the heap at this linker symbol in the kernel
uint8_t kernel_end[1];

static int failures = 0;
static int checks = 0;

#define CHECK(condition) \
    do \
    { \
        checks++; \
        if (!(condition)) \
        { \
            failures++; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        } \
    } while (0)

static int same(const char * a, const char * b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return *a == *b;
}

static void test_int_to_ascii(void)
{
    char buffer[16];

    int_to_ascii(0, buffer);
    CHECK(same(buffer, "0"));

    int_to_ascii(12345, buffer);
    CHECK(same(buffer, "12345"));

    int_to_ascii(-42, buffer);
    CHECK(same(buffer, "-42"));

    int_to_ascii(INT32_MIN, buffer);
    CHECK(same(buffer, "-2147483648"));
}

static void test_hex_to_ascii(void)
{
    char buffer[16] = "";
    hex_to_ascii(0, buffer);
    CHECK(same(buffer, "0x0"));

    char buffer_2[16] = "";
    hex_to_ascii(0x1F0, buffer_2);
    CHECK(same(buffer_2, "0x1F0"));

    char buffer_3[16] = "";
    hex_to_ascii(0xFFFFFFFF, buffer_3);
    CHECK(same(buffer_3, "0xFFFFFFFF"));

    // Writes from the start of the buffer instead of appending
    char buffer_4[16] = "old";
    hex_to_ascii(0xA0, buffer_4);
    CHECK(same(buffer_4, "0xA0"));
}

static void test_reverse(void)
{
    char empty[4] = "";
    reverse(empty);
    CHECK(same(empty, ""));

    char text[8] = "abc";
    reverse(text);
    CHECK(same(text, "cba"));

    char even[8] = "abcd";
    reverse(even);
    CHECK(same(even, "dcba"));
}

static void test_append_and_backspace(void)
{
    char buffer[8] = "";

    backspace(buffer);  // Must not write before the buffer
    CHECK(same(buffer, ""));

    append(buffer, 'h');
    append(buffer, 'i');
    CHECK(same(buffer, "hi"));
    CHECK(strlen(buffer) == 2);

    backspace(buffer);
    CHECK(same(buffer, "h"));
}

static void test_strcat(void)
{
    char buffer[16] = "PCI: ";
    strcat(buffer, "6");
    CHECK(same(buffer, "PCI: 6"));
}

static void test_strcmp(void)
{
    CHECK(strcmp("HELP", "HELP") == 0);
    CHECK(strcmp("A", "B") < 0);
    CHECK(strcmp("B", "A") > 0);
    CHECK(strcmp("", "A") < 0);
    CHECK(strcmp("\x80", "A") > 0);  // Compared as unsigned characters
}

static void test_strstr(void)
{
    char cmdline[] = "/boot/E93.elf win_mode=1";
    char needle[] = "win_mode=";
    char missing[] = "debug";
    char empty[] = "";

    CHECK(strstr(cmdline, needle) == cmdline + 14);
    CHECK(strstr(cmdline, missing) == NULL);
    CHECK(strstr(cmdline, empty) == cmdline);
    CHECK(strstr(empty, empty) == empty);
    CHECK(strstr(cmdline, "elf") == cmdline + 10);
}

static void test_atoi(void)
{
    CHECK(atoi("0") == 0);
    CHECK(atoi("  42") == 42);
    CHECK(atoi("-17") == -17);
    CHECK(atoi("+8x") == 8);
}

static void test_str_to_upper(void)
{
    char buffer[16] = "help me 2!";
    str_to_upper(buffer);
    CHECK(same(buffer, "HELP ME 2!"));
}

static void test_memory_copy(void)
{
    uint8_t source[4] = {1, 2, 3, 4};
    uint8_t destination[4] = {0};

    memory_copy(source, destination, 4);
    CHECK(destination[0] == 1 && destination[3] == 4);
}

static void test_kmalloc(void)
{
    uint32_t physical_address = 1;

    // No memory is given before the end of the heap is known
    memory_heap_end = 0;
    free_memory_address = 0x200000;
    CHECK(kmalloc(16, 0, &physical_address) == 0);
    CHECK(physical_address == 0);
    CHECK(free_memory_address == 0x200000);

    memory_heap_end = 0x300000;

    // Already aligned addresses stay where they are
    CHECK(kmalloc(16, 1, &physical_address) == 0x200000);
    CHECK(physical_address == 0x200000);

    // Unaligned addresses move to the next page
    CHECK(free_memory_address == 0x200010);
    CHECK(kmalloc(16, 1, NULL) == 0x201000);

    // Unaligned allocations follow each other
    CHECK(kmalloc(8, 0, NULL) == 0x201010);
    CHECK(free_memory_address == 0x201018);
}

static void test_kmalloc_limit(void)
{
    uint32_t physical_address = 1;

    // The heap can be given up to its last byte, but not past it
    memory_heap_end = 0x203000;
    free_memory_address = 0x200000;
    CHECK(kmalloc(0x2000, 0, NULL) == 0x200000);
    CHECK(kmalloc(0x1001, 0, &physical_address) == 0);
    CHECK(physical_address == 0);
    CHECK(free_memory_address == 0x202000);
    CHECK(kmalloc(0x1000, 0, NULL) == 0x202000);
    CHECK(free_memory_address == 0x203000);
    CHECK(kmalloc(1, 0, NULL) == 0);
    CHECK(kmalloc(0, 0, NULL) == 0x203000);

    // Aligning can take the address past the end
    free_memory_address = 0x202001;
    CHECK(kmalloc(1, 1, NULL) == 0);
    CHECK(kmalloc(0xFFF, 0, NULL) == 0x202001);

    // Sizes that would wrap around the address space
    free_memory_address = 0x200000;
    CHECK(kmalloc(0xFFFFFFFF, 0, NULL) == 0);
    CHECK(free_memory_address == 0x200000);

    // The aligned address wraps around to 0 at the top
    memory_heap_end = 0xFFFFFFFF;
    free_memory_address = 0xFFFFF001;
    CHECK(kmalloc(1, 1, NULL) == 0);
    CHECK(kmalloc(1, 0, NULL) == 0xFFFFF001);

    free_memory_address = 0;
    memory_heap_end = 0;
}

// Writes an entry of the BIOS memory map, with its size (20 or more)
// before it, at the offset of the buffer; returns the offset after it
static uint32_t put_entry(uint8_t * buffer, uint32_t offset, uint32_t size, uint64_t base, uint64_t length,
                          uint32_t type)
{
    uint8_t * entry = buffer + offset;

    for (uint32_t i = 0; i < 4 + size; i++)
    {
        entry[i] = 0;
    }

    for (int i = 0; i < 8; i++)
    {
        if (i < 4)
        {
            entry[i] = (uint8_t) (size >> (8 * i));
            entry[20 + i] = (uint8_t) (type >> (8 * i));
        }

        entry[4 + i] = (uint8_t) (base >> (8 * i));
        entry[12 + i] = (uint8_t) (length >> (8 * i));
    }

    return offset + 4 + size;
}

static int has_range(struct memory_map * map, uint32_t index, uint64_t base, uint64_t length, uint32_t type)
{
    return index < map->count && map->ranges[index].base == base && map->ranges[index].length == length
           && map->ranges[index].type == type;
}

// The map of SeaBIOS in QEMU with 128 MB, in the order that it gives
static uint32_t put_qemu_map(uint8_t * buffer, uint32_t offset)
{
    offset = put_entry(buffer, offset, 20, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE);
    offset = put_entry(buffer, offset, 20, 0x9FC00, 0x400, MEMORY_TYPE_RESERVED);
    offset = put_entry(buffer, offset, 20, 0xF0000, 0x10000, MEMORY_TYPE_RESERVED);
    offset = put_entry(buffer, offset, 20, 0x100000, 0x7EE0000, MEMORY_TYPE_AVAILABLE);
    offset = put_entry(buffer, offset, 20, 0x7FE0000, 0x20000, MEMORY_TYPE_RESERVED);
    return put_entry(buffer, offset, 20, 0xFFFC0000, 0x40000, MEMORY_TYPE_RESERVED);
}

static void check_qemu_ranges(struct memory_map * map)
{
    CHECK(map->count == 6);
    CHECK(has_range(map, 0, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE));
    CHECK(has_range(map, 1, 0x9FC00, 0x400, MEMORY_TYPE_RESERVED));
    CHECK(has_range(map, 2, 0xF0000, 0x10000, MEMORY_TYPE_RESERVED));
    CHECK(has_range(map, 3, 0x100000, 0x7EE0000, MEMORY_TYPE_AVAILABLE));
    CHECK(has_range(map, 4, 0x7FE0000, 0x20000, MEMORY_TYPE_RESERVED));
    CHECK(has_range(map, 5, 0xFFFC0000, 0x40000, MEMORY_TYPE_RESERVED));
}

static struct memory_map map;
static uint8_t map_buffer[64 * 28];

static void test_memory_map_read(void)
{
    uint32_t length = put_qemu_map(map_buffer, 0);

    memory_map_read(&map, map_buffer, length);
    CHECK(map.source == MEMORY_SOURCE_BIOS_MAP);
    CHECK(map.problems == 0);
    CHECK(map.entry_count == 6);
    check_qemu_ranges(&map);
    CHECK(memory_map_find(&map, 0x9FBFF) == 0);
    CHECK(memory_map_find(&map, 0x100000) == 3);
    CHECK(memory_map_find(&map, 0x7FDFFFF) == 3);
    CHECK(memory_map_find(&map, 0xA0000) == -1);
    CHECK(memory_map_find(&map, 0xFFFFFFFF) == 5);
    CHECK(memory_map_find(&map, 0x100000000ULL) == -1);
    CHECK(memory_map_available(&map, 0, MEMORY_4_GB) == 0x9FC00 + 0x7EE0000);
    CHECK(memory_map_available(&map, 0, MEMORY_1_MB) == 0x9FC00);
    CHECK(memory_map_available(&map, 0x80000, 0x200000) == 0x1FC00 + 0x100000);

    // Entries of 24 bytes, with the ACPI 3.0 attributes, are read too
    length = 0;
    length = put_entry(map_buffer, length, 24, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 24, 0x100000, 0x100000, MEMORY_TYPE_AVAILABLE);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == 0 && map.count == 2);
    CHECK(has_range(&map, 1, 0x100000, 0x100000, MEMORY_TYPE_AVAILABLE));

    // An empty map
    memory_map_read(&map, map_buffer, 0);
    CHECK(map.count == 0 && map.problems == 0 && map.entry_count == 0);
    CHECK(memory_map_available(&map, 0, MEMORY_4_GB) == 0);
}

static void test_memory_map_fixes(void)
{
    uint32_t length = 0;

    // Out of order: sorted, and the same as in order
    length = put_entry(map_buffer, length, 20, 0xFFFC0000, 0x40000, MEMORY_TYPE_RESERVED);
    length = put_entry(map_buffer, length, 20, 0x100000, 0x7EE0000, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x9FC00, 0x400, MEMORY_TYPE_RESERVED);
    length = put_entry(map_buffer, length, 20, 0x7FE0000, 0x20000, MEMORY_TYPE_RESERVED);
    length = put_entry(map_buffer, length, 20, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0xF0000, 0x10000, MEMORY_TYPE_RESERVED);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == MEMORY_PROBLEM_UNSORTED);
    check_qemu_ranges(&map);

    // Ranges next to each other of the same type are joined
    length = 0;
    length = put_entry(map_buffer, length, 20, 0x0, 0x80000, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x80000, 0x1FC00, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x9FC00, 0x400, MEMORY_TYPE_RESERVED);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == 0 && map.count == 2 && map.entry_count == 3);
    CHECK(has_range(&map, 0, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE));

    // Overlaps: the type that is not RAM wins, and splits the RAM
    length = 0;
    length = put_entry(map_buffer, length, 20, 0x100000, 0xF00000, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x400000, 0x1000, MEMORY_TYPE_BAD);
    length = put_entry(map_buffer, length, 20, 0xE00000, 0x300000, MEMORY_TYPE_RESERVED);
    length = put_entry(map_buffer, length, 20, 0x1000000, 0x100000, MEMORY_TYPE_ACPI);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == MEMORY_PROBLEM_OVERLAP);
    CHECK(map.count == 4);
    CHECK(has_range(&map, 0, 0x100000, 0x300000, MEMORY_TYPE_AVAILABLE));
    CHECK(has_range(&map, 1, 0x400000, 0x1000, MEMORY_TYPE_BAD));
    CHECK(has_range(&map, 2, 0x401000, 0x9FF000, MEMORY_TYPE_AVAILABLE));
    CHECK(has_range(&map, 3, 0xE00000, 0x300000, MEMORY_TYPE_RESERVED));
    CHECK(memory_map_available(&map, 0, MEMORY_4_GB) == 0x300000 + 0x9FF000);

    // The same entry twice is an overlap too, but changes nothing
    length = 0;
    length = put_entry(map_buffer, length, 20, 0x100000, 0x100000, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x100000, 0x100000, MEMORY_TYPE_AVAILABLE);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == MEMORY_PROBLEM_OVERLAP && map.count == 1);
    CHECK(has_range(&map, 0, 0x100000, 0x100000, MEMORY_TYPE_AVAILABLE));

    // ACPI NVS wins over ACPI reclaimable, an unknown type over RAM
    length = 0;
    length = put_entry(map_buffer, length, 20, 0x0, 0x2000, MEMORY_TYPE_ACPI);
    length = put_entry(map_buffer, length, 20, 0x1000, 0x2000, MEMORY_TYPE_ACPI_NVS);
    length = put_entry(map_buffer, length, 20, 0x3000, 0x2000, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x4000, 0x1000, 12);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.count == 4);
    CHECK(has_range(&map, 0, 0x0, 0x1000, MEMORY_TYPE_ACPI));
    CHECK(has_range(&map, 1, 0x1000, 0x2000, MEMORY_TYPE_ACPI_NVS));
    CHECK(has_range(&map, 2, 0x3000, 0x1000, MEMORY_TYPE_AVAILABLE));
    CHECK(has_range(&map, 3, 0x4000, 0x1000, 12));
}

static void test_memory_map_malformed(void)
{
    uint32_t length = 0;

    // Empty entries are left out
    length = put_entry(map_buffer, length, 20, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x9FC00, 0, MEMORY_TYPE_RESERVED);
    length = put_entry(map_buffer, length, 20, 0x100000, 0x100000, MEMORY_TYPE_AVAILABLE);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == MEMORY_PROBLEM_EMPTY && map.count == 2 && map.entry_count == 3);

    // A size below 20 bytes stops the reading; the entries before it stay
    length = 0;
    length = put_entry(map_buffer, length, 20, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE);
    put_entry(map_buffer, length, 20, 0x100000, 0x100000, MEMORY_TYPE_AVAILABLE);
    map_buffer[length] = 12;
    length += 24;
    length = put_entry(map_buffer, length, 20, 0x200000, 0x100000, MEMORY_TYPE_AVAILABLE);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == MEMORY_PROBLEM_BAD_SIZE && map.count == 1 && map.entry_count == 1);
    CHECK(has_range(&map, 0, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE));

    // A size of 0 too
    map_buffer[0] = 0;
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == MEMORY_PROBLEM_BAD_SIZE && map.count == 0);

    // An entry cut at the end of the map, and a size field cut there
    length = 0;
    length = put_entry(map_buffer, length, 20, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x100000, 0x100000, MEMORY_TYPE_AVAILABLE);
    memory_map_read(&map, map_buffer, length - 1);
    CHECK(map.problems == MEMORY_PROBLEM_CUT_ENTRY && map.count == 1 && map.entry_count == 1);
    memory_map_read(&map, map_buffer, 24 + 3);
    CHECK(map.problems == MEMORY_PROBLEM_CUT_ENTRY && map.count == 1);

    // A huge size, which would wrap the offset around
    length = put_entry(map_buffer, 0, 20, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE);
    put_entry(map_buffer, length, 20, 0x100000, 0x100000, MEMORY_TYPE_AVAILABLE);
    for (int i = 0; i < 4; i++)
    {
        map_buffer[length + i] = 0xFF;
    }
    memory_map_read(&map, map_buffer, length + 24);
    CHECK(map.problems == MEMORY_PROBLEM_CUT_ENTRY && map.count == 1);

    // Entries past the end of the 64-bit address space are cut there
    length = put_entry(map_buffer, 0, 20, 0xFFFFFFFFFFFFF000ULL, 0x2000, MEMORY_TYPE_RESERVED);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == MEMORY_PROBLEM_WRAPS);
    CHECK(has_range(&map, 0, 0xFFFFFFFFFFFFF000ULL, 0xFFF, MEMORY_TYPE_RESERVED));
    CHECK(memory_range_end(&map.ranges[0]) == 0xFFFFFFFFFFFFFFFFULL);

    // More entries than the map can keep
    length = 0;
    for (uint32_t i = 0; i < 40; i++)
    {
        length = put_entry(map_buffer, length, 20, (uint64_t) i * 0x2000, 0x1000, MEMORY_TYPE_AVAILABLE);
    }
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == MEMORY_PROBLEM_TOO_MANY);
    CHECK(map.count == MEMORY_MAP_MAX_ENTRIES);
    CHECK(has_range(&map, 31, 31 * 0x2000, 0x1000, MEMORY_TYPE_AVAILABLE));

    // As many overlapping entries as it keeps: every piece fits
    length = 0;
    for (uint32_t i = 0; i < MEMORY_MAP_MAX_ENTRIES; i++)
    {
        length = put_entry(map_buffer, length, 20, (uint64_t) i * 0x1000, 0x1800,
                           (i % 2) ? MEMORY_TYPE_RESERVED : MEMORY_TYPE_AVAILABLE);
    }
    memory_map_read(&map, map_buffer, length);
    CHECK(map.problems == MEMORY_PROBLEM_OVERLAP);
    CHECK(map.count <= MEMORY_MAP_MAX_RANGES);
    CHECK(memory_map_find(&map, 0x0) == 0 && memory_map_find(&map, 32 * 0x1000 + 0x7FF) >= 0);
    for (uint32_t i = 1; i < map.count; i++)
    {
        CHECK(memory_range_end(&map.ranges[i - 1]) <= map.ranges[i].base);
    }
}

static void test_memory_map_from_sizes(void)
{
    memory_map_from_sizes(&map, 639, 15360);
    CHECK(map.source == MEMORY_SOURCE_SIZES && map.problems == 0 && map.count == 2);
    CHECK(has_range(&map, 0, 0x0, 639 * 1024, MEMORY_TYPE_AVAILABLE));
    CHECK(has_range(&map, 1, 0x100000, 15 * 1024 * 1024, MEMORY_TYPE_AVAILABLE));

    // At most 640 KB below 1 MB
    memory_map_from_sizes(&map, 1024, 0);
    CHECK(map.problems == MEMORY_PROBLEM_LOWER_SIZE && map.count == 1);
    CHECK(has_range(&map, 0, 0x0, 0xA0000, MEMORY_TYPE_AVAILABLE));

    // 4 GB - 1 MB from 1 MB up
    memory_map_from_sizes(&map, 0, 0x3FFC00);
    CHECK(map.count == 1 && memory_range_end(&map.ranges[0]) == MEMORY_4_GB);

    memory_map_from_sizes(&map, 0, 0);
    CHECK(map.count == 0);
}

static void test_memory_heap_limit(void)
{
    uint32_t length = put_qemu_map(map_buffer, 0);

    memory_map_read(&map, map_buffer, length);
    CHECK(memory_heap_limit(&map, 0x100000, 0x14B000) == 0x7FE0000);

    // A kernel that is not all in RAM gets no heap
    CHECK(memory_heap_limit(&map, 0x100000, 0x8000000) == 0x8000000);
    CHECK(memory_heap_limit(&map, 0xF0000, 0x100000) == 0x100000);
    CHECK(memory_heap_limit(&map, 0xA0000, 0x100000) == 0x100000);

    // The heap stays below 4 GB
    length = put_entry(map_buffer, 0, 20, 0x100000, 0x1FFF00000ULL, MEMORY_TYPE_AVAILABLE);
    memory_map_read(&map, map_buffer, length);
    CHECK(memory_heap_limit(&map, 0x100000, 0x14B000) == 0xFFFFF000);
}

static void test_memory_usage(void)
{
    struct memory_usage usage;
    uint32_t length = put_qemu_map(map_buffer, 0);

    memory_map_read(&map, map_buffer, length);
    memory_usage_count(&map, 0x100000, 0x14B000, 0x14B000, 0x14B000, 0x7FE0000, &usage);
    CHECK(usage.total == 0x9FC00 + 0x7EE0000 && usage.above_4gb == 0);
    CHECK(usage.total_kb == 130559 && usage.low_kb == 639);
    CHECK(usage.kernel_kb == 300 && usage.heap_kb == 0 && usage.used_kb == 300);
    CHECK(usage.free_kb == 130259);
    CHECK(usage.heap_free_kb == (0x7FE0000 - 0x14B000) / 1024);

    // What is used is rounded up, the rest down
    memory_usage_count(&map, 0x100000, 0x14B000, 0x14B000, 0x14B000 + 1000, 0x7FE0000, &usage);
    CHECK(usage.heap_kb == 1 && usage.used_kb == 301 && usage.free_kb == 130258);
    CHECK(usage.heap_free_kb == (0x7FE0000 - 0x14B000 - 1000) / 1024);

    // A boot module after the kernel image: the heap starts after it
    memory_usage_count(&map, 0x100000, 0x14B000, 0x14F000, 0x14F000 + 1000, 0x7FE0000, &usage);
    CHECK(usage.kernel_kb == 300 && usage.modules_kb == 16 && usage.heap_kb == 1);
    CHECK(usage.used_kb == 317 && usage.free_kb == 130242);
    CHECK(usage.heap_free_kb == (0x7FE0000 - 0x14F000 - 1000) / 1024);

    // RAM above 4 GB is not in the total; a range across 4 GB is split
    length = 0;
    length = put_entry(map_buffer, length, 20, 0x0, 0x9FC00, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x100000, 0xBFF00000, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0xE0000000, 0x40000000, MEMORY_TYPE_AVAILABLE);
    length = put_entry(map_buffer, length, 20, 0x120000000ULL, 0x140000000ULL, MEMORY_TYPE_AVAILABLE);
    memory_map_read(&map, map_buffer, length);
    CHECK(map.count == 3);
    memory_usage_count(&map, 0x100000, 0x14B000, 0x14B000, 0x14B000, 0xFFFFF000, &usage);
    CHECK(usage.total == 0x9FC00 + 0xBFF00000ULL + 0x20000000);
    CHECK(usage.above_4gb == 0x20000000 + 0x140000000ULL);
    CHECK(usage.total_kb == 639 + 3 * 1024 * 1024 - 1024 + 512 * 1024);

    // All 4 GB is still counted in 32 bits of KB
    length = put_entry(map_buffer, 0, 20, 0x0, MEMORY_4_GB, MEMORY_TYPE_AVAILABLE);
    memory_map_read(&map, map_buffer, length);
    memory_usage_count(&map, 0x100000, 0x14B000, 0x14B000, 0x14B000, 0xFFFFF000, &usage);
    CHECK(usage.total_kb == 4 * 1024 * 1024 && usage.free_kb == 4 * 1024 * 1024 - 300);

    // The smallest machine: 1 MB, less than the kernel needs
    memory_map_from_sizes(&map, 640, 0);
    memory_usage_count(&map, 0x100000, 0x14B000, 0x14B000, 0x14B000, 0x14B000, &usage);
    CHECK(usage.total_kb == 640 && usage.used_kb == 300 && usage.free_kb == 340);
    CHECK(usage.heap_free_kb == 0);
}

static int size_is(uint64_t bytes, const char * expected)
{
    char text[16];

    memory_format_size(bytes, text);
    return same(text, expected);
}

static int hex_is(uint64_t value, uint8_t digits, const char * expected)
{
    char text[19];

    memory_format_hex(value, digits, text);
    return same(text, expected);
}

static void test_memory_format(void)
{
    CHECK(size_is(0, "0 bytes"));
    CHECK(size_is(1, "1 byte"));
    CHECK(size_is(1000, "1000 bytes"));
    CHECK(size_is(1023, "1023 bytes"));
    CHECK(size_is(1024, "1 KB"));
    CHECK(size_is(1536, "1.5 KB"));
    CHECK(size_is(1075, "1 KB"));          // 1.0498 KB
    CHECK(size_is(1076, "1.1 KB"));        // 1.0508 KB
    CHECK(size_is(0x9FC00, "639 KB"));
    CHECK(size_is(1048575, "1 MB"));       // 1023.999 KB
    CHECK(size_is(0x100000, "1 MB"));
    CHECK(size_is(0x7EE0000, "126.9 MB"));
    CHECK(size_is((uint64_t) 130559 * 1024, "127.5 MB"));
    CHECK(size_is(0xBFF00000ULL, "3 GB"));
    CHECK(size_is(MEMORY_4_GB, "4 GB"));
    CHECK(size_is(0x60000000ULL, "1.5 GB"));
    CHECK(size_is(0x10000000000ULL, "1 TB"));
    CHECK(size_is(0xFFFFFFFFFFFFFFFFULL, "16 EB"));

    CHECK(hex_is(0x9FBFF, 8, "0x0009FBFF"));
    CHECK(hex_is(0xFFFFFFFF, 8, "0xFFFFFFFF"));
    CHECK(hex_is(0x15FFFFFFFULL, 16, "0x000000015FFFFFFF"));
    CHECK(hex_is(0, 16, "0x0000000000000000"));

    CHECK(same(memory_type_name(MEMORY_TYPE_AVAILABLE), "Available"));
    CHECK(same(memory_type_name(MEMORY_TYPE_RESERVED), "Reserved"));
    CHECK(same(memory_type_name(MEMORY_TYPE_ACPI), "ACPI reclaimable"));
    CHECK(same(memory_type_name(MEMORY_TYPE_ACPI_NVS), "ACPI NVS"));
    CHECK(same(memory_type_name(MEMORY_TYPE_BAD), "Bad memory"));
    CHECK(memory_type_name(0) == NULL && memory_type_name(12) == NULL);
}

static int resolves_to(const char * current, const char * path, const char * expected)
{
    char result[PATH_SIZE];

    return path_resolve(current, path, result, sizeof(result)) == PATH_OK && same(result, expected);
}

static void test_path_resolve(void)
{
    // Absolute paths ignore the current directory
    CHECK(resolves_to("/BOOT", "/", "/"));
    CHECK(resolves_to("/BOOT", "/ETC", "/ETC"));
    CHECK(resolves_to("/", "//BOOT//GRUB/", "/BOOT/GRUB"));

    // Relative paths start from the current directory
    CHECK(resolves_to("/", "", "/"));
    CHECK(resolves_to("/BOOT", "", "/BOOT"));
    CHECK(resolves_to("/", "BOOT", "/BOOT"));
    CHECK(resolves_to("/BOOT", "GRUB/MENU.LST", "/BOOT/GRUB/MENU.LST"));

    // "." and ".."
    CHECK(resolves_to("/BOOT/GRUB", ".", "/BOOT/GRUB"));
    CHECK(resolves_to("/BOOT/GRUB", "..", "/BOOT"));
    CHECK(resolves_to("/BOOT/GRUB", "../..", "/"));
    CHECK(resolves_to("/BOOT", "../../../ETC", "/ETC"));
    CHECK(resolves_to("/", "..", "/"));
    CHECK(resolves_to("/BOOT", "./GRUB/../TEST.TXT", "/BOOT/TEST.TXT"));
    CHECK(resolves_to("/", "...", "/..."));
    CHECK(resolves_to("/", ".A/..B", "/.A/..B"));

    // The result must fit in the buffer with its NUL
    char small[6];
    CHECK(path_resolve("/", "BOOT", small, sizeof(small)) == PATH_OK && same(small, "/BOOT"));
    CHECK(path_resolve("/", "BOOTS", small, sizeof(small)) == PATH_ERROR_TOO_LONG);
    CHECK(path_resolve("/A", "BCD", small, sizeof(small)) == PATH_ERROR_TOO_LONG);
    CHECK(path_resolve("/A", "BC", small, sizeof(small)) == PATH_OK && same(small, "/A/BC"));
    CHECK(path_resolve("/", "", small, 1) == PATH_ERROR_TOO_LONG);
}

// Decodes the bytes and returns how many characters were written
static int decode(const char * bytes, uint32_t * characters, int limit)
{
    struct utf8_decoder decoder = {0, 0, 0};
    int count = 0;

    for (int i = 0; bytes[i] != '\0'; i++)
    {
        uint32_t output[2];
        uint8_t written = utf8_decode_byte(&decoder, (uint8_t) bytes[i], output);

        for (uint8_t j = 0; j < written && count < limit; j++)
        {
            characters[count++] = output[j];
        }
    }

    return count;
}

static void test_utf8_decode(void)
{
    uint32_t c[8];

    CHECK(decode("Az", c, 8) == 2 && c[0] == 'A' && c[1] == 'z');
    // "ş", "€" and U+1FB00 in 2, 3 and 4 bytes
    CHECK(decode("\xC5\x9F", c, 8) == 1 && c[0] == 0x015F);
    CHECK(decode("\xE2\x82\xAC", c, 8) == 1 && c[0] == 0x20AC);
    CHECK(decode("\xF0\x9F\xAC\x80", c, 8) == 1 && c[0] == 0x1FB00);
    CHECK(decode("a\xC3\xA7" "b", c, 8) == 3 && c[0] == 'a' && c[1] == 0xE7 && c[2] == 'b');

    // A character cut by an ASCII byte or by a new first byte
    CHECK(decode("\xE2\x82" "a", c, 8) == 2 && c[0] == UTF8_REPLACEMENT_CHARACTER && c[1] == 'a');
    CHECK(decode("\xC5\xC5\x9F", c, 8) == 2 && c[0] == UTF8_REPLACEMENT_CHARACTER && c[1] == 0x015F);

    // Bytes that are never valid, continuation bytes alone, too long
    // encodings, surrogates and values above U+10FFFF
    CHECK(decode("\xC0\xFF\x80", c, 8) == 3 && c[0] == UTF8_REPLACEMENT_CHARACTER
          && c[1] == UTF8_REPLACEMENT_CHARACTER && c[2] == UTF8_REPLACEMENT_CHARACTER);
    CHECK(decode("\xE0\x81\x81", c, 8) == 1 && c[0] == UTF8_REPLACEMENT_CHARACTER);
    CHECK(decode("\xED\xA0\x80", c, 8) == 1 && c[0] == UTF8_REPLACEMENT_CHARACTER);
    CHECK(decode("\xF4\x90\x80\x80", c, 8) == 1 && c[0] == UTF8_REPLACEMENT_CHARACTER);
    CHECK(decode("\xF4\x8F\xBF\xBF", c, 8) == 1 && c[0] == 0x10FFFF);

    // The decoder keeps an unfinished character between calls
    struct utf8_decoder decoder;
    uint32_t output[2];

    utf8_decoder_reset(&decoder);
    CHECK(utf8_decode_byte(&decoder, 0xC4, output) == 0);
    CHECK(utf8_decode_byte(&decoder, 0x9F, output) == 1 && output[0] == 0x011F);
}

static void test_line_edit(void)
{
    static struct line_edit line;

    line_edit_set(&line, "");
    CHECK(line.length == 0 && line.cursor == 0);
    CHECK(!line_edit_left(&line) && !line_edit_right(&line) && !line_edit_backspace(&line));

    line_edit_set(&line, "dr");
    CHECK(line.length == 2 && line.cursor == 2 && !line_edit_right(&line));

    // Typing and Backspace work at the cursor
    CHECK(line_edit_left(&line));
    CHECK(line_edit_insert(&line, 'i'));
    CHECK(same(line.text, "dir") && line.cursor == 2 && line.length == 3);
    CHECK(line_edit_right(&line) && !line_edit_right(&line));
    CHECK(line_edit_left(&line) && line_edit_left(&line) && line_edit_left(&line) && !line_edit_left(&line));
    CHECK(!line_edit_backspace(&line));
    CHECK(line_edit_insert(&line, '>'));
    CHECK(same(line.text, ">dir") && line.cursor == 1);
    CHECK(line_edit_backspace(&line));
    CHECK(same(line.text, "dir") && line.cursor == 0 && line.length == 3);
    CHECK(line_edit_right(&line) && line_edit_right(&line) && line_edit_backspace(&line));
    CHECK(same(line.text, "dr") && line.cursor == 1);

    // A full line takes no more characters, in the middle either
    line_edit_set(&line, "");

    for (int i = 0; i < INPUT_BUFFER_SIZE - 1; i++)
    {
        CHECK(line_edit_insert(&line, (char) ('a' + i % 26)));
    }

    CHECK(line.length == INPUT_BUFFER_SIZE - 1 && line.text[line.length] == '\0');
    CHECK(!line_edit_insert(&line, 'x'));
    CHECK(line_edit_left(&line) && !line_edit_insert(&line, 'x'));
    CHECK(line_edit_backspace(&line) && line_edit_insert(&line, 'x'));

    // Delete removes the character at the cursor, not at the end
    line_edit_set(&line, "pwxd");
    CHECK(!line_edit_delete(&line));
    CHECK(line_edit_left(&line) && line_edit_left(&line) && line_edit_delete(&line));
    CHECK(same(line.text, "pwd") && line.cursor == 2 && line.length == 3);
    CHECK(line_edit_delete(&line) && same(line.text, "pw") && line.cursor == 2 && !line_edit_delete(&line));
    CHECK(line_edit_left(&line) && line_edit_left(&line) && line_edit_delete(&line) && line_edit_delete(&line));
    CHECK(same(line.text, "") && line.length == 0 && !line_edit_delete(&line));

    // Typing over replaces at the cursor and adds at the end
    line_edit_set(&line, "pq");
    CHECK(line_edit_left(&line) && line_edit_overwrite(&line, 'w'));
    CHECK(same(line.text, "pw") && line.cursor == 2 && line.length == 2);
    CHECK(line_edit_overwrite(&line, 'd') && same(line.text, "pwd") && line.cursor == 3 && line.length == 3);

    // A full line can still be typed over, but not made longer
    line_edit_set(&line, "");

    for (int i = 0; i < INPUT_BUFFER_SIZE - 1; i++)
    {
        CHECK(line_edit_insert(&line, 'a'));
    }

    CHECK(!line_edit_overwrite(&line, 'x'));
    CHECK(line_edit_left(&line) && line_edit_overwrite(&line, 'x'));
    CHECK(line.length == INPUT_BUFFER_SIZE - 1 && line.text[line.length - 1] == 'x' && line.text[line.length] == '\0');
}

static void test_shell_history(void)
{
    char line[SHELL_HISTORY_LINE_SIZE];

    // Nothing to browse in an empty history
    CHECK(shell_history_count() == 0);
    CHECK(shell_history_previous("typed") == NULL);
    CHECK(shell_history_next() == NULL);

    // Empty lines and repeats of the newest line are not added
    shell_history_add("");
    shell_history_add("pwd");
    shell_history_add("pwd");
    shell_history_add("dir /boot");
    CHECK(shell_history_count() == 2);

    // Up goes back to the oldest line and stops there; Down goes forward to
    // the line that was being typed
    CHECK(same(shell_history_previous("cd"), "dir /boot"));
    CHECK(same(shell_history_previous("dir /boot"), "pwd"));
    CHECK(shell_history_previous("pwd") == NULL);
    CHECK(same(shell_history_next(), "dir /boot"));
    CHECK(same(shell_history_next(), "cd"));
    CHECK(shell_history_next() == NULL);

    // A line that is the same as an older one, but not the newest, is added
    shell_history_add("pwd");
    CHECK(shell_history_count() == 3);
    CHECK(same(shell_history_previous(""), "pwd"));
    CHECK(same(shell_history_previous(""), "dir /boot"));

    // Adding a line stops browsing
    shell_history_add("cls");
    CHECK(same(shell_history_previous(""), "cls"));
    shell_history_reset();
    CHECK(same(shell_history_previous(""), "cls"));
    shell_history_reset();

    // When the history is full, the oldest lines are forgotten
    for (int i = 0; i < SHELL_HISTORY_SIZE + 3; i++)
    {
        line[0] = 'a' + i;
        line[1] = '\0';
        shell_history_add(line);
    }
    CHECK(shell_history_count() == SHELL_HISTORY_SIZE);
    for (int i = SHELL_HISTORY_SIZE + 2; i >= 3; i--)
    {
        char * older = shell_history_previous("");
        CHECK(older != NULL && older[0] == 'a' + i && older[1] == '\0');
    }
    CHECK(shell_history_previous("") == NULL);
    shell_history_reset();

    // The longest line that the input buffer holds is kept whole
    for (int i = 0; i < SHELL_HISTORY_LINE_SIZE - 1; i++)
    {
        line[i] = 'x';
    }
    line[SHELL_HISTORY_LINE_SIZE - 1] = '\0';
    shell_history_add(line);
    CHECK(same(shell_history_previous(""), line));
    shell_history_reset();
}

// Parses a copy of the arguments; returns the unknown argument (in the
// copy) or NULL, like switches_parse()
static char * parse_switches(const char * arguments, char * allowed, uint32_t * given, char * copy)
{
    int i = 0;

    do
    {
        copy[i] = arguments[i];
    } while (arguments[i++] != '\0');

    return switches_parse(copy, allowed, given);
}

static void test_switches_parse(void)
{
    char copy[64];
    uint32_t given = 0xFFFFFFFF;

    // No arguments, or only spaces
    CHECK(parse_switches("", "V", &given, copy) == NULL && given == 0);
    given = 0xFFFFFFFF;
    CHECK(parse_switches("   ", "V", &given, copy) == NULL && given == 0);

    // In any case, with spaces around them, given more than once
    CHECK(parse_switches("/V", "V", &given, copy) == NULL && given == 1);
    CHECK(parse_switches("/v ", "V", &given, copy) == NULL && given == 1);
    CHECK(parse_switches(" /V  /v", "V", &given, copy) == NULL && given == 1);

    // Each letter has the bit of its index in allowed
    CHECK(parse_switches("/a", "VA", &given, copy) == NULL && given == 2);
    CHECK(parse_switches("/A /v", "VA", &given, copy) == NULL && given == 3);
    CHECK(parse_switches("/z", "ABCDEFGHIJKLMNOPQRSTUVWXYZ", &given, copy) == NULL && given == 1u << 25);

    // Anything else is an unknown argument, returned without what follows it
    CHECK(same(parse_switches("/X", "V", &given, copy), "/X"));
    CHECK(same(parse_switches("/v /x /y", "V", &given, copy), "/x"));
    CHECK(same(parse_switches("V", "V", &given, copy), "V"));
    CHECK(same(parse_switches("/", "V", &given, copy), "/"));
    CHECK(same(parse_switches("/VV", "V", &given, copy), "/VV"));
    CHECK(same(parse_switches("/V/V", "V", &given, copy), "/V/V"));
    CHECK(same(parse_switches("-V", "V", &given, copy), "-V"));
    CHECK(same(parse_switches("/1", "V", &given, copy), "/1"));
    CHECK(same(parse_switches("/v", "", &given, copy), "/v"));
    CHECK(same(parse_switches("file.txt", "V", &given, copy), "file.txt"));
}

// Packs four characters into a register, as CPUID returns them
static uint32_t pack(const char * text)
{
    return (uint32_t) (uint8_t) text[0] | (uint32_t) (uint8_t) text[1] << 8
           | (uint32_t) (uint8_t) text[2] << 16 | (uint32_t) (uint8_t) text[3] << 24;
}

static void test_cpu_decode_signature(void)
{
    struct cpu_signature signature;

    cpu_decode_signature(0x480, &signature);    // 486DX4
    CHECK(signature.family == 4 && signature.model == 8 && signature.stepping == 0 && signature.type == 0);

    cpu_decode_signature(0x543, &signature);    // Pentium MMX
    CHECK(signature.family == 5 && signature.model == 4 && signature.stepping == 3);

    cpu_decode_signature(0x1532, &signature);   // Pentium OverDrive for 486
    CHECK(signature.family == 5 && signature.model == 3 && signature.stepping == 2 && signature.type == 1);

    // The extended model is only for families 6 and 15
    cpu_decode_signature(0x000306C3, &signature);   // Haswell
    CHECK(signature.family == 6 && signature.model == 0x3C && signature.stepping == 3);
    cpu_decode_signature(0x00010543, &signature);
    CHECK(signature.family == 5 && signature.model == 4);

    // The extended family is only for family 15
    cpu_decode_signature(0x00000F29, &signature);   // Pentium 4 (Northwood)
    CHECK(signature.family == 15 && signature.model == 2 && signature.stepping == 9);
    cpu_decode_signature(0x00020FB1, &signature);   // Athlon 64 X2
    CHECK(signature.family == 15 && signature.model == 0x2B && signature.stepping == 1);
    cpu_decode_signature(0x00100F22, &signature);   // Phenom
    CHECK(signature.family == 0x10 && signature.model == 2 && signature.stepping == 2);
    cpu_decode_signature(0x00800F11, &signature);   // Zen
    CHECK(signature.family == 0x17 && signature.model == 1);
    cpu_decode_signature(0x00100543, &signature);
    CHECK(signature.family == 5);
}

static void test_cpu_vendor(void)
{
    char string[13];

    // Leaf 0 gives the vendor string in EBX, EDX and ECX
    cpu_vendor_string(pack("Genu"), pack("ineI"), pack("ntel"), string);
    CHECK(same(string, "GenuineIntel"));
    CHECK(cpu_vendor_from_string(string) == CPU_VENDOR_INTEL);

    cpu_vendor_string(pack("Cyri"), pack("xIns"), pack("tead"), string);
    CHECK(cpu_vendor_from_string(string) == CPU_VENDOR_CYRIX);

    CHECK(cpu_vendor_from_string("AuthenticAMD") == CPU_VENDOR_AMD);
    CHECK(cpu_vendor_from_string("AMDisbetter!") == CPU_VENDOR_AMD);
    CHECK(cpu_vendor_from_string("CentaurHauls") == CPU_VENDOR_CENTAUR);
    CHECK(cpu_vendor_from_string("UMC UMC UMC ") == CPU_VENDOR_UMC);
    CHECK(cpu_vendor_from_string("Geode by NSC") == CPU_VENDOR_NSC);
    CHECK(cpu_vendor_from_string("  Shanghai  ") == CPU_VENDOR_ZHAOXIN);
    CHECK(cpu_vendor_from_string("GenuineTMx86") == CPU_VENDOR_TRANSMETA);
    CHECK(cpu_vendor_from_string("GenuineIntel ") == CPU_VENDOR_UNKNOWN);
    CHECK(cpu_vendor_from_string("Genuineintel") == CPU_VENDOR_UNKNOWN);
    CHECK(cpu_vendor_from_string("") == CPU_VENDOR_UNKNOWN);

    // The string ends at a NUL byte; other bytes that are not printable are '?'
    cpu_vendor_string(pack("KVMK"), pack("VMKV"), pack("M\0\0\0"), string);
    CHECK(same(string, "KVMKVMKVM"));
    cpu_vendor_string(pack("AB\x01" "C"), pack("\x80" "DEF"), pack("GHIJ"), string);
    CHECK(same(string, "AB?C?DEFGHIJ"));

    CHECK(same(cpu_vendor_name(CPU_VENDOR_INTEL, 6), "Intel"));
    CHECK(same(cpu_vendor_name(CPU_VENDOR_NSC, 5), "National Semiconductor"));
    CHECK(same(cpu_vendor_name(CPU_VENDOR_ZHAOXIN, 7), "Zhaoxin"));
    CHECK(same(cpu_vendor_name(CPU_VENDOR_CENTAUR, 5), "IDT (Centaur)"));
    CHECK(same(cpu_vendor_name(CPU_VENDOR_CENTAUR, 6), "VIA (Centaur)"));
    CHECK(same(cpu_vendor_name(CPU_VENDOR_UNKNOWN, 4), "Unknown"));
    CHECK(same(cpu_vendor_name(200, 4), "Unknown"));
}

static void test_cpu_hypervisor_name(void)
{
    char string[13];

    // Leaf 0x40000000 gives the string in EBX, ECX and EDX
    cpu_vendor_string(pack("TCGT"), pack("CGTC"), pack("GTCG"), string);
    CHECK(same(cpu_hypervisor_name(string), "QEMU TCG"));
    cpu_vendor_string(pack("KVMK"), pack("VMKV"), pack("M\0\0\0"), string);
    CHECK(same(cpu_hypervisor_name(string), "KVM"));
    CHECK(same(cpu_hypervisor_name("Microsoft Hv"), "Microsoft Hyper-V"));
    CHECK(same(cpu_hypervisor_name("VMwareVMware"), "VMware"));
    CHECK(cpu_hypervisor_name("SomethingNew") == NULL);
    CHECK(cpu_hypervisor_name("") == NULL);
}

static void test_cpu_model_name(void)
{
    CHECK(same(cpu_model_name(CPU_VENDOR_INTEL, 4, 8), "486DX4"));
    CHECK(same(cpu_model_name(CPU_VENDOR_INTEL, 4, 2), "486SX"));
    CHECK(same(cpu_model_name(CPU_VENDOR_INTEL, 5, 4), "Pentium MMX (P55C)"));
    CHECK(same(cpu_model_name(CPU_VENDOR_INTEL, 6, 1), "Pentium Pro"));
    CHECK(same(cpu_model_name(CPU_VENDOR_INTEL, 6, 8), "Pentium III (Coppermine)"));
    CHECK(same(cpu_model_name(CPU_VENDOR_AMD, 5, 8), "K6-2"));
    CHECK(same(cpu_model_name(CPU_VENDOR_AMD, 4, 14), "Am5x86"));
    CHECK(same(cpu_model_name(CPU_VENDOR_CYRIX, 5, 2), "6x86"));
    CHECK(same(cpu_model_name(CPU_VENDOR_CENTAUR, 5, 4), "WinChip C6"));
    CHECK(same(cpu_model_name(CPU_VENDOR_CENTAUR, 6, 9), "C3 (Nehemiah)"));
    CHECK(same(cpu_model_name(CPU_VENDOR_UMC, 4, 2), "U5S"));
    CHECK(same(cpu_model_name(CPU_VENDOR_NEXGEN, 5, 0), "Nx586"));
    CHECK(same(cpu_model_name(CPU_VENDOR_RISE, 5, 2), "mP6"));

    // Unknown models of a family with a name get the name of the family
    CHECK(same(cpu_model_name(CPU_VENDOR_INTEL, 4, 6), "486"));
    CHECK(same(cpu_model_name(CPU_VENDOR_INTEL, 5, 15), "Pentium"));
    CHECK(same(cpu_model_name(CPU_VENDOR_INTEL, 15, 6), "Pentium 4"));
    CHECK(same(cpu_model_name(CPU_VENDOR_TRANSMETA, 5, 7), "Crusoe"));

    CHECK(cpu_model_name(CPU_VENDOR_INTEL, 6, 200) == NULL);
    CHECK(cpu_model_name(CPU_VENDOR_UNKNOWN, 4, 0) == NULL);
    CHECK(cpu_model_name(CPU_VENDOR_HYGON, 0x18, 0) == NULL);

    // The brand index of Pentium III family CPUs
    CHECK(same(cpu_intel_brand_index_name(1, 0x686), "Celeron"));
    CHECK(same(cpu_intel_brand_index_name(2, 0x686), "Pentium III"));
    CHECK(same(cpu_intel_brand_index_name(3, 0x6A0), "Pentium III Xeon"));
    CHECK(same(cpu_intel_brand_index_name(3, 0x6B1), "Celeron"));
    CHECK(same(cpu_intel_brand_index_name(7, 0x6B4), "Mobile Celeron"));
    CHECK(cpu_intel_brand_index_name(0, 0x686) == NULL);
    CHECK(cpu_intel_brand_index_name(8, 0xF29) == NULL);
    CHECK(cpu_intel_brand_index_name(1, 0x543) == NULL);
}

// Fills the registers of leaves 0x80000002-0x80000004 with 48 bytes
static void brand_registers(const char text[48], struct cpuid_registers registers[3])
{
    for (int i = 0; i < 3; i++)
    {
        registers[i].eax = pack(text + i * 16);
        registers[i].ebx = pack(text + i * 16 + 4);
        registers[i].ecx = pack(text + i * 16 + 8);
        registers[i].edx = pack(text + i * 16 + 12);
    }
}

static void test_cpu_brand_string(void)
{
    struct cpuid_registers registers[3];
    char text[48];
    char string[49];

    // Intel puts spaces before the name of the Pentium 4, and NUL bytes after it
    const char * pentium_4 = "              Intel(R) Pentium(R) 4 CPU 2.80GHz";
    for (int i = 0; i < 48; i++)
    {
        text[i] = (i < 47) ? pentium_4[i] : '\0';
    }
    brand_registers(text, registers);
    cpu_brand_string(registers, string);
    CHECK(same(string, "Intel(R) Pentium(R) 4 CPU 2.80GHz"));

    // Runs of spaces become one space, and spaces at the end are dropped
    const char * core_2 = "Intel(R) Core(TM)2 Duo CPU     T7700  @ 2.40GHz ";
    for (int i = 0; i < 48; i++)
    {
        text[i] = core_2[i];
    }
    brand_registers(text, registers);
    cpu_brand_string(registers, string);
    CHECK(same(string, "Intel(R) Core(TM)2 Duo CPU T7700 @ 2.40GHz"));

    // All 48 bytes can be used, without a NUL byte
    for (int i = 0; i < 48; i++)
    {
        text[i] = (char) ('A' + i % 26);
    }
    text[5] = '\x01';
    brand_registers(text, registers);
    cpu_brand_string(registers, string);
    CHECK(string[48] == '\0' && string[5] == '?' && string[47] == 'V' && string[0] == 'A');

    for (int i = 0; i < 48; i++)
    {
        text[i] = (i < 10) ? ' ' : '\0';
    }
    brand_registers(text, registers);
    cpu_brand_string(registers, string);
    CHECK(same(string, ""));
}

static void test_cpu_feature_name(void)
{
    CHECK(same(cpu_feature_name(CPU_FEATURES_1_EDX, 0), "FPU"));
    CHECK(same(cpu_feature_name(CPU_FEATURES_1_EDX, 4), "TSC"));
    CHECK(same(cpu_feature_name(CPU_FEATURES_1_EDX, 23), "MMX"));
    CHECK(same(cpu_feature_name(CPU_FEATURES_1_EDX, 26), "SSE2"));
    CHECK(cpu_feature_name(CPU_FEATURES_1_EDX, 10) == NULL);
    CHECK(same(cpu_feature_name(CPU_FEATURES_1_ECX, 0), "SSE3"));
    CHECK(same(cpu_feature_name(CPU_FEATURES_1_ECX, 28), "AVX"));
    CHECK(same(cpu_feature_name(CPU_FEATURES_1_ECX, 31), "HYPERVISOR"));
    CHECK(same(cpu_feature_name(CPU_FEATURES_7_EBX, 5), "AVX2"));
    CHECK(same(cpu_feature_name(CPU_FEATURES_EXT_EDX, 29), "LM"));
    CHECK(same(cpu_feature_name(CPU_FEATURES_EXT_EDX, 31), "3DNOW"));
    CHECK(same(cpu_feature_name(CPU_FEATURES_EXT_ECX, 2), "SVM"));

    // The copies of leaf 1 EDX in leaf 0x80000001 EDX are not named twice
    CHECK(cpu_feature_name(CPU_FEATURES_EXT_EDX, 0) == NULL);
    CHECK(cpu_feature_name(CPU_FEATURES_EXT_EDX, 23) == NULL);

    CHECK(cpu_feature_name(CPU_FEATURES_WORDS, 0) == NULL);
    CHECK(cpu_feature_name(CPU_FEATURES_1_EDX, 32) == NULL);

    CHECK(same(cpu_cr0_bit_name(0), "PE"));
    CHECK(same(cpu_cr0_bit_name(2), "EM"));
    CHECK(same(cpu_cr0_bit_name(31), "PG"));
    CHECK(cpu_cr0_bit_name(6) == NULL);
}

static int cache_is(struct cpu_cache * cache, int level, int type, uint32_t size_kb, int ways, int line_size)
{
    return cache->level == level && cache->type == type && cache->size_kb == size_kb
           && cache->ways == ways && cache->line_size == line_size;
}

static void test_cpu_caches(void)
{
    struct cpu_cache cache;
    struct cpuid_registers registers;

    // Leaf 2 descriptors
    CHECK(cpu_cache_from_descriptor(0x2C, &cache) && cache_is(&cache, 1, CPU_CACHE_DATA, 32, 8, 64));
    CHECK(cpu_cache_from_descriptor(0x06, &cache) && cache_is(&cache, 1, CPU_CACHE_INSTRUCTION, 8, 4, 32));
    CHECK(cpu_cache_from_descriptor(0x43, &cache) && cache_is(&cache, 2, CPU_CACHE_UNIFIED, 512, 4, 32));
    CHECK(cpu_cache_from_descriptor(0x47, &cache) && cache_is(&cache, 3, CPU_CACHE_UNIFIED, 8192, 8, 64));
    CHECK(!cpu_cache_from_descriptor(0x00, &cache));
    CHECK(!cpu_cache_from_descriptor(0x01, &cache));   // A TLB
    CHECK(!cpu_cache_from_descriptor(0x40, &cache));   // No L2 or L3 cache
    CHECK(!cpu_cache_from_descriptor(0xFF, &cache));   // See leaf 4

    // Leaf 4: 32 KB L1 data cache, 8 ways, 64 sets of 64 bytes
    registers.eax = 0x21;
    registers.ebx = (7 << 22) | 63;
    registers.ecx = 63;
    registers.edx = 0;
    CHECK(cpu_cache_from_leaf_4(&registers, &cache) && cache_is(&cache, 1, CPU_CACHE_DATA, 32, 8, 64));

    // 12 MB L3 cache with 16 ways, 2 partitions, 6144 sets of 64 bytes
    registers.eax = 0x63;
    registers.ebx = (15 << 22) | (1 << 12) | 63;
    registers.ecx = 6143;
    CHECK(cpu_cache_from_leaf_4(&registers, &cache) && cache_is(&cache, 3, CPU_CACHE_UNIFIED, 12288, 16, 64));

    registers.eax |= 1 << 9;   // Fully associative
    CHECK(cpu_cache_from_leaf_4(&registers, &cache) && cache.ways == CPU_CACHE_FULLY_ASSOCIATIVE);

    registers.eax = 0x20;      // No more caches
    CHECK(!cpu_cache_from_leaf_4(&registers, &cache));
    registers.eax = 0x24;      // Not a known type
    CHECK(!cpu_cache_from_leaf_4(&registers, &cache));

    // Leaf 0x80000005: 64 KB, 2-way, 64-byte lines (Athlon)
    CHECK(cpu_cache_from_l1_register(0x40020140, CPU_CACHE_DATA, &cache)
          && cache_is(&cache, 1, CPU_CACHE_DATA, 64, 2, 64));
    CHECK(cpu_cache_from_l1_register(0x20FF0120, CPU_CACHE_INSTRUCTION, &cache)
          && cache_is(&cache, 1, CPU_CACHE_INSTRUCTION, 32, CPU_CACHE_FULLY_ASSOCIATIVE, 32));
    CHECK(!cpu_cache_from_l1_register(0, CPU_CACHE_DATA, &cache));

    // Leaf 0x80000006: L2 in ECX, L3 in EDX (AMD)
    CHECK(cpu_cache_from_l2_register(0x02006140, &cache) && cache_is(&cache, 2, CPU_CACHE_UNIFIED, 512, 8, 64));
    CHECK(cpu_cache_from_l2_register(0x01008140, &cache) && cache_is(&cache, 2, CPU_CACHE_UNIFIED, 256, 16, 64));
    CHECK(cpu_cache_from_l2_register(0x0100F040, &cache) && cache.ways == CPU_CACHE_FULLY_ASSOCIATIVE);
    CHECK(cpu_cache_from_l2_register(0x01009040, &cache) && cache.ways == 0);   // Ways told elsewhere
    CHECK(!cpu_cache_from_l2_register(0x01000040, &cache));   // Off
    CHECK(!cpu_cache_from_l2_register(0x00006040, &cache));
    CHECK(cpu_cache_from_l3_register((32u << 18) | (0x8 << 12) | 64, &cache)
          && cache_is(&cache, 3, CPU_CACHE_UNIFIED, 16384, 16, 64));
    CHECK(!cpu_cache_from_l3_register(0, &cache));
}

static void test_isa_format(void)
{
    char text[16];

    isa_format_hex(0x3F8, 3, text);
    CHECK(same(text, "3F8"));
    isa_format_hex(0x61, 3, text);
    CHECK(same(text, "061"));
    isa_format_hex(0, 1, text);
    CHECK(same(text, "0"));
    isa_format_hex(0x1234ABCD, 8, text);
    CHECK(same(text, "1234ABCD"));
    isa_format_hex(0xABCDE, 2, text);     // More digits when the value needs them
    CHECK(same(text, "ABCDE"));
    isa_format_hex(5, 12, text);          // At most 8
    CHECK(same(text, "00000005"));

    isa_format_range(0x3F8, 0x3FF, text);
    CHECK(same(text, "3F8-3FF"));
    isa_format_range(0x61, 0x61, text);
    CHECK(same(text, "061"));
    isa_format_range(0x000, 0x00F, text);
    CHECK(same(text, "000-00F"));
    isa_format_range(0x778, 0xF40, text);
    CHECK(same(text, "778-F40"));
}

static void test_isa_ranges(void)
{
    struct isa_port_range ranges[2] = { { 0x220, 0x22F }, { 0x3F6, 0x3F6 } };

    CHECK(isa_ranges_overlap(0x220, 0x22F, 0x22F, 0x230));
    CHECK(isa_ranges_overlap(0x220, 0x22F, 0x200, 0x2FF));
    CHECK(isa_ranges_overlap(0x225, 0x225, 0x220, 0x22F));
    CHECK(!isa_ranges_overlap(0x220, 0x22F, 0x230, 0x23F));
    CHECK(!isa_ranges_overlap(0x230, 0x23F, 0x220, 0x22F));

    CHECK(isa_range_in_list(0x3F4, 0x3F7, ranges, 2));
    CHECK(isa_range_in_list(0x210, 0x220, ranges, 2));
    CHECK(!isa_range_in_list(0x3F7, 0x3FF, ranges, 2));
    CHECK(!isa_range_in_list(0x220, 0x22F, ranges, 0));
}

static void test_isa_decode(void)
{
    CHECK(same(isa_floppy_drive_name(4), "1.44 MB 3.5\""));
    CHECK(same(isa_floppy_drive_name(2), "1.2 MB 5.25\""));
    CHECK(same(isa_floppy_drive_name(5), "2.88 MB 3.5\""));
    CHECK(same(isa_floppy_drive_name(6), "2.88 MB 3.5\""));
    CHECK(isa_floppy_drive_name(0) == NULL);
    CHECK(isa_floppy_drive_name(7) == NULL);
    CHECK(isa_floppy_drive_name(15) == NULL);
    CHECK(same(isa_floppy_controller_name(0x90), "82077AA"));
    CHECK(same(isa_floppy_controller_name(0x80), "NEC 765"));
    CHECK(isa_floppy_controller_name(0x81) == NULL);

    CHECK(same(isa_sound_blaster_name(1, 5), "Sound Blaster 1.x"));
    CHECK(same(isa_sound_blaster_name(2, 0), "Sound Blaster 1.5"));
    CHECK(same(isa_sound_blaster_name(2, 1), "Sound Blaster 2.0"));
    CHECK(same(isa_sound_blaster_name(2, 2), "Sound Blaster 2.0"));
    CHECK(same(isa_sound_blaster_name(3, 0), "Sound Blaster Pro"));
    CHECK(same(isa_sound_blaster_name(3, 2), "Sound Blaster Pro 2"));
    CHECK(same(isa_sound_blaster_name(4, 5), "Sound Blaster 16"));
    CHECK(same(isa_sound_blaster_name(4, 11), "Sound Blaster 16"));
    CHECK(same(isa_sound_blaster_name(4, 13), "Sound Blaster 16 or AWE32"));
    CHECK(same(isa_sound_blaster_name(4, 16), "Sound Blaster AWE64"));
    CHECK(same(isa_sound_blaster_name(0, 0), "Sound Blaster compatible"));

    struct isa_equipment equipment;

    // QEMU's: 1 floppy drive, FPU, PS/2 mouse, 80x25 color, 1 serial and 1
    // parallel port
    isa_decode_equipment(0x4227, &equipment);
    CHECK(equipment.floppy_drives == 1 && equipment.fpu && equipment.ps2_mouse && equipment.video == 2);
    CHECK(equipment.serial_ports == 1 && equipment.parallel_ports == 1);
    // Bits 7-6 count the drives only when bit 0 is set
    isa_decode_equipment(0x00C0, &equipment);
    CHECK(equipment.floppy_drives == 0 && !equipment.fpu && !equipment.ps2_mouse);
    isa_decode_equipment(0xCE71, &equipment);
    CHECK(equipment.floppy_drives == 2 && equipment.video == 3);
    CHECK(equipment.serial_ports == 7 && equipment.parallel_ports == 3);
}

// The initiation key of the Plug and Play ISA Specification
static const uint8_t isa_spec_key[ISAPNP_KEY_LENGTH] = {
    0x6A, 0xB5, 0xDA, 0xED, 0xF6, 0xFB, 0x7D, 0xBE, 0xDF, 0x6F, 0x37, 0x1B, 0x0D, 0x86, 0xC3, 0x61,
    0xB0, 0x58, 0x2C, 0x16, 0x8B, 0x45, 0xA2, 0xD1, 0xE8, 0x74, 0x3A, 0x9D, 0xCE, 0xE7, 0x73, 0x39
};

static void test_isapnp_lfsr(void)
{
    uint8_t key[ISAPNP_KEY_LENGTH];
    int matches = 1;

    isapnp_initiation_key(key);

    for (int i = 0; i < ISAPNP_KEY_LENGTH; i++)
    {
        matches = matches && key[i] == isa_spec_key[i];
    }

    CHECK(matches);

    CHECK(isapnp_lfsr_step(0x6A, 0) == 0xB5);
    CHECK(isapnp_lfsr_step(0x6A, 1) == 0x35);
    CHECK(isapnp_lfsr_step(0x01, 0) == 0x80);
    CHECK(isapnp_lfsr_step(0x03, 0) == 0x01);

    // CTL0045, serial number 0x12345678
    static const uint8_t creative[8] = { 0x0E, 0x8C, 0x00, 0x45, 0x78, 0x56, 0x34, 0x12 };
    static const uint8_t zero[8] = { 0 };
    static const uint8_t pnp0a03[8] = { 0x41, 0xD0, 0x0A, 0x03, 0xFF, 0xFF, 0xFF, 0xFF };

    CHECK(isapnp_checksum(creative) == 0x4E);
    CHECK(isapnp_checksum(zero) == 0xB5);
    CHECK(isapnp_checksum(pnp0a03) == 0x23);
}

static void test_isapnp_decode_id(void)
{
    static const uint8_t pnp0a03[4] = { 0x41, 0xD0, 0x0A, 0x03 };
    static const uint8_t ctl0045[4] = { 0x0E, 0x8C, 0x00, 0x45 };
    static const uint8_t zero[4] = { 0, 0, 0, 0 };
    static const uint8_t last[4] = { 0x6B, 0x5A, 0xFF, 0xEE };     // "ZZZ", the last letters
    char text[ISAPNP_ID_SIZE];

    isapnp_decode_id(pnp0a03, text);
    CHECK(same(text, "PNP0A03"));
    isapnp_decode_id(ctl0045, text);
    CHECK(same(text, "CTL0045"));
    isapnp_decode_id(zero, text);
    CHECK(same(text, "???0000"));
    isapnp_decode_id(last, text);
    CHECK(same(text, "ZZZFFEE"));
}

// The resource data of a made-up card: the card's name, then two logical
// devices, the first with a name, a compatible ID and its possible
// resources, and the end tag with its checksum
static const uint8_t isa_test_resources[] = {
    0x0A, 0x10, 0x01,                                   // PnP version 1.0, vendor version 1
    0x82, 0x14, 0x00,                                   // ANSI name, 20 bytes
    'C', 'r', 'e', 'a', 't', 'i', 'v', 'e', ' ', 'S', 'B', '1', '6', ' ', 'P', 'n', 'P', ' ', ' ', ' ',
    0x15, 0x0E, 0x8C, 0x00, 0x31, 0x00,                 // Logical device CTL0031, flags
    0x82, 0x05, 0x00, 'A', 'u', 'd', 'i', 'o',          // Its name
    0x1C, 0x41, 0xD0, 0xB0, 0x03,                       // Compatible ID PNPB003
    0x1C, 0x41, 0xD0, 0xB0, 0x04,                       // A second one, not kept
    0x31, 0x00,                                         // Start dependent function
    0x22, 0x20, 0x00,                                   // IRQ 5
    0x2A, 0x02, 0x08,                                   // DMA 1
    0x47, 0x01, 0x20, 0x02, 0x80, 0x02, 0x20, 0x10,     // I/O 0x220-0x280
    0x38,                                               // End dependent functions
    0x15, 0x0E, 0x8C, 0x70, 0x01, 0x00,                 // Logical device CTL7001
    0x1C, 0x41, 0xD0, 0xB0, 0x2F,                       // Compatible ID PNPB02F
    0x4B, 0x00, 0x02, 0x08,                             // Fixed I/O 0x200, 8 ports
    0x82, 0x04, 0x00, 'G', 'a', 'm', 'e',               // Its name
    0x79, 0x00                                          // End tag, checksum set below
};

// Makes the checksum of the end tag of a copy of the data right
static void set_resource_checksum(uint8_t * data, uint32_t length)
{
    uint8_t sum = 0;

    for (uint32_t i = 0; i + 1 < length; i++)
    {
        sum = (uint8_t) (sum + data[i]);
    }

    data[length - 1] = (uint8_t) (0x100 - sum);
}

static void parse_test_resources(const uint8_t * data, uint32_t length, struct isapnp_card * card)
{
    card->resource_problems = 0;
    isapnp_parse_resources(data, length, card);
}

static void test_isapnp_parse(void)
{
    static struct isapnp_card card;
    uint8_t data[sizeof(isa_test_resources)];
    uint32_t length = sizeof(isa_test_resources);

    for (uint32_t i = 0; i < length; i++)
    {
        data[i] = isa_test_resources[i];
    }

    set_resource_checksum(data, length);
    parse_test_resources(data, length, &card);
    CHECK(card.resource_problems == 0);
    CHECK(card.pnp_version == 0x10);
    CHECK(same(card.name, "Creative SB16 PnP"));   // Without the spaces at the end
    CHECK(card.device_count == 2);
    CHECK(same(card.devices[0].id, "CTL0031"));
    CHECK(same(card.devices[0].name, "Audio"));
    CHECK(same(card.devices[0].compatible_id, "PNPB003"));
    CHECK(same(card.devices[1].id, "CTL7001"));
    CHECK(same(card.devices[1].name, "Game"));
    CHECK(same(card.devices[1].compatible_id, "PNPB02F"));
    CHECK(!card.devices[0].active && card.devices[0].dma[0] == ISAPNP_NO_DMA && card.devices[0].io[0] == 0);

    // A checksum of 0 means that there is none
    data[length - 1] = 0;
    parse_test_resources(data, length, &card);
    CHECK(card.resource_problems == 0);
    data[length - 1] = 0x55;
    parse_test_resources(data, length, &card);
    CHECK(card.resource_problems == ISAPNP_RESOURCE_BAD_CHECKSUM && card.device_count == 2);
    set_resource_checksum(data, length);

    // Cut before the end tag: what was read is kept
    parse_test_resources(data, length - 2, &card);
    CHECK(card.resource_problems == ISAPNP_RESOURCE_NO_END && card.device_count == 2);
    CHECK(same(card.devices[1].name, "Game"));
    // Cut in the middle of a tag
    parse_test_resources(data, 36, &card);
    CHECK(card.resource_problems == ISAPNP_RESOURCE_BAD_LENGTH && card.device_count == 1);
    CHECK(same(card.devices[0].id, "CTL0031") && card.devices[0].name[0] == '\0');
    // Cut in the header of a large tag
    parse_test_resources(data, 5, &card);
    CHECK(card.resource_problems == ISAPNP_RESOURCE_BAD_LENGTH && card.name[0] == '\0');
    parse_test_resources(data, 0, &card);
    CHECK(card.resource_problems == ISAPNP_RESOURCE_NO_END && card.device_count == 0);

    // A name with a character that cannot be printed, a NUL and more
    static const uint8_t odd_name[] = { 0x82, 0x07, 0x00, 'A', 0x01, 'B', '\0', 'C', 'D', 'E', 0x78 };
    parse_test_resources(odd_name, sizeof(odd_name), &card);
    CHECK(same(card.name, "A?B") && card.resource_problems == 0);

    // A name longer than the field is cut
    uint8_t long_name[3 + 100 + 1];
    long_name[0] = 0x82;
    long_name[1] = 100;
    long_name[2] = 0;
    for (int i = 0; i < 100; i++)
    {
        long_name[3 + i] = (uint8_t) ('a' + i % 26);
    }
    long_name[103] = 0x78;
    parse_test_resources(long_name, sizeof(long_name), &card);
    CHECK(strlen(card.name) == ISAPNP_NAME_SIZE - 1 && card.name[0] == 'a' && card.name[26] == 'a');

    // More logical devices than are kept; the names of the others are not
    // given to the last kept one
    uint8_t many[10 * 6 + 8 + 2];
    uint32_t position = 0;
    for (int i = 0; i < 10; i++)
    {
        many[position++] = 0x15;
        many[position++] = 0x41;
        many[position++] = 0xD0;
        many[position++] = 0x00;
        many[position++] = (uint8_t) i;
        many[position++] = 0x00;
    }
    many[position++] = 0x82;
    many[position++] = 0x05;
    many[position++] = 0x00;
    many[position++] = 'L';
    many[position++] = 'a';
    many[position++] = 's';
    many[position++] = 't';
    many[position++] = '!';
    many[position++] = 0x79;
    many[position++] = 0x00;
    parse_test_resources(many, position, &card);
    CHECK(card.device_count == ISAPNP_MAX_DEVICES && card.resource_problems == ISAPNP_RESOURCE_TOO_MANY);
    CHECK(same(card.devices[7].id, "PNP0007") && card.devices[7].name[0] == '\0');

    // A name after the first logical device is that device's, not the card's
    static const uint8_t device_name[] = { 0x15, 0x41, 0xD0, 0x05, 0x01, 0x00, 0x82, 0x02, 0x00, 'X', 'Y', 0x78 };
    parse_test_resources(device_name, sizeof(device_name), &card);
    CHECK(card.name[0] == '\0' && same(card.devices[0].name, "XY") && same(card.devices[0].id, "PNP0501"));
}

static void test_isapnp_read_ports(void)
{
    uint16_t ports[ISAPNP_MAX_READ_PORTS];
    struct isa_port_range game_port[1] = { { 0x200, 0x207 } };
    struct isa_port_range everything[1] = { { 0x200, 0x3FF } };
    struct isa_port_range single[1] = { { 0x200, 0x200 } };

    CHECK(isapnp_choose_read_ports(NULL, 0, ports, ISAPNP_MAX_READ_PORTS) == 4);
    CHECK(ports[0] == 0x203 && ports[1] == 0x243 && ports[2] == 0x283 && ports[3] == 0x2C3);

    CHECK(isapnp_choose_read_ports(game_port, 1, ports, 2) == 2);
    CHECK(ports[0] == 0x20B && ports[1] == 0x24B);

    // The cards answer at the whole block of 4 ports, 0x200-0x203
    CHECK(isapnp_choose_read_ports(single, 1, ports, 1) == 1 && ports[0] == 0x207);
    CHECK(isapnp_choose_read_ports(everything, 1, ports, ISAPNP_MAX_READ_PORTS) == 0);

    // Every read port has bits 1-0 set and is in the range
    struct isa_port_range many[3] = { { 0x200, 0x2F0 }, { 0x300, 0x3EF }, { 0x3F8, 0x3FB } };
    uint8_t count = isapnp_choose_read_ports(many, 3, ports, ISAPNP_MAX_READ_PORTS);
    CHECK(count == 2 && ports[0] == 0x2F7 && ports[1] == 0x3F3);
}

// A simulated ISA bus with Plug and Play cards that follow the states of
// the specification, for isapnp_scan()

#define SIM_WAIT_FOR_KEY  0
#define SIM_SLEEP         1
#define SIM_ISOLATION     2
#define SIM_CONFIG        3

#define SIM_MAX_CARDS     10

struct sim_card
{
    uint8_t serial_id[ISAPNP_SERIAL_ID_LENGTH];
    const uint8_t * resources;
    uint32_t resource_length;
    uint8_t registers[ISAPNP_MAX_DEVICES][256];     // The registers of the logical devices
    int state;
    uint8_t csn;
    int key_position;
    int bit;                // The bit of the serial identifier in the isolation
    uint32_t pointer;       // Into the serial identifier and the resource data
    uint8_t logical_device;
    int slowness;           // Status reads that say "not ready" before each byte
    int waited;
    int never_ready;
};

struct sim_bus
{
    struct sim_card cards[SIM_MAX_CARDS];
    int card_count;
    uint8_t address;
    uint16_t read_port;
    int pair_second;        // The next isolation read is the second of a pair
    int driven;             // A card drove the first read of the pair
    uint16_t conflict_port; // A device that always answers conflict_value
    uint8_t conflict_value;
    uint16_t noise_port;    // A device that answers 0 after noise_after reads
    int noise_after;
    int noise_reads;
    int forbidden_writes;   // Writes that would change a configuration
    int allow_config;       // Writes of the logical device registers are allowed
    int keys;
    uint32_t delay;
};

static uint8_t sim_checksum(const uint8_t id[8])
{
    uint8_t value = 0x6A;

    for (int i = 0; i < 64; i++)
    {
        int bit = (id[i >> 3] >> (i & 7)) & 1;
        int feedback = (value & 1) ^ ((value >> 1) & 1) ^ bit;

        value = (uint8_t) ((value >> 1) | (feedback << 7));
    }

    return value;
}

static void sim_init(struct sim_bus * bus)
{
    uint8_t * bytes = (uint8_t *) bus;

    for (size_t i = 0; i < sizeof(*bus); i++)
    {
        bytes[i] = 0;
    }
}

static struct sim_card * sim_add_card(struct sim_bus * bus, const uint8_t vendor[4], uint32_t serial,
                                      const uint8_t * resources, uint32_t length)
{
    struct sim_card * card = &bus->cards[bus->card_count++];

    for (int i = 0; i < 4; i++)
    {
        card->serial_id[i] = vendor[i];
        card->serial_id[4 + i] = (uint8_t) (serial >> (8 * i));
    }

    card->serial_id[8] = sim_checksum(card->serial_id);
    card->resources = resources;
    card->resource_length = length;
    card->state = SIM_WAIT_FOR_KEY;

    for (int device = 0; device < ISAPNP_MAX_DEVICES; device++)
    {
        card->registers[device][0x74] = 4;
        card->registers[device][0x75] = 4;
    }

    return card;
}

static int sim_card_bit(struct sim_card * card)
{
    return (card->serial_id[card->bit / 8] >> (card->bit % 8)) & 1;
}

static void sim_write_data(struct sim_bus * bus, uint8_t value)
{
    uint8_t reg = bus->address;

    if (reg >= 0x30 && bus->allow_config)
    {
        for (int i = 0; i < bus->card_count; i++)
        {
            struct sim_card * card = &bus->cards[i];

            if (card->state == SIM_CONFIG && card->logical_device < ISAPNP_MAX_DEVICES)
            {
                card->registers[card->logical_device][reg] = value;
            }
        }

        return;
    }

    if (reg >= 0x30 || (reg == ISAPNP_REG_CONFIG_CONTROL && (value & ISAPNP_CONTROL_RESET)))
    {
        bus->forbidden_writes++;
        return;
    }

    for (int i = 0; i < bus->card_count; i++)
    {
        struct sim_card * card = &bus->cards[i];

        if (card->state == SIM_WAIT_FOR_KEY)
        {
            continue;
        }

        switch (reg)
        {
            case ISAPNP_REG_SET_READ_PORT:
                if (card->state == SIM_ISOLATION)
                {
                    bus->read_port = (uint16_t) ((value << 2) | 3);
                }
                break;
            case ISAPNP_REG_CONFIG_CONTROL:
                if (value & ISAPNP_CONTROL_RESET_CSN)
                {
                    card->csn = 0;
                }
                if (value & ISAPNP_CONTROL_WAIT_FOR_KEY)
                {
                    card->state = SIM_WAIT_FOR_KEY;
                }
                break;
            case ISAPNP_REG_WAKE:
                if (value == card->csn)
                {
                    card->state = (card->csn == 0) ? SIM_ISOLATION : SIM_CONFIG;
                    card->bit = 0;
                    card->pointer = 0;
                }
                else
                {
                    card->state = SIM_SLEEP;
                }
                break;
            case ISAPNP_REG_CSN:
                if (card->state == SIM_ISOLATION && card->bit == 72)
                {
                    card->csn = value;
                    card->state = SIM_CONFIG;
                }
                break;
            case ISAPNP_REG_LOGICAL_DEVICE:
                if (card->state == SIM_CONFIG)
                {
                    card->logical_device = value;
                }
                break;
            default:
                break;
        }
    }
}

static void sim_out(void * context, uint16_t port, uint8_t value)
{
    struct sim_bus * bus = context;

    if (port == ISAPNP_ADDRESS_PORT)
    {
        bus->address = value;

        if (value == ISAPNP_REG_ISOLATION)
        {
            bus->pair_second = 0;
        }

        // The cards in Wait for Key look for the initiation key
        for (int i = 0; i < bus->card_count; i++)
        {
            struct sim_card * card = &bus->cards[i];

            if (card->state != SIM_WAIT_FOR_KEY)
            {
                continue;
            }

            if (value == isa_spec_key[card->key_position])
            {
                card->key_position++;
            }
            else
            {
                card->key_position = (value == isa_spec_key[0]) ? 1 : 0;
            }

            if (card->key_position == ISAPNP_KEY_LENGTH)
            {
                card->key_position = 0;
                card->state = SIM_SLEEP;
                bus->keys++;
            }
        }
    }
    else if (port == ISAPNP_WRITE_DATA_PORT)
    {
        sim_write_data(bus, value);
    }
}

static uint8_t sim_isolation_read(struct sim_bus * bus)
{
    if (!bus->pair_second)
    {
        bus->pair_second = 1;
        bus->driven = 0;

        for (int i = 0; i < bus->card_count; i++)
        {
            struct sim_card * card = &bus->cards[i];

            if (card->state == SIM_ISOLATION && card->bit < 72 && sim_card_bit(card))
            {
                bus->driven = 1;
            }
        }

        return bus->driven ? 0x55 : 0xFF;
    }

    bus->pair_second = 0;

    // The cards with a 0 that saw another card drive the bus go to Sleep
    for (int i = 0; i < bus->card_count; i++)
    {
        struct sim_card * card = &bus->cards[i];

        if (card->state == SIM_ISOLATION && card->bit < 72)
        {
            if (bus->driven && !sim_card_bit(card))
            {
                card->state = SIM_SLEEP;
            }
            else
            {
                card->bit++;
            }
        }
    }

    return bus->driven ? 0xAA : 0xFF;
}

static uint8_t sim_in(void * context, uint16_t port)
{
    struct sim_bus * bus = context;

    if (port == bus->conflict_port && port != 0)
    {
        return bus->conflict_value;
    }

    if (port == bus->noise_port && port != 0)
    {
        return (bus->noise_reads++ < bus->noise_after) ? 0xFF : 0x00;
    }

    if (port != bus->read_port || port == 0)
    {
        return 0xFF;
    }

    if (bus->address == ISAPNP_REG_ISOLATION)
    {
        return sim_isolation_read(bus);
    }

    for (int i = 0; i < bus->card_count; i++)
    {
        struct sim_card * card = &bus->cards[i];

        if (card->state != SIM_CONFIG)
        {
            continue;
        }

        switch (bus->address)
        {
            case ISAPNP_REG_STATUS:
                if (card->never_ready || card->waited < card->slowness)
                {
                    card->waited++;
                    return 0x00;
                }
                return 0x01;
            case ISAPNP_REG_RESOURCE_DATA:
            {
                uint32_t pointer = card->pointer++;

                card->waited = 0;

                if (pointer < ISAPNP_SERIAL_ID_LENGTH)
                {
                    return card->serial_id[pointer];
                }

                pointer -= ISAPNP_SERIAL_ID_LENGTH;
                return (pointer < card->resource_length) ? card->resources[pointer] : 0x00;
            }
            case ISAPNP_REG_CSN:
                return card->csn;
            case ISAPNP_REG_LOGICAL_DEVICE:
                return card->logical_device;
            default:
                if (bus->address >= 0x30 && card->logical_device < ISAPNP_MAX_DEVICES)
                {
                    return card->registers[card->logical_device][bus->address];
                }
                return 0xFF;
        }
    }

    return 0xFF;
}

static void sim_delay(void * context, uint32_t microseconds)
{
    struct sim_bus * bus = context;

    bus->delay += microseconds;
}

static int sim_all_waiting_for_key(struct sim_bus * bus)
{
    for (int i = 0; i < bus->card_count; i++)
    {
        if (bus->cards[i].state != SIM_WAIT_FOR_KEY)
        {
            return 0;
        }
    }

    return 1;
}

// The scan result is large, so it is kept out of the stack
static struct isapnp_result sim_result;
static uint8_t sim_buffer[ISAPNP_RESOURCE_MAX];

static void sim_scan(struct sim_bus * bus, const struct isa_port_range * used, uint32_t used_count, uint32_t size)
{
    struct isapnp_bus pnp_bus = { sim_out, sim_in, sim_delay, bus };

    isapnp_scan(&pnp_bus, used, used_count, sim_buffer, size, &sim_result);
}

// Returns the card of the result with the serial number, or NULL
static struct isapnp_card * sim_find(uint32_t serial)
{
    for (int i = 0; i < sim_result.card_count; i++)
    {
        if (sim_result.cards[i].serial_number == serial)
        {
            return &sim_result.cards[i];
        }
    }

    return NULL;
}

static const uint8_t sim_creative[4] = { 0x0E, 0x8C, 0x00, 0x45 };     // CTL0045
static const uint8_t sim_pnp0600[4] = { 0x41, 0xD0, 0x06, 0x00 };      // PNP0600
static const uint8_t sim_other[4] = { 0x11, 0x22, 0x33, 0x44 };

static void test_isapnp_scan_no_cards(void)
{
    static struct sim_bus bus;
    struct isa_port_range game_port[1] = { { 0x200, 0x207 } };

    sim_init(&bus);
    sim_scan(&bus, game_port, 1, sizeof(sim_buffer));
    CHECK(sim_result.status == ISAPNP_STATUS_NO_CARDS);
    CHECK(sim_result.card_count == 0 && sim_result.read_port == 0x20B);
    CHECK(sim_result.ports_tried == 1 && sim_result.ports_skipped == 0 && sim_result.checksum_errors == 0);
    // One isolation: 1 ms, then 72 pairs 250 us apart
    CHECK(bus.delay == 1000 + 72 * 250);
    CHECK(bus.forbidden_writes == 0);

    // No free read port: the key is not even sent
    struct isa_port_range everything[1] = { { 0x000, 0xFFFF } };
    sim_init(&bus);
    sim_add_card(&bus, sim_creative, 1, isa_test_resources, sizeof(isa_test_resources));
    sim_scan(&bus, everything, 1, sizeof(sim_buffer));
    CHECK(sim_result.status == ISAPNP_STATUS_NO_READ_PORT && sim_result.ports_tried == 0);
    CHECK(bus.keys == 0 && bus.delay == 0 && sim_all_waiting_for_key(&bus));

    // Something answers at every read port
    sim_init(&bus);
    bus.conflict_port = 0x203;
    bus.conflict_value = 0x00;
    struct isa_port_range most[1] = { { 0x204, 0x3FF } };
    sim_scan(&bus, most, 1, sizeof(sim_buffer));
    CHECK(sim_result.status == ISAPNP_STATUS_NO_READ_PORT && sim_result.ports_skipped == 1);
}

static void test_isapnp_scan_one_card(void)
{
    static struct sim_bus bus;
    uint8_t resources[sizeof(isa_test_resources)];

    for (uint32_t i = 0; i < sizeof(resources); i++)
    {
        resources[i] = isa_test_resources[i];
    }

    set_resource_checksum(resources, sizeof(resources));
    sim_init(&bus);

    struct sim_card * sim_card = sim_add_card(&bus, sim_creative, 0x12345678, resources, sizeof(resources));

    // The BIOS gave it CSN 5 and set up both logical devices; the second
    // is not active
    sim_card->csn = 5;
    sim_card->registers[0][0x30] = 0x01;
    sim_card->registers[0][0x60] = 0x02;
    sim_card->registers[0][0x61] = 0x20;
    sim_card->registers[0][0x62] = 0x03;
    sim_card->registers[0][0x63] = 0x30;
    sim_card->registers[0][0x64] = 0x03;
    sim_card->registers[0][0x65] = 0x88;
    sim_card->registers[0][0x70] = 0x05;
    sim_card->registers[0][0x71] = 0x02;
    sim_card->registers[0][0x74] = 0x01;
    sim_card->registers[0][0x75] = 0x05;
    sim_card->registers[1][0x60] = 0x02;
    sim_card->registers[1][0x61] = 0x00;

    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.status == ISAPNP_STATUS_CARDS && sim_result.card_count == 1);
    CHECK(sim_result.read_port == 0x203 && sim_result.ports_tried == 1 && sim_result.checksum_errors == 0);
    CHECK(!sim_result.more_cards);

    struct isapnp_card * card = &sim_result.cards[0];

    CHECK(card->csn == 1 && sim_card->csn == 1);    // Numbered again from 1
    CHECK(same(card->vendor_id, "CTL0045") && card->serial_number == 0x12345678);
    CHECK(card->serial_id[8] == 0x4E);
    CHECK(card->resource_problems == 0 && card->resource_length == sizeof(resources));
    CHECK(same(card->name, "Creative SB16 PnP") && card->pnp_version == 0x10);
    CHECK(card->device_count == 2);

    struct isapnp_device * audio = &card->devices[0];
    struct isapnp_device * game = &card->devices[1];

    CHECK(same(audio->id, "CTL0031") && same(audio->name, "Audio") && audio->active);
    CHECK(audio->io[0] == 0x220 && audio->io[1] == 0x330 && audio->io[2] == 0x388 && audio->io[3] == 0);
    CHECK(audio->irq[0] == 5 && audio->irq[1] == 0);
    CHECK(audio->dma[0] == 1 && audio->dma[1] == 5);
    CHECK(same(game->id, "CTL7001") && !game->active && game->io[0] == 0x200);
    CHECK(game->dma[0] == ISAPNP_NO_DMA && game->irq[0] == 0);

    // Only read, and the cards are back in Wait for Key
    CHECK(bus.forbidden_writes == 0 && bus.keys == 1 && sim_all_waiting_for_key(&bus));
    CHECK(sim_card->registers[0][0x30] == 0x01 && sim_card->registers[1][0x30] == 0x00);
}

// isapnp_activate() after a scan: only the device of that card changes
static void test_isapnp_activate(void)
{
    static struct sim_bus bus;

    sim_init(&bus);

    struct sim_card * first = sim_add_card(&bus, sim_creative, 0x00000001, isa_test_resources,
                                           sizeof(isa_test_resources));
    struct sim_card * second = sim_add_card(&bus, sim_creative, 0x00000002, isa_test_resources,
                                            sizeof(isa_test_resources));

    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.card_count == 2 && sim_all_waiting_for_key(&bus));

    struct isapnp_bus pnp = { sim_out, sim_in, sim_delay, &bus };
    struct isapnp_device settings = sim_result.cards[1].devices[0];

    settings.io[0] = 0x240;
    settings.io[1] = 0x330;
    settings.irq[0] = 10;
    settings.dma[0] = 3;
    settings.dma[1] = 6;
    bus.allow_config = 1;
    isapnp_activate(&pnp, sim_result.cards[1].csn, 0, &settings);

    uint8_t * audio = second->registers[0];

    CHECK(audio[0x30] == 0x01 && audio[0x60] == 0x02 && audio[0x61] == 0x40 && audio[0x62] == 0x03);
    CHECK(audio[0x63] == 0x30 && audio[0x64] == 0x00 && audio[0x65] == 0x00);
    CHECK(audio[0x70] == 10 && audio[0x71] == ISAPNP_IRQ_TYPE_EDGE_HIGH && audio[0x72] == 0 && audio[0x73] == 0);
    CHECK(audio[0x74] == 3 && audio[0x75] == 6);
    CHECK(second->registers[1][0x30] == 0x00 && first->registers[0][0x30] == 0x00);
    CHECK(first->registers[0][0x70] == 0 && first->registers[0][0x74] == 4);
    // The key reached both cards in the scan and again here
    CHECK(sim_all_waiting_for_key(&bus) && bus.forbidden_writes == 0 && bus.keys == 4);
}

static void test_isapnp_scan_cards(void)
{
    static struct sim_bus bus;
    static const uint8_t short_resources[] = { 0x15, 0x41, 0xD0, 0x06, 0x00, 0x00, 0x79, 0x00 };

    // Three cards; two of the same kind differ only in the serial number
    sim_init(&bus);
    sim_add_card(&bus, sim_creative, 0x00000001, isa_test_resources, sizeof(isa_test_resources));
    sim_add_card(&bus, sim_creative, 0x80000000, isa_test_resources, sizeof(isa_test_resources));
    sim_add_card(&bus, sim_pnp0600, 0xFFFFFFFF, short_resources, sizeof(short_resources));
    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.status == ISAPNP_STATUS_CARDS && sim_result.card_count == 3);
    CHECK(sim_result.checksum_errors == 0 && bus.forbidden_writes == 0 && sim_all_waiting_for_key(&bus));

    int csns_seen = 0;

    for (int i = 0; i < 3; i++)
    {
        struct isapnp_card * card = &sim_result.cards[i];

        CHECK(card->csn == i + 1);
        csns_seen |= 1 << card->csn;
    }

    CHECK(csns_seen == 0x0E);

    struct isapnp_card * first = sim_find(0x00000001);
    struct isapnp_card * second = sim_find(0x80000000);
    struct isapnp_card * third = sim_find(0xFFFFFFFF);

    CHECK(first != NULL && second != NULL && third != NULL);

    if (first != NULL && second != NULL && third != NULL)
    {
        CHECK(same(first->vendor_id, "CTL0045") && same(second->vendor_id, "CTL0045"));
        CHECK(same(third->vendor_id, "PNP0600") && third->device_count == 1);
        CHECK(same(third->devices[0].id, "PNP0600") && third->name[0] == '\0');
        // The checksum of the resource data of the test is 0: no checksum
        CHECK(first->resource_problems == 0 && third->resource_problems == 0);
        CHECK(first->device_count == 2 && second->device_count == 2);

        // Each card has the CSN of its result
        for (int i = 0; i < 3; i++)
        {
            struct isapnp_card * card = sim_find((uint32_t) bus.cards[i].serial_id[4]
                                                 | ((uint32_t) bus.cards[i].serial_id[7] << 24)
                                                 | ((uint32_t) bus.cards[i].serial_id[5] << 8)
                                                 | ((uint32_t) bus.cards[i].serial_id[6] << 16));

            CHECK(card != NULL && card->csn == bus.cards[i].csn);
        }
    }

    // More cards than are kept
    sim_init(&bus);
    for (uint32_t i = 0; i < ISAPNP_MAX_CARDS + 1; i++)
    {
        sim_add_card(&bus, sim_other, 100 + i, short_resources, sizeof(short_resources));
    }
    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.card_count == ISAPNP_MAX_CARDS && sim_result.more_cards);
    CHECK(sim_result.status == ISAPNP_STATUS_CARDS && sim_all_waiting_for_key(&bus));
}

static void test_isapnp_scan_problems(void)
{
    static struct sim_bus bus;
    static const uint8_t short_resources[] = { 0x15, 0x41, 0xD0, 0x06, 0x00, 0x00, 0x79, 0x00 };

    // A card with a bad checksum, alone: every read port is tried
    sim_init(&bus);
    sim_add_card(&bus, sim_other, 7, short_resources, sizeof(short_resources))->serial_id[8] ^= 0x01;
    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.status == ISAPNP_STATUS_BAD_CHECKSUM && sim_result.card_count == 0);
    CHECK(sim_result.ports_tried == ISAPNP_MAX_READ_PORTS && sim_result.checksum_errors == ISAPNP_MAX_READ_PORTS);
    CHECK(bus.keys == ISAPNP_MAX_READ_PORTS && sim_all_waiting_for_key(&bus) && bus.forbidden_writes == 0);

    // A good card that wins the first isolation (bit 0 is 1 only in its
    // ID), and one with a bad checksum after it: the good one is kept
    sim_init(&bus);
    static const uint8_t wins[4] = { 0x01, 0x00, 0x00, 0x00 };
    static const uint8_t loses[4] = { 0x00, 0x00, 0x00, 0x00 };
    sim_add_card(&bus, loses, 2, short_resources, sizeof(short_resources))->serial_id[8] ^= 0x80;
    sim_add_card(&bus, wins, 1, short_resources, sizeof(short_resources));
    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.status == ISAPNP_STATUS_CARDS && sim_result.card_count == 1);
    CHECK(sim_result.checksum_errors == 1 && sim_result.ports_tried == 1);
    CHECK(sim_result.cards[0].serial_number == 1 && sim_all_waiting_for_key(&bus));

    // Something answers at the first read port before the isolation: it is
    // skipped
    sim_init(&bus);
    sim_add_card(&bus, sim_creative, 3, short_resources, sizeof(short_resources));
    bus.conflict_port = 0x203;
    bus.conflict_value = 0x00;
    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.status == ISAPNP_STATUS_CARDS && sim_result.card_count == 1);
    CHECK(sim_result.ports_skipped == 1 && sim_result.read_port == 0x243 && sim_result.ports_tried == 1);

    // Something that answers only once the isolation runs: the noise is a
    // bad checksum, and the next read port is used
    sim_init(&bus);
    sim_add_card(&bus, sim_creative, 4, short_resources, sizeof(short_resources));
    bus.noise_port = 0x203;
    bus.noise_after = 4;
    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.status == ISAPNP_STATUS_CARDS && sim_result.card_count == 1);
    CHECK(sim_result.ports_tried == 2 && sim_result.checksum_errors == 1 && sim_result.read_port == 0x243);
    CHECK(sim_result.cards[0].serial_number == 4 && sim_all_waiting_for_key(&bus));

    // A slow card is waited for; one that is never ready is given up
    sim_init(&bus);
    sim_add_card(&bus, sim_creative, 5, short_resources, sizeof(short_resources))->slowness = 3;
    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.card_count == 1 && sim_result.cards[0].resource_problems == 0);
    CHECK(sim_result.cards[0].device_count == 1);

    sim_init(&bus);
    sim_add_card(&bus, sim_creative, 6, short_resources, sizeof(short_resources))->never_ready = 1;
    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.card_count == 1 && sim_result.cards[0].resource_problems & ISAPNP_RESOURCE_TIMEOUT);
    CHECK(sim_result.cards[0].device_count == 0 && sim_all_waiting_for_key(&bus));
    CHECK(bus.delay < 1000000);     // The wait is bounded

    // Resource data longer than the buffer
    sim_init(&bus);
    sim_add_card(&bus, sim_creative, 7, isa_test_resources, sizeof(isa_test_resources));
    sim_scan(&bus, NULL, 0, 16);
    CHECK(sim_result.card_count == 1 && sim_result.cards[0].resource_length == 16);
    CHECK(sim_result.cards[0].resource_problems == (ISAPNP_RESOURCE_TOO_LONG | ISAPNP_RESOURCE_BAD_LENGTH));
    CHECK(same(sim_result.cards[0].name, "") && sim_all_waiting_for_key(&bus));

    // Resource data without an end tag: reading stops at the buffer's end
    static const uint8_t endless[4] = { 0x0A, 0x10, 0x00, 0x00 };
    sim_init(&bus);
    sim_add_card(&bus, sim_creative, 8, endless, sizeof(endless));
    sim_scan(&bus, NULL, 0, sizeof(sim_buffer));
    CHECK(sim_result.card_count == 1 && sim_result.cards[0].resource_length == sizeof(sim_buffer));
    CHECK(sim_result.cards[0].resource_problems & ISAPNP_RESOURCE_TOO_LONG);
}

static void test_cpu_speed(void)
{
    CHECK(cpu_divide_64(0, 7) == 0);
    CHECK(cpu_divide_64(100, 7) == 14);
    CHECK(cpu_divide_64((uint64_t) 1 << 40, 3) == ((uint64_t) 1 << 40) / 3);
    CHECK(cpu_divide_64(0xFFFFFFFFFFFFFFFFULL, 1) == 0xFFFFFFFFFFFFFFFFULL);
    CHECK(cpu_divide_64(0xFFFFFFFFFFFFFFFFULL, 0xFFFFFFFF) == 0x100000001ULL);
    CHECK(cpu_divide_64(1000000007ULL * 123456789ULL + 5, 123456789) == 1000000007ULL);

    // 1193182 cycles in a second of PIT clocks: 1193 kHz
    CHECK(cpu_speed_khz(1193182, 1193182) == 1193);
    // A 33 MHz CPU during 0x2000 PIT clocks
    uint32_t khz = cpu_speed_khz(226563, 0x2000);
    CHECK(khz >= 32999 && khz <= 33001);
    // A 2.6 GHz CPU during 0x8000 PIT clocks
    khz = cpu_speed_khz(71403000, 0x8000);
    CHECK(khz >= 2599000 && khz <= 2601000);
    CHECK(cpu_speed_khz(1000, 0) == 0);
    CHECK(cpu_speed_khz((uint64_t) 1 << 40, 1) == 0xFFFFFFFF);

    CHECK(cpu_timing_loop(3) == CPU_LOOP_DIVIDE);
    CHECK(cpu_timing_loop(4) == CPU_LOOP_ADD);
    CHECK(cpu_timing_loop(6) == CPU_LOOP_ADD);
    CHECK(cpu_timing_loop_cycles(CPU_LOOP_DIVIDE, 3) == 16 * 38 + 11);
    CHECK(cpu_timing_loop_cycles(CPU_LOOP_ADD, 4) == 64 + 4);
    CHECK(cpu_timing_loop_cycles(CPU_LOOP_ADD, 5) == 64 + 1);
    CHECK(cpu_timing_loop_cycles(CPU_LOOP_ADD, 15) == 64 + 1);
}

static int bar_is(struct pci_bar * bar, uint8_t kind, uint64_t base, uint64_t size, boolean prefetchable,
                  boolean sized)
{
    return bar->kind == kind && bar->base == base && bar->size == size && bar->prefetchable == prefetchable
           && bar->sized == sized;
}

static void test_pci_bars(void)
{
    struct pci_bar bar;

    // An I/O BAR of 16 ports at C040h
    CHECK(pci_decode_bar(0xC041, 0xFFFFFFF1, TRUE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar_is(&bar, PCI_BAR_IO, 0xC040, 16, FALSE, TRUE));
    // A device that decodes only 16 bits of I/O addresses: the upper half
    // of the mask reads 0
    CHECK(pci_decode_bar(0xD001, 0x0000FFE1, TRUE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar_is(&bar, PCI_BAR_IO, 0xD000, 32, FALSE, TRUE));
    // Bit 1 of an I/O BAR is reserved
    CHECK(pci_decode_bar(0xFFFFFFFF, 0xFFFFFFFF, TRUE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar.kind == PCI_BAR_BAD && !bar.sized);
    // An I/O BAR without address bits is not implemented
    CHECK(pci_decode_bar(0x0001, 0x00000001, TRUE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar.kind == PCI_BAR_NONE);

    // 16 MB of prefetchable 32-bit memory
    CHECK(pci_decode_bar(0xFD000008, 0xFF000008, TRUE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar_is(&bar, PCI_BAR_MEMORY_32, 0xFD000000, 0x1000000, TRUE, TRUE));
    // 4 KB, not prefetchable
    CHECK(pci_decode_bar(0xFEBF0000, 0xFFFFF000, TRUE, FALSE, 0, 0, &bar) == 1);
    CHECK(bar_is(&bar, PCI_BAR_MEMORY_32, 0xFEBF0000, 4096, FALSE, TRUE));
    // Below 1 MB (type 01b)
    CHECK(pci_decode_bar(0x000C0002, 0xFFFF0002, TRUE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar_is(&bar, PCI_BAR_MEMORY_1MB, 0xC0000, 0x10000, FALSE, TRUE));
    // The reserved type 11b
    CHECK(pci_decode_bar(0xFE000006, 0xFFF00006, TRUE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar.kind == PCI_BAR_BAD);

    // A 64-bit BAR above 4 GB takes two BARs
    CHECK(pci_decode_bar(0xFE00000C, 0xFFF0000C, TRUE, TRUE, 0x00000001, 0xFFFFFFFF, &bar) == 2);
    CHECK(bar_is(&bar, PCI_BAR_MEMORY_64, 0x1FE000000ULL, 0x100000, TRUE, TRUE));
    // Of 8 GB: the lower half has no address bits
    CHECK(pci_decode_bar(0x0000000C, 0x0000000C, TRUE, TRUE, 0x00000004, 0xFFFFFFFE, &bar) == 2);
    CHECK(bar_is(&bar, PCI_BAR_MEMORY_64, 0x400000000ULL, 0x200000000ULL, TRUE, TRUE));
    // A 64-bit BAR whose upper half decodes nothing
    CHECK(pci_decode_bar(0xFEA71004, 0xFFFFFF04, TRUE, TRUE, 0, 0, &bar) == 2);
    CHECK(bar_is(&bar, PCI_BAR_MEMORY_64, 0xFEA71000, 256, FALSE, TRUE));
    // A 64-bit BAR as the last BAR has no upper half
    CHECK(pci_decode_bar(0xFE000004, 0xFFF00004, TRUE, FALSE, 0, 0, &bar) == 1);
    CHECK(bar.kind == PCI_BAR_BAD);
    // Type bits but no address bits: not implemented, but both BARs used
    CHECK(pci_decode_bar(0x00000004, 0x00000004, TRUE, TRUE, 0, 0, &bar) == 2);
    CHECK(bar.kind == PCI_BAR_NONE && !bar.sized);

    // Not implemented: reads 0 after all ones
    CHECK(pci_decode_bar(0, 0, TRUE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar.kind == PCI_BAR_NONE);
    // Implemented, but without an address yet
    CHECK(pci_decode_bar(0, 0xFFFE0000, TRUE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar_is(&bar, PCI_BAR_MEMORY_32, 0, 0x20000, FALSE, TRUE));

    // Not sized: the base only, and a BAR that reads 0 is left out
    CHECK(pci_decode_bar(0xFEBF0008, 0, FALSE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar_is(&bar, PCI_BAR_MEMORY_32, 0xFEBF0000, 0, TRUE, FALSE));
    CHECK(pci_decode_bar(0, 0, FALSE, TRUE, 0, 0, &bar) == 1);
    CHECK(bar.kind == PCI_BAR_NONE);
    CHECK(pci_decode_bar(0xE0000004, 0, FALSE, TRUE, 0x2, 0, &bar) == 2);
    CHECK(bar_is(&bar, PCI_BAR_MEMORY_64, 0x2E0000000ULL, 0, FALSE, FALSE));
}

static void test_pci_rom(void)
{
    struct pci_rom rom;

    pci_decode_rom(0xFEB80000, 0xFFFC0000, TRUE, &rom);
    CHECK(rom.present && !rom.enabled && rom.sized && rom.base == 0xFEB80000 && rom.size == 0x40000);
    pci_decode_rom(0x000C0001, 0xFFFF0000, TRUE, &rom);
    CHECK(rom.present && rom.enabled && rom.base == 0xC0000 && rom.size == 0x10000);
    // The reserved bits 10-1 do not count
    pci_decode_rom(0, 0xFFFF07FE, TRUE, &rom);
    CHECK(rom.present && rom.base == 0 && rom.size == 0x10000);
    pci_decode_rom(0, 0x000007FE, TRUE, &rom);
    CHECK(!rom.present && !rom.sized);
    pci_decode_rom(0xFEB80000, 0, FALSE, &rom);
    CHECK(rom.present && !rom.sized && rom.size == 0 && rom.base == 0xFEB80000);
    pci_decode_rom(0, 0, FALSE, &rom);
    CHECK(!rom.present);
}

static int window_is(struct pci_window * window, uint64_t first, uint64_t last, boolean wide)
{
    return window->enabled && window->first == first && window->last == last && window->wide == wide;
}

static void test_pci_windows(void)
{
    struct pci_window window;

    pci_decode_io_window(0xC0, 0xC0, 0, 0, &window);
    CHECK(window_is(&window, 0xC000, 0xCFFF, FALSE));
    // The upper 16 bits are used only by a 32-bit window
    pci_decode_io_window(0x11, 0x21, 0x0001, 0x0001, &window);
    CHECK(window_is(&window, 0x11000, 0x12FFF, TRUE));
    pci_decode_io_window(0x10, 0x20, 0x0001, 0x0001, &window);
    CHECK(window_is(&window, 0x1000, 0x2FFF, FALSE));
    // The base above the limit turns the window off
    pci_decode_io_window(0xF0, 0x00, 0, 0, &window);
    CHECK(!window.enabled);
    // Registers that read 0: no I/O window
    pci_decode_io_window(0x00, 0x00, 0, 0, &window);
    CHECK(!window.enabled);
    pci_decode_io_window(0x01, 0x01, 0, 0, &window);
    CHECK(!window.enabled);

    pci_decode_memory_window(0xFE80, 0xFE90, &window);
    CHECK(window_is(&window, 0xFE800000, 0xFE9FFFFF, FALSE));
    // The low four bits are not address bits
    pci_decode_memory_window(0xFE8F, 0xFE8F, &window);
    CHECK(window_is(&window, 0xFE800000, 0xFE8FFFFF, FALSE));
    pci_decode_memory_window(0xFFF0, 0x0000, &window);
    CHECK(!window.enabled);
    pci_decode_memory_window(0, 0, &window);
    CHECK(!window.enabled);

    pci_decode_prefetchable_window(0xFE00, 0xFE10, 0x5, 0x5, &window);
    CHECK(window_is(&window, 0xFE000000, 0xFE1FFFFF, FALSE));
    pci_decode_prefetchable_window(0xFE01, 0xFE11, 0x1, 0x1, &window);
    CHECK(window_is(&window, 0x1FE000000ULL, 0x1FE1FFFFFULL, TRUE));
    // A 64-bit window that crosses 4 GB
    pci_decode_prefetchable_window(0xC001, 0x3FF1, 0x0, 0x1, &window);
    CHECK(window_is(&window, 0xC0000000, 0x13FFFFFFFULL, TRUE));
    pci_decode_prefetchable_window(0xFFF1, 0x0001, 0, 0, &window);
    CHECK(!window.enabled);
    pci_decode_prefetchable_window(0x0001, 0x0001, 0, 0, &window);
    CHECK(!window.enabled);
    // The upper base above the upper limit
    pci_decode_prefetchable_window(0x0001, 0xFFF1, 0x2, 0x1, &window);
    CHECK(!window.enabled);

    pci_decode_cardbus_window(0x10000000, 0x10FFF000, FALSE, &window);
    CHECK(window_is(&window, 0x10000000, 0x10FFFFFF, FALSE));
    pci_decode_cardbus_window(0x00011001, 0x000110FC, TRUE, &window);
    CHECK(window_is(&window, 0x11000, 0x110FF, TRUE));
    // Only 16 bits of a 16-bit I/O window are used
    pci_decode_cardbus_window(0x00011000, 0x000110FC, TRUE, &window);
    CHECK(window_is(&window, 0x1000, 0x10FF, FALSE));
    pci_decode_cardbus_window(0, 0, TRUE, &window);
    CHECK(!window.enabled);
    pci_decode_cardbus_window(0, 0, FALSE, &window);
    CHECK(!window.enabled);
    pci_decode_cardbus_window(0x20000000, 0x10000000, FALSE, &window);
    CHECK(!window.enabled);
}

static void test_pci_names(void)
{
    char text[PCI_TEXT_SIZE];
    char * reason = NULL;

    pci_format_command(0x0107, text);
    CHECK(same(text, "I/O, memory, bus master, SERR#"));
    pci_format_command(0x0400, text);
    CHECK(same(text, "interrupts disabled"));
    pci_format_command(0, text);
    CHECK(same(text, "none"));
    pci_format_command(0xF800, text);     // Reserved bits only
    CHECK(same(text, "none"));
    pci_format_command(0x07FF, text);
    CHECK(same(text, "I/O, memory, bus master, special cycles, memory write and invalidate, "
                     "VGA palette snoop, parity error response, stepping, SERR#, fast back-to-back, "
                     "interrupts disabled"));

    pci_format_status(0x0280, text);
    CHECK(same(text, "fast back-to-back, DEVSEL medium"));
    pci_format_status(0x0000, text);
    CHECK(same(text, "DEVSEL fast"));
    pci_format_status(0x0430, text);
    CHECK(same(text, "capabilities, 66 MHz, DEVSEL slow"));
    pci_format_status(0xFFFF, text);
    CHECK(same(text, "interrupt pending, capabilities, 66 MHz, UDF, fast back-to-back, master data parity "
                     "error, signaled target abort, received target abort, received master abort, "
                     "signaled system error, detected parity error, DEVSEL reserved"));
    pci_format_status(0x2000, text);
    CHECK(same(text, "received master abort, DEVSEL fast"));

    pci_format_bridge_control(0x000C, text);
    CHECK(same(text, "ISA, VGA"));
    pci_format_bridge_control(0x0002, text);
    CHECK(same(text, "SERR#"));
    pci_format_bridge_control(0xF000, text);
    CHECK(same(text, "none"));

    CHECK(same(pci_header_type_name(0x00), "device"));
    CHECK(same(pci_header_type_name(0x81), "PCI-to-PCI bridge"));
    CHECK(same(pci_header_type_name(0x02), "CardBus bridge"));
    CHECK(pci_header_type_name(0x03) == NULL);
    CHECK(pci_header_type_name(0xFF) == NULL);
    CHECK(pci_bar_count(0x80) == 6 && pci_bar_count(0x01) == 2 && pci_bar_count(0x02) == 1);
    CHECK(pci_bar_count(0x7F) == 0);
    CHECK(pci_rom_offset(0x80) == 0x30 && pci_rom_offset(0x01) == 0x38 && pci_rom_offset(0x02) == 0);
    CHECK(pci_rom_offset(0x05) == 0);

    CHECK(!pci_bar_sizing_allowed(0x06, 0x00, &reason) && same(reason, "host bridge"));
    reason = NULL;
    CHECK(!pci_bar_sizing_allowed(0x0C, 0x03, &reason) && reason != NULL);
    CHECK(pci_bar_sizing_allowed(0x06, 0x04, &reason));
    CHECK(pci_bar_sizing_allowed(0x03, 0x00, &reason));
    CHECK(pci_bar_sizing_allowed(0x01, 0x01, &reason));
    CHECK(pci_bar_sizing_allowed(0x0C, 0x05, &reason));

    CHECK(pci_interrupt_pin_name(0) == NULL);
    CHECK(same(pci_interrupt_pin_name(1), "INTA#"));
    CHECK(same(pci_interrupt_pin_name(4), "INTD#"));
    CHECK(same(pci_interrupt_pin_name(5), "an invalid pin"));
    CHECK(same(pci_interrupt_pin_name(0xFF), "an invalid pin"));

    CHECK(same(pci_capability_name(0x01), "Power Management"));
    CHECK(same(pci_capability_name(0x05), "MSI"));
    CHECK(same(pci_capability_name(0x10), "PCI Express"));
    CHECK(same(pci_capability_name(0x11), "MSI-X"));
    CHECK(same(pci_capability_name(0x15), "Flattening Portal Bridge"));
    CHECK(pci_capability_name(0x00) == NULL);
    CHECK(pci_capability_name(0x16) == NULL);
    CHECK(pci_capability_name(0xFF) == NULL);
}

// A made-up configuration space for the capability tests, which counts the
// reads of each byte
struct test_config
{
    uint8_t bytes[PCI_CONFIG_SIZE];
    uint8_t reads[PCI_CONFIG_SIZE];
};

static uint8_t test_config_read(void * context, uint8_t offset)
{
    struct test_config * config = context;

    config->reads[offset]++;
    return config->bytes[offset];
}

// A device header with the status bits and the first capability pointer
static void test_config_start(struct test_config * config, uint8_t header_type, uint16_t status, uint8_t pointer)
{
    for (int i = 0; i < PCI_CONFIG_SIZE; i++)
    {
        config->bytes[i] = 0;
        config->reads[i] = 0;
    }

    config->bytes[PCI_REGISTER_STATUS] = (uint8_t) status;
    config->bytes[PCI_REGISTER_STATUS + 1] = (uint8_t) (status >> 8);
    config->bytes[PCI_REGISTER_HEADER_TYPE] = header_type;
    config->bytes[((header_type & 0x7F) == 2) ? 0x14 : 0x34] = pointer;
}

static void test_config_capability(struct test_config * config, uint8_t offset, uint8_t id, uint8_t next)
{
    config->bytes[offset] = id;
    config->bytes[offset + 1] = next;
}

static void test_config_word(struct test_config * config, uint8_t offset, uint16_t value)
{
    config->bytes[offset] = (uint8_t) value;
    config->bytes[offset + 1] = (uint8_t) (value >> 8);
}

static void test_pci_capability_walk(void)
{
    struct test_config config;
    struct pci_capability_list list;

    // Without bit 4 of the status register the pointer is not read
    test_config_start(&config, 0x00, 0x0000, 0x50);
    test_config_capability(&config, 0x50, 0x01, 0x00);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 0 && list.problems == 0 && config.reads[0x34] == 0);

    // Two capabilities; the low two bits of the pointers are masked off
    test_config_start(&config, 0x80, PCI_STATUS_CAPABILITIES, 0x53);
    test_config_capability(&config, 0x50, 0x01, 0x72);
    test_config_capability(&config, 0x70, 0x05, 0x00);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 2 && list.problems == 0);
    CHECK(list.items[0].offset == 0x50 && list.items[0].id == 0x01);
    CHECK(list.items[1].offset == 0x70 && list.items[1].id == 0x05);
    // Only the header registers and the two capabilities were read
    int other_reads = 0;
    for (int i = 0; i < PCI_CONFIG_SIZE; i++)
    {
        if (i != 0x06 && i != 0x07 && i != 0x0E && i != 0x34 && i != 0x50 && i != 0x51 && i != 0x70 && i != 0x71)
        {
            other_reads += config.reads[i];
        }
    }
    CHECK(other_reads == 0);

    // The status bit, but a 0 pointer: an empty list
    test_config_start(&config, 0x00, PCI_STATUS_CAPABILITIES, 0x00);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 0 && list.problems == 0);

    // A loop of two capabilities
    test_config_start(&config, 0x00, PCI_STATUS_CAPABILITIES, 0x50);
    test_config_capability(&config, 0x50, 0x01, 0x60);
    test_config_capability(&config, 0x60, 0x05, 0x50);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 2 && list.problems == PCI_CAPABILITY_LOOP && list.bad_pointer == 0x50);

    // A capability that points to itself, with other low bits
    test_config_start(&config, 0x00, PCI_STATUS_CAPABILITIES, 0x50);
    test_config_capability(&config, 0x50, 0x10, 0x53);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 1 && list.problems == PCI_CAPABILITY_LOOP && list.bad_pointer == 0x53);

    // Pointers into the header
    test_config_start(&config, 0x00, PCI_STATUS_CAPABILITIES, 0x50);
    test_config_capability(&config, 0x50, 0x01, 0x10);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 1 && list.problems == PCI_CAPABILITY_BAD_POINTER && list.bad_pointer == 0x10);
    test_config_start(&config, 0x00, PCI_STATUS_CAPABILITIES, 0x3C);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 0 && list.problems == PCI_CAPABILITY_BAD_POINTER && list.bad_pointer == 0x3C);
    // Not 0, but 0 once masked
    test_config_start(&config, 0x00, PCI_STATUS_CAPABILITIES, 0x02);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 0 && list.problems == PCI_CAPABILITY_BAD_POINTER);

    // A capability in every dword after the header, from 0x40 to 0xFC
    test_config_start(&config, 0x00, PCI_STATUS_CAPABILITIES, 0x40);
    for (int offset = 0x40; offset < 0xFC; offset += 4)
    {
        test_config_capability(&config, (uint8_t) offset, 0x09, (uint8_t) (offset + 4));
    }
    test_config_capability(&config, 0xFC, 0x09, 0x00);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == PCI_CAPABILITIES_MAX && list.problems == 0);
    CHECK(list.items[PCI_CAPABILITIES_MAX - 1].offset == 0xFC);
    // And the last one back to the first
    test_config_capability(&config, 0xFC, 0x09, 0x40);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == PCI_CAPABILITIES_MAX && list.problems == PCI_CAPABILITY_LOOP);

    // A device that is gone reads all ones
    for (int i = 0; i < PCI_CONFIG_SIZE; i++)
    {
        config.bytes[i] = 0xFF;
    }
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 0);   // Header type 7Fh has no capability pointer
    config.bytes[PCI_REGISTER_HEADER_TYPE] = 0x00;
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 1 && list.items[0].offset == 0xFC && list.problems == PCI_CAPABILITY_LOOP);

    // A CardBus bridge has its pointer at 0x14
    test_config_start(&config, 0x02, PCI_STATUS_CAPABILITIES, 0x80);
    test_config_capability(&config, 0x80, 0x01, 0x00);
    config.bytes[0x34] = 0x90;
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 1 && list.items[0].offset == 0x80);

    // Other header types have no list
    test_config_start(&config, 0x03, PCI_STATUS_CAPABILITIES, 0x00);
    config.bytes[0x34] = 0x50;
    test_config_capability(&config, 0x50, 0x01, 0x00);
    pci_walk_capabilities(test_config_read, &config, &list);
    CHECK(list.count == 0 && list.problems == 0);
}

static void test_pci_capability_details(void)
{
    struct test_config config;
    char text[PCI_TEXT_SIZE];

    test_config_start(&config, 0x00, PCI_STATUS_CAPABILITIES, 0x50);

    // Power Management 1.2 with D1 and D2, in D3hot
    test_config_word(&config, 0x52, 0x0603);
    test_config_word(&config, 0x54, 0x0003);
    pci_capability_details(test_config_read, &config, 0x50, 0x01, text);
    CHECK(same(text, "version 1.2, D1, D2, now D3"));
    test_config_word(&config, 0x52, 0x0002);
    test_config_word(&config, 0x54, 0x0000);
    pci_capability_details(test_config_read, &config, 0x50, 0x01, text);
    CHECK(same(text, "version 1.1, now D0"));
    test_config_word(&config, 0x52, 0x0007);
    pci_capability_details(test_config_read, &config, 0x50, 0x01, text);
    CHECK(same(text, "version 7, now D0"));

    // AGP 2.0 with 1x, 2x and 4x; AGP 3.0 mode with 4x and 8x
    test_config_word(&config, 0x52, 0x0020);
    test_config_word(&config, 0x54, 0x0207);
    pci_capability_details(test_config_read, &config, 0x50, 0x02, text);
    CHECK(same(text, "version 2.0, rates 1x 2x 4x"));
    test_config_word(&config, 0x52, 0x0030);
    test_config_word(&config, 0x54, 0x000B);
    pci_capability_details(test_config_read, &config, 0x50, 0x02, text);
    CHECK(same(text, "version 3.0, rates 4x 8x"));

    // MSI
    test_config_word(&config, 0x52, 0x0086);
    pci_capability_details(test_config_read, &config, 0x50, 0x05, text);
    CHECK(same(text, "8 vectors, 64-bit, disabled"));
    test_config_word(&config, 0x52, 0x0181);
    pci_capability_details(test_config_read, &config, 0x50, 0x05, text);
    CHECK(same(text, "1 vector, 64-bit, maskable, enabled"));
    test_config_word(&config, 0x52, 0x000E);
    pci_capability_details(test_config_read, &config, 0x50, 0x05, text);
    CHECK(same(text, "reserved vector count, 32-bit, disabled"));

    // MSI-X with 5 vectors and the table in BAR 3
    test_config_word(&config, 0x52, 0x8004);
    test_config_word(&config, 0x54, 0x2003);
    pci_capability_details(test_config_read, &config, 0x50, 0x11, text);
    CHECK(same(text, "5 vectors, table in BAR 3, enabled"));
    test_config_word(&config, 0x52, 0x07FF);
    pci_capability_details(test_config_read, &config, 0x50, 0x11, text);
    CHECK(same(text, "2048 vectors, table in BAR 3, disabled"));

    // PCI Express: a root port of version 2 with a x4 link at 5 GT/s
    test_config_word(&config, 0x52, 0x0042);
    test_config_word(&config, 0x62, 0x0042);
    pci_capability_details(test_config_read, &config, 0x50, 0x10, text);
    CHECK(same(text, "root port, version 2, link x4 5 GT/s"));
    // An endpoint whose link is down
    test_config_word(&config, 0x52, 0x0001);
    test_config_word(&config, 0x62, 0x0000);
    pci_capability_details(test_config_read, &config, 0x50, 0x10, text);
    CHECK(same(text, "endpoint, version 1"));
    // An unknown speed, and a reserved device type
    test_config_word(&config, 0x52, 0x00B2);
    test_config_word(&config, 0x62, 0x001F);
    pci_capability_details(test_config_read, &config, 0x50, 0x10, text);
    CHECK(same(text, "type 11, version 2, link x1"));
    // A root complex integrated endpoint has no link
    test_config_word(&config, 0x52, 0x0092);
    test_config_word(&config, 0x62, 0x0011);
    pci_capability_details(test_config_read, &config, 0x50, 0x10, text);
    CHECK(same(text, "root complex integrated endpoint, version 2"));
    // At the end of the space, the link status is past it and not read
    test_config_word(&config, 0xF2, 0x0002);
    pci_capability_details(test_config_read, &config, 0xF0, 0x10, text);
    CHECK(same(text, "endpoint, version 2"));

    // PCI-X, vendor specific and the subsystem of a bridge
    test_config_word(&config, 0x56, 0x0003);
    pci_capability_details(test_config_read, &config, 0x50, 0x07, text);
    CHECK(same(text, "64-bit, 133 MHz"));
    test_config_word(&config, 0x52, 0x0014);
    pci_capability_details(test_config_read, &config, 0x50, 0x09, text);
    CHECK(same(text, "20 bytes"));
    test_config_word(&config, 0x54, 0x1AF4);
    test_config_word(&config, 0x56, 0x1100);
    pci_capability_details(test_config_read, &config, 0x50, 0x0D, text);
    CHECK(same(text, "subsystem 1AF4:1100"));

    // No details for the others
    pci_capability_details(test_config_read, &config, 0x50, 0x03, text);
    CHECK(same(text, ""));
    pci_capability_details(test_config_read, &config, 0x50, 0x2A, text);
    CHECK(same(text, ""));
}

// ATA IDENTIFY data: made-up blocks of the words that the tests set

static uint16_t identify_words[ATA_IDENTIFY_WORDS];

// The lines that ata_identify_describe() writes
#define TEST_ATA_MAX_LINES 64
static char test_ata_lines[TEST_ATA_MAX_LINES][ATA_LINE_SIZE];
static int test_ata_line_count;
static int test_ata_stop_after;

static boolean test_ata_writer(void * context, char * line)
{
    int * calls = (int *) context;

    (*calls)++;

    if (test_ata_line_count < TEST_ATA_MAX_LINES)
    {
        uint16_t i = 0;

        while (line[i] != '\0' && i < ATA_LINE_SIZE - 1)
        {
            test_ata_lines[test_ata_line_count][i] = line[i];
            i++;
        }

        test_ata_lines[test_ata_line_count][i] = '\0';
        test_ata_line_count++;
    }

    return test_ata_stop_after == 0 || *calls < test_ata_stop_after;
}

// Describes the identity and checks that each line fits in the width
static void test_ata_describe(struct ata_identity * identity)
{
    int calls = 0;

    test_ata_line_count = 0;
    test_ata_stop_after = 0;
    CHECK(ata_identify_describe(identity, test_ata_writer, &calls));

    for (int i = 0; i < test_ata_line_count; i++)
    {
        CHECK(strlen(test_ata_lines[i]) <= ATA_LINE_WIDTH);
    }
}

// Returns whether a line of the last description is the text
static int test_ata_has_line(const char * text)
{
    for (int i = 0; i < test_ata_line_count; i++)
    {
        if (same(test_ata_lines[i], text))
        {
            return 1;
        }
    }

    return 0;
}

// Returns whether a line of the last description starts with the text
static int test_ata_has_prefix(const char * text)
{
    for (int i = 0; i < test_ata_line_count; i++)
    {
        const char * line = test_ata_lines[i];
        const char * prefix = text;

        while (*prefix != '\0' && *line == *prefix)
        {
            line++;
            prefix++;
        }

        if (*prefix == '\0')
        {
            return 1;
        }
    }

    return 0;
}

static void identify_clear(void)
{
    for (int i = 0; i < ATA_IDENTIFY_WORDS; i++)
    {
        identify_words[i] = 0;
    }
}

// Puts an ATA string at words[first]: the first character of a pair in
// the high byte, padded with spaces
static void identify_set_string(int first, int count, const char * text)
{
    int length = (int) strlen((char *) text);

    for (int i = 0; i < count; i++)
    {
        uint8_t high = (2 * i < length) ? (uint8_t) text[2 * i] : ' ';
        uint8_t low = (2 * i + 1 < length) ? (uint8_t) text[2 * i + 1] : ' ';

        identify_words[first + i] = (uint16_t) ((high << 8) | low);
    }
}

static void identify_set_32(int first, uint32_t value)
{
    identify_words[first] = (uint16_t) value;
    identify_words[first + 1] = (uint16_t) (value >> 16);
}

// Word 255: the signature A5h and the checksum that makes the sum 0
static void identify_set_checksum(void)
{
    uint8_t sum = 0xA5;

    for (int i = 0; i < 255; i++)
    {
        sum = (uint8_t) (sum + (identify_words[i] & 0xFF) + (identify_words[i] >> 8));
    }

    identify_words[255] = (uint16_t) (((uint8_t) (0x100 - sum) << 8) | 0xA5);
}

// The words of an ATA disk with LBA, as ATA/ATAPI-6 has them
static void identify_lba_disk(uint32_t sectors)
{
    identify_clear();
    identify_words[0] = 0x0040;
    identify_words[1] = 16383;
    identify_words[3] = 16;
    identify_words[6] = 63;
    identify_set_string(10, 10, "SN-12345");
    identify_set_string(23, 4, "FW1.0");
    identify_set_string(27, 20, "E93 MADE-UP DISK");
    identify_words[47] = 0x8010;
    identify_words[49] = 0x0F00;
    identify_words[51] = 0x0200;
    identify_words[53] = 0x0007;
    identify_words[54] = 16383;
    identify_words[55] = 16;
    identify_words[56] = 63;
    identify_set_32(57, 16383 * 16 * 63);
    identify_words[59] = 0x0108;
    identify_set_32(60, sectors);
    identify_words[63] = 0x0407;
    identify_words[64] = 0x0003;
    identify_words[65] = 120;
    identify_words[66] = 120;
    identify_words[67] = 120;
    identify_words[68] = 120;
    identify_words[80] = 0x007E;
    identify_words[82] = 0x4469;
    identify_words[83] = 0x5008;
    identify_words[84] = 0x4000;
    identify_words[85] = 0x4049;
    identify_words[86] = 0x1000;
    identify_words[87] = 0x4000;
    identify_words[88] = 0x203F;
}

static void test_ata_strings_and_numbers(void)
{
    char text[41];

    identify_clear();
    // "  AB" "C\0" "\x01D" and spaces: trimmed, NUL as a space, others '?'
    identify_words[27] = 0x2020;
    identify_words[28] = 0x4142;
    identify_words[29] = 0x4300;
    identify_words[30] = 0x0144;
    identify_words[31] = 0x2020;
    ata_identify_string(identify_words, 27, 5, text);
    CHECK(same(text, "ABC ?D"));

    identify_set_string(27, 20, "");
    ata_identify_string(identify_words, 27, 20, text);
    CHECK(same(text, ""));

    for (int i = 27; i < 47; i++)
    {
        identify_words[i] = 0xFFFF;
    }
    ata_identify_string(identify_words, 27, 20, text);
    CHECK(same(text, ""));

    identify_set_string(27, 20, "WDC WD800JB-00JJC0");
    ata_identify_string(identify_words, 27, 20, text);
    CHECK(same(text, "WDC WD800JB-00JJC0"));

    char number[21];

    ata_format_number(0, number);
    CHECK(same(number, "0"));
    ata_format_number(4294967296ULL, number);
    CHECK(same(number, "4294967296"));
    ata_format_number(5860533168ULL, number);
    CHECK(same(number, "5860533168"));
    ata_format_number(18446744073709551615ULL, number);
    CHECK(same(number, "18446744073709551615"));

    CHECK(same(ata_major_version_name(1), "ATA-1"));
    CHECK(same(ata_major_version_name(7), "ATA/ATAPI-7"));
    CHECK(same(ata_major_version_name(10), "ACS-3"));
    CHECK(ata_major_version_name(0) == NULL);
    CHECK(ata_major_version_name(14) == NULL);
    CHECK(same(ata_packet_type_name(ATA_PACKET_CD_ROM), "CD-ROM drive"));
    CHECK(same(ata_packet_type_name(ATA_PACKET_SEQUENTIAL), "tape drive"));
}

static void test_ata_wrap(void)
{
    int calls = 0;

    test_ata_line_count = 0;
    test_ata_stop_after = 0;
    CHECK(ata_write_wrapped("Model: short", test_ata_writer, &calls));
    CHECK(test_ata_line_count == 1 && same(test_ata_lines[0], "  Model: short"));

    // Words go to the next line, indented by four spaces
    char text[300] = "Features:";

    for (int i = 0; i < 20; i++)
    {
        strcat(text, " feature,");
    }

    test_ata_line_count = 0;
    CHECK(ata_write_wrapped(text, test_ata_writer, &calls));
    CHECK(test_ata_line_count == 3);
    CHECK(same(test_ata_lines[0], "  Features: feature, feature, feature, feature, feature, feature, feature,"));
    CHECK(same(test_ata_lines[1], "    feature, feature, feature, feature, feature, feature, feature, feature,"));
    CHECK(same(test_ata_lines[2], "    feature, feature, feature, feature, feature,"));

    // A word longer than a line is broken
    char word[120] = "X: ";

    for (int i = 0; i < 100; i++)
    {
        append(word, 'a');
    }

    test_ata_line_count = 0;
    CHECK(ata_write_wrapped(word, test_ata_writer, &calls));
    CHECK(test_ata_line_count == 2);
    CHECK(strlen(test_ata_lines[0]) == ATA_LINE_WIDTH);
    CHECK(test_ata_lines[1][3] == ' ' && test_ata_lines[1][4] == 'a');

    // The writer can stop the output
    calls = 0;
    test_ata_line_count = 0;
    test_ata_stop_after = 1;
    CHECK(!ata_write_wrapped(text, test_ata_writer, &calls));
    CHECK(test_ata_line_count == 1);
    test_ata_stop_after = 0;
}

static void test_ata_old_chs_disk(void)
{
    struct ata_identity identity;

    // An ATA-1 era disk: 615 cylinders, 4 heads, 17 sectors, no LBA or DMA
    identify_clear();
    identify_words[0] = 0x0040;
    identify_words[1] = 615;
    identify_words[3] = 4;
    identify_words[6] = 17;
    identify_set_string(27, 20, "OLD DISK 20MB");
    identify_words[51] = 0x0200;
    ata_identify_decode(identify_words, FALSE, &identity);

    CHECK(identity.status == ATA_IDENTIFY_OK);
    CHECK(identity.chs && identity.cylinders == 615 && identity.heads == 4 && identity.sectors_per_track == 17);
    CHECK(!identity.current_chs && !identity.lba && !identity.lba48 && !identity.dma);
    CHECK(identity.sectors == 41820 && identity.bytes == 41820ULL * 512);
    CHECK(identity.pio_max == 2 && identity.major_version == 0);
    CHECK(same(ata_identify_kind(&identity), "ATA disk"));
    CHECK(same(identity.serial, "") && same(identity.firmware, ""));

    char capacity[48];

    ata_format_capacity(&identity, capacity);
    CHECK(same(capacity, "41820 sectors, 20.4 MB"));

    test_ata_describe(&identity);
    CHECK(same(test_ata_lines[0], "  Model: OLD DISK 20MB"));
    CHECK(test_ata_has_line("  Serial number: not reported"));
    CHECK(test_ata_has_line("  Capacity: 41820 sectors, 20.4 MB"));
    CHECK(test_ata_has_line("  LBA: not supported"));
    CHECK(test_ata_has_line("  CHS: 615/4/17 (default)"));
    CHECK(test_ata_has_line("  Sector size: 512 bytes logical, 512 bytes physical"));
    CHECK(test_ata_has_line("  Standards: not reported"));
    CHECK(test_ata_has_line("  PIO: modes 0-2"));
    CHECK(test_ata_has_line("  Multiword DMA: not supported"));
    CHECK(test_ata_has_line("  Ultra DMA: not reported"));
    CHECK(test_ata_has_line("  Multiple sectors: not supported"));
    CHECK(test_ata_has_line("  Features: not reported"));
    CHECK(!test_ata_has_prefix("  Not enabled:"));
    CHECK(!test_ata_has_prefix("  Rotation:") && !test_ata_has_prefix("  TRIM:") && !test_ata_has_prefix("  SATA:"));
    CHECK(test_ata_has_line("  IDENTIFY data: no checksum"));

    // A geometry out of the limits of the standard is not shown
    identify_words[3] = 200;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(!identity.chs && identity.sectors == 0);
    ata_format_capacity(&identity, capacity);
    CHECK(same(capacity, "unknown"));
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  CHS: not reported"));
}

static void test_ata_lba28_disk(void)
{
    struct ata_identity identity;

    identify_lba_disk(8388608);
    identify_words[82] |= 0x0002;
    identify_words[128] = 0x0009;
    identify_set_checksum();
    ata_identify_decode(identify_words, FALSE, &identity);

    CHECK(identity.status == ATA_IDENTIFY_OK && identity.checksum);
    CHECK(identity.lba && identity.lba28_sectors == 8388608 && !identity.lba48);
    CHECK(identity.sectors == 8388608 && identity.bytes == 4294967296ULL);
    CHECK(identity.current_chs && identity.current_chs_sectors == 16514064);
    CHECK(identity.dma && identity.iordy && identity.iordy_can_disable);
    CHECK(identity.pio_max == 4 && identity.pio_cycle_iordy == 120);
    CHECK(identity.mwdma_supported == 0x07 && identity.mwdma_selected == 0x04);
    CHECK(identity.udma_valid && identity.udma_supported == 0x3F && identity.udma_selected == 0x20);
    CHECK(identity.multiple_max == 16 && identity.multiple_valid && identity.multiple_current == 8);
    CHECK(identity.major_version == 0x007E);
    CHECK(identity.queue_depth == 0 && identity.security == 0x0009);

    test_ata_describe(&identity);
    CHECK(same(test_ata_lines[0], "  Model: E93 MADE-UP DISK"));
    CHECK(test_ata_has_line("  Serial number: SN-12345"));
    CHECK(test_ata_has_line("  Firmware revision: FW1.0"));
    CHECK(test_ata_has_line("  Capacity: 8388608 sectors, 4 GB"));
    CHECK(test_ata_has_line("  LBA: 28-bit, 8388608 sectors"));
    CHECK(test_ata_has_line("  CHS: 16383/16/63 (default), 16383/16/63 (current, 16514064 sectors)"));
    CHECK(test_ata_has_line("  Standards: ATA-1 to ATA/ATAPI-6"));
    CHECK(test_ata_has_line("  PIO: modes 0-4, IORDY (can be turned off), 120 ns cycle with IORDY"));
    CHECK(test_ata_has_line("  Multiword DMA: modes 0-2, mode 2 selected"));
    CHECK(test_ata_has_line("  Ultra DMA: modes 0-5, mode 5 selected"));
    CHECK(test_ata_has_line("  Multiple sectors: up to 16 a block, set to 8"));
    CHECK(test_ata_has_line("  Security: not enabled, frozen"));
    CHECK(test_ata_has_line("  Features: SMART, Security, Power Management, Write cache, Look-ahead, Host"));
    CHECK(test_ata_has_line("    Protected Area, NOP, Advanced Power Management, FLUSH CACHE"));
    CHECK(test_ata_has_line("  Not enabled: Security, Write cache, Advanced Power Management"));
    CHECK(test_ata_has_line("  IDENTIFY data: checksum correct"));
    // The last line
    CHECK(same(test_ata_lines[test_ata_line_count - 1], "  IDENTIFY data: checksum correct"));

    // A count that 28 bits cannot have is not used
    identify_set_32(60, 0xFFFFFFFF);
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.status == ATA_IDENTIFY_BAD_CHECKSUM);
    identify_words[255] = 0;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.status == ATA_IDENTIFY_OK && !identity.checksum);
    CHECK(identity.lba28_sectors == 0 && identity.sectors == 16514064);

    // Two selected modes are not valid; neither are modes without DMA
    identify_words[63] = 0x0607;
    identify_words[49] = 0x0200;
    ata_identify_decode(identify_words, FALSE, &identity);
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Multiword DMA: not supported"));
    CHECK(test_ata_has_line("  Ultra DMA: not supported"));
    CHECK(test_ata_has_line("  PIO: modes 0-4"));

    identify_words[49] = 0x0300;
    ata_identify_decode(identify_words, FALSE, &identity);
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Multiword DMA: modes 0-2"));
}

static void test_ata_lba48_disk(void)
{
    struct ata_identity identity;

    // 200 GiB: more than 28 bits can address
    identify_lba_disk(0x0FFFFFFF);
    identify_words[83] |= 0x0400;
    identify_words[86] |= 0x0400;
    identify_set_32(100, 419430400);
    ata_identify_decode(identify_words, FALSE, &identity);

    CHECK(identity.lba48 && identity.lba48_enabled && identity.lba48_sectors == 419430400);
    CHECK(identity.lba28_sectors == 0x0FFFFFFF && identity.sectors == 419430400);
    CHECK(identity.bytes == 200ULL << 30);

    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Capacity: 419430400 sectors, 200 GB"));
    CHECK(test_ata_has_line("  LBA: 48-bit, 419430400 sectors; 28-bit, 268435455 sectors"));
    CHECK(test_ata_has_prefix("  Features: SMART,"));
    CHECK(test_ata_has_line("    Area, NOP, Advanced Power Management, 48-bit LBA, FLUSH CACHE"));

    // 3 TB: more than 32 bits of sectors
    identify_words[100] = 0xA3B0;
    identify_words[101] = 0x5D50;
    identify_words[102] = 0x0001;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.sectors == 5860533168ULL);
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Capacity: 5860533168 sectors, 2.7 TB"));

    // Without the signature of word 83, its bits do not count
    identify_words[83] = 0x0400;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(!identity.lba48 && identity.lba48_sectors == 0 && identity.sectors == 0x0FFFFFFF);
    CHECK(!identity.supported_valid[1] && !identity.enabled_valid[1]);

    // More than 48 bits is not a sector count
    identify_words[83] = 0x4400;
    identify_words[103] = 0x0001;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.lba48 && identity.lba48_sectors == 0 && identity.sectors == 0x0FFFFFFF);
}

static void test_ata_sector_sizes(void)
{
    struct ata_identity identity;

    // 512-byte logical sectors, 8 of them in a 4096-byte physical sector,
    // and logical sector 0 at the second place of the first one
    identify_lba_disk(2097152);
    identify_words[106] = 0x6003;
    identify_words[209] = 0x4001;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.logical_sector_size == 512 && identity.physical_sector_size == 4096);
    CHECK(identity.alignment_valid && identity.alignment == 1);
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Sector size: 512 bytes logical, 4096 bytes physical; logical sector 0 is at"));
    CHECK(test_ata_has_line("    1 in the first physical sector"));

    // 4096-byte logical sectors (words 117-118 in words)
    identify_words[106] = 0x5000;
    identify_set_32(117, 2048);
    identify_words[209] = 0x4000;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.logical_sector_size == 4096 && identity.physical_sector_size == 4096);
    CHECK(identity.bytes == 2097152ULL * 4096);
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Sector size: 4096 bytes logical, 4096 bytes physical"));
    CHECK(test_ata_has_line("  Capacity: 2097152 sectors, 8 GB"));

    // Without the signature of word 106, the sizes are 512 bytes
    identify_words[106] = 0x1003;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.logical_sector_size == 512 && identity.physical_sector_size == 512);
    CHECK(!identity.alignment_valid);

    // A logical sector size that is too small is not used
    identify_words[106] = 0x5000;
    identify_set_32(117, 100);
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.logical_sector_size == 512);
}

static void test_ata_ssd(void)
{
    struct ata_identity identity;

    // A SATA SSD in legacy emulation, with NCQ, TRIM and a world wide name
    identify_lba_disk(0x0FFFFFFF);
    identify_words[75] = 31;
    identify_words[76] = 0x010E;
    identify_words[77] = 0x0006;
    identify_words[80] = 0x07F0;
    identify_words[83] |= 0x0400;
    identify_words[84] = 0x4163;
    identify_words[86] |= 0x0400;
    identify_words[87] = 0x4163;
    identify_set_32(100, 500118192);
    identify_words[108] = 0x5000;
    identify_words[109] = 0xC500;
    identify_words[110] = 0x1234;
    identify_words[111] = 0x5678;
    identify_words[169] = 0x0001;
    identify_words[217] = 0x0001;
    ata_identify_decode(identify_words, FALSE, &identity);

    CHECK(identity.rotation_rate == 1 && identity.trim);
    CHECK(identity.sata_capabilities == 0x010E && identity.sata_speed == 3 && identity.queue_depth == 32);
    CHECK(identity.wwn_valid && identity.wwn == 0x5000C50012345678ULL);

    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Standards: ATA/ATAPI-4 to ACS-3"));
    CHECK(test_ata_has_line("  Queue depth: 32"));
    CHECK(test_ata_has_line("  Rotation: none (solid state)"));
    CHECK(test_ata_has_line("  TRIM: supported"));
    CHECK(test_ata_has_line("  SATA: 1.5 Gb/s, 3.0 Gb/s, 6.0 Gb/s, NCQ, now 6.0 Gb/s"));
    CHECK(test_ata_has_line("  World wide name: 5000C50012345678"));
    CHECK(test_ata_has_line("    log, SMART self-test, General Purpose Logging, WRITE DMA FUA EXT, World"));
    CHECK(test_ata_has_line("  Not enabled: Write cache, Advanced Power Management"));

    // A rotating disk, and values that the standard does not define
    identify_words[217] = 7200;
    ata_identify_decode(identify_words, FALSE, &identity);
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Rotation: 7200 rpm"));
    identify_words[217] = 0x0200;
    identify_words[76] = 0xFFFF;
    identify_words[169] = 0xFFFF;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.rotation_rate == 0 && identity.sata_capabilities == 0 && !identity.trim);
    CHECK(identity.queue_depth == 0);
    test_ata_describe(&identity);
    CHECK(!test_ata_has_prefix("  Rotation:") && !test_ata_has_prefix("  SATA:") && !test_ata_has_prefix("  TRIM:"));
}

static void test_ata_atapi(void)
{
    struct ata_identity identity;

    // A CD-ROM drive: removable, 12-byte packets, DRQ within 50 us
    identify_clear();
    identify_words[0] = 0x85C0;
    identify_set_string(10, 10, "CD0001");
    identify_set_string(23, 4, "1.00");
    identify_set_string(27, 20, "E93 CD-ROM");
    identify_words[49] = 0x0300;
    identify_words[53] = 0x0006;
    identify_words[63] = 0x0007;
    identify_words[64] = 0x0003;
    identify_words[80] = 0x001E;
    identify_words[88] = 0x0407;
    ata_identify_decode(identify_words, TRUE, &identity);

    CHECK(identity.status == ATA_IDENTIFY_OK && identity.packet && identity.packet_valid);
    CHECK(identity.packet_type == ATA_PACKET_CD_ROM && identity.packet_size == 12 && identity.drq_timing == 2);
    CHECK(identity.removable && identity.sectors == 0);
    CHECK(same(ata_identify_kind(&identity), "ATAPI CD-ROM drive"));

    char capacity[48];

    ata_format_capacity(&identity, capacity);
    CHECK(same(capacity, "unknown"));

    test_ata_describe(&identity);
    CHECK(same(test_ata_lines[0], "  Model: E93 CD-ROM"));
    CHECK(test_ata_has_line("  Packet device: CD-ROM drive, 12-byte packets, removable media"));
    CHECK(test_ata_has_line("  After PACKET: DRQ within 50 us"));
    CHECK(test_ata_has_line("  Standards: ATA-1 to ATA/ATAPI-4"));
    CHECK(test_ata_has_line("  Ultra DMA: modes 0-2, mode 2 selected"));
    CHECK(!test_ata_has_prefix("  Capacity:") && !test_ata_has_prefix("  LBA:"));
    CHECK(!test_ata_has_prefix("  Multiple sectors:"));

    // A tape drive with 16-byte packets
    identify_words[0] = 0x8101;
    ata_identify_decode(identify_words, TRUE, &identity);
    CHECK(identity.packet_type == ATA_PACKET_SEQUENTIAL && identity.packet_size == 16 && !identity.removable);
    CHECK(same(ata_identify_kind(&identity), "ATAPI tape drive"));
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Packet device: tape drive, 16-byte packets"));
    CHECK(test_ata_has_line("  After PACKET: DRQ within 3 ms"));

    // A word 0 that is not an ATAPI one
    identify_words[0] = 0x0040;
    ata_identify_decode(identify_words, TRUE, &identity);
    CHECK(!identity.packet_valid);
    CHECK(same(ata_identify_kind(&identity), "ATAPI device"));
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Packet device: word 0 does not describe it"));
}

static void test_ata_compact_flash(void)
{
    struct ata_identity identity;

    identify_clear();
    identify_words[0] = ATA_COMPACT_FLASH_SIGNATURE;
    identify_words[1] = 980;
    identify_words[3] = 16;
    identify_words[6] = 32;
    identify_set_string(27, 20, "E93 CF CARD");
    identify_words[49] = 0x0200;
    identify_set_32(60, 501760);
    identify_words[83] = 0x4004;
    ata_identify_decode(identify_words, FALSE, &identity);

    CHECK(identity.compact_flash && identity.removable && identity.sectors == 501760);
    CHECK(same(ata_identify_kind(&identity), "CompactFlash card"));
    test_ata_describe(&identity);
    CHECK(test_ata_has_line("  Capacity: 501760 sectors, 245 MB (removable media)"));
    CHECK(test_ata_has_line("  CHS: 980/16/32 (default)"));
    CHECK(test_ata_has_line("  Features: CFA"));

    // A removable ATA device that is not CompactFlash
    identify_words[0] = 0x0080;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(!identity.compact_flash && identity.removable);
    CHECK(same(ata_identify_kind(&identity), "ATA removable media device"));
}

static void test_ata_bad_data(void)
{
    struct ata_identity identity;

    identify_clear();
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.status == ATA_IDENTIFY_ALL_ZERO && identity.sectors == 0 && identity.model[0] == '\0');
    CHECK(same(ata_identify_kind(&identity), "ATA device"));
    test_ata_describe(&identity);
    CHECK(test_ata_line_count == 1 && same(test_ata_lines[0], "  IDENTIFY data: none (all words are 0)"));

    for (int i = 0; i < ATA_IDENTIFY_WORDS; i++)
    {
        identify_words[i] = 0xFFFF;
    }
    ata_identify_decode(identify_words, TRUE, &identity);
    CHECK(identity.status == ATA_IDENTIFY_ALL_ONES && !identity.packet_valid);
    CHECK(same(ata_identify_kind(&identity), "ATAPI device"));
    test_ata_describe(&identity);
    CHECK(test_ata_line_count == 1 && same(test_ata_lines[0], "  IDENTIFY data: none (all words are FFFFh)"));

    // A checksum that does not match: nothing of the data is used
    identify_lba_disk(8388608);
    identify_set_checksum();
    identify_words[60] ^= 0x0100;
    ata_identify_decode(identify_words, FALSE, &identity);
    CHECK(identity.status == ATA_IDENTIFY_BAD_CHECKSUM);
    CHECK(identity.sectors == 0 && identity.model[0] == '\0' && !identity.lba);
    test_ata_describe(&identity);
    CHECK(test_ata_line_count == 1 && same(test_ata_lines[0], "  IDENTIFY data: bad checksum, not used"));

    char capacity[48];

    ata_format_capacity(&identity, capacity);
    CHECK(same(capacity, "unknown"));

    // The writer can stop the description
    identify_lba_disk(8388608);
    ata_identify_decode(identify_words, FALSE, &identity);

    int calls = 0;

    test_ata_line_count = 0;
    test_ata_stop_after = 3;
    CHECK(!ata_identify_describe(&identity, test_ata_writer, &calls));
    CHECK(test_ata_line_count == 3);
    test_ata_stop_after = 0;
}

// Video modes (video_decode.c)

static void test_video_list(void)
{
    static struct video_mode_list list;
    struct video_mode mode = {0};

    video_list_clear(&list);
    CHECK(list.count == 0);
    CHECK(video_list_first(&list, VIDEO_DEVICE_SVGA) == 0);

    mode.device = VIDEO_DEVICE_VGA;
    CHECK(video_list_add(&list, &mode));
    CHECK(video_list_add(&list, &mode));
    mode.device = VIDEO_DEVICE_SVGA;
    CHECK(video_list_add(&list, &mode));
    CHECK(video_list_first(&list, VIDEO_DEVICE_VGA) == 0);
    CHECK(video_list_first(&list, VIDEO_DEVICE_SVGA) == 2);
    CHECK(video_list_first(&list, VIDEO_DEVICE_XGA) == 3);
    CHECK(video_list_device_count(&list, VIDEO_DEVICE_VGA) == 2);
    CHECK(video_list_device_count(&list, VIDEO_DEVICE_8514) == 0);

    while (list.count < VIDEO_MODE_LIMIT)
    {
        CHECK(video_list_add(&list, &mode));
    }

    CHECK(!video_list_add(&list, &mode));
    CHECK(list.count == VIDEO_MODE_LIMIT);
}

static void test_video_format(void)
{
    struct video_mode mode = {0};
    char text[16];

    mode.model = VIDEO_MODEL_TEXT;
    mode.width = 80;
    mode.height = 25;
    video_format_resolution(&mode, text);
    CHECK(same(text, "80x25 text"));
    video_format_colors(&mode, text);
    CHECK(same(text, "16 colors"));
    mode.flags = VIDEO_FLAG_MONO;
    video_format_colors(&mode, text);
    CHECK(same(text, "monochrome"));

    mode.model = VIDEO_MODEL_PACKED;
    mode.flags = 0;
    mode.width = 1280;
    mode.height = 1024;
    video_format_resolution(&mode, text);
    CHECK(same(text, "1280x1024"));

    static const struct { uint8_t bpp; uint8_t flags; const char * text; } colors[] = {
        {1, 0, "2 colors"}, {4, 0, "16 colors"}, {8, 0, "256 colors"}, {8, VIDEO_FLAG_GRAY, "256 grays"},
        {15, 0, "32K colors"}, {16, 0, "64K colors"}, {24, 0, "16M colors"}, {32, 0, "16M colors"},
        {1, VIDEO_FLAG_MONO, "monochrome"}, {4, VIDEO_FLAG_GRAY, "16 grays"}
    };

    for (size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); i++)
    {
        mode.bpp = colors[i].bpp;
        mode.flags = colors[i].flags;
        video_format_colors(&mode, text);
        CHECK(same(text, colors[i].text));
    }

    mode.width = 640;
    mode.height = 350;
    video_set_console_size(&mode);
    CHECK(mode.cols == 80 && mode.rows == 43 && mode.char_height == 8);
    mode.width = 320;
    mode.height = 200;
    video_set_console_size(&mode);
    CHECK(mode.cols == 40 && mode.rows == 25 && mode.char_height == 8);
    mode.width = VIDEO_WIDTH_LIMIT;
    mode.height = VIDEO_HEIGHT_LIMIT;
    video_set_console_size(&mode);
    CHECK(mode.cols == VIDEO_CONSOLE_COLS_LIMIT && mode.rows == VIDEO_CONSOLE_ROWS_LIMIT);
}

static void test_video_colors(void)
{
    CHECK(video_color_rgb(0x00) == 0x000000);
    CHECK(video_color_rgb(0x01) == 0x0000AA);
    CHECK(video_color_rgb(0x06) == 0xAA5500);   // Brown
    CHECK(video_color_rgb(0x07) == 0xAAAAAA);
    CHECK(video_color_rgb(0x08) == 0x555555);
    CHECK(video_color_rgb(0x0E) == 0xFFFF55);
    CHECK(video_color_rgb(0x0F) == 0xFFFFFF);

    CHECK(video_color_gray(0x00) == 0);
    CHECK(video_color_gray(0x0F) == 0xFF);

    for (uint8_t color = 1; color < 16; color++)
    {
        CHECK(video_color_gray(color) >= 0x40);
    }

    CHECK(video_color_gray(0x01) < video_color_gray(0x02));  // Blue is darker than green
    CHECK(video_color_gray(0x07) < video_color_gray(0x0F));

    struct video_mode mode = {0};

    mode.model = VIDEO_MODEL_PACKED;
    mode.bpp = 8;
    CHECK(video_color_value(0x0C, &mode) == 0x0C);

    mode.bpp = 16;
    mode.format = (struct video_pixel_format) {5, 11, 6, 5, 5, 0};
    CHECK(video_color_value(0x0F, &mode) == 0xFFFF);
    CHECK(video_color_value(0x04, &mode) == (0x15u << 11));     // 0xAA red in 5 bits
    CHECK(video_color_value(0x06, &mode) == ((0x15u << 11) | (0x15u << 5)));

    mode.bpp = 15;
    mode.format = (struct video_pixel_format) {5, 10, 5, 5, 5, 0};
    CHECK(video_color_value(0x0F, &mode) == 0x7FFF);

    mode.bpp = 32;
    mode.format = (struct video_pixel_format) {8, 16, 8, 8, 8, 0};
    CHECK(video_color_value(0x06, &mode) == 0xAA5500);
    mode.flags = VIDEO_FLAG_GRAY;
    CHECK(video_color_value(0x0F, &mode) == 0xFFFFFF);
    CHECK(video_color_value(0x00, &mode) == 0);
    CHECK((video_color_value(0x02, &mode) & 0xFF) == ((video_color_value(0x02, &mode) >> 8) & 0xFF));

    mode.flags = VIDEO_FLAG_MONO;
    mode.bpp = 1;
    CHECK(video_color_value(0x00, &mode) == 0);
    CHECK(video_color_value(0x07, &mode) == 1);
    mode.model = VIDEO_MODEL_PLANAR;
    CHECK(video_color_value(0x0F, &mode) == 0x0F);

    CHECK(video_mono_attribute(0x07) == 0x0F);
    CHECK(video_mono_attribute(0x02) == 0x0F);
    CHECK(video_mono_attribute(0x00) == 0x00);
    CHECK(video_mono_attribute(0x4F) == 0x70);  // A colored background shows in reverse
    CHECK(video_mono_attribute(0x87) == 0x0F);  // The blink bit is not a background

    mode.model = VIDEO_MODEL_PLANAR;
    mode.flags = VIDEO_FLAG_MONO;
    CHECK(video_palette_style(&mode, FALSE) == VIDEO_PALETTE_MONO);
    mode.model = VIDEO_MODEL_TEXT;
    CHECK(video_palette_style(&mode, FALSE) == VIDEO_PALETTE_GRAY);
    mode.flags = 0;
    CHECK(video_palette_style(&mode, FALSE) == VIDEO_PALETTE_COLOR);
    CHECK(video_palette_style(&mode, TRUE) == VIDEO_PALETTE_GRAY);
    mode.flags = VIDEO_FLAG_GRAY;
    CHECK(video_palette_style(&mode, FALSE) == VIDEO_PALETTE_GRAY);

    CHECK(video_palette_rgb(0x00, VIDEO_PALETTE_MONO) == 0x000000);
    CHECK(video_palette_rgb(0x01, VIDEO_PALETTE_MONO) == 0xFFFFFF);
    CHECK(video_palette_rgb(0x06, VIDEO_PALETTE_COLOR) == 0xAA5500);
    CHECK(video_palette_rgb(0x0F, VIDEO_PALETTE_GRAY) == 0xFFFFFF);
}

static void put16(uint8_t * bytes, uint32_t offset, uint16_t value)
{
    bytes[offset] = (uint8_t) value;
    bytes[offset + 1] = (uint8_t) (value >> 8);
}

static void put32(uint8_t * bytes, uint32_t offset, uint32_t value)
{
    put16(bytes, offset, (uint16_t) value);
    put16(bytes, offset + 2, (uint16_t) (value >> 16));
}

static void test_vbe_controller(void)
{
    uint8_t block[VBE_CONTROLLER_INFO_SIZE] = {0};
    struct vbe_controller controller;
    char text[48];

    CHECK(vbe_far_to_linear(0xC0001234) == 0xC1234);
    CHECK(vbe_far_to_linear(0x00A00010) == 0xA10);

    CHECK(!vbe_decode_controller(block, &controller));

    block[0] = 'V';
    block[1] = 'E';
    block[2] = 'S';
    block[3] = 'A';
    put16(block, 4, 0x0102);
    put32(block, 6, 0xC0000040);
    put32(block, 10, 0x00000001);
    put32(block, 14, 0x00A00100);
    put16(block, 18, 16);           // 1 MB
    put32(block, 22, 0xC0000080);   // Not read before VBE 2.0
    CHECK(vbe_decode_controller(block, &controller));
    CHECK(controller.version == 0x0102);
    CHECK(controller.oem_string == 0xC0040);
    CHECK(controller.capabilities == 1);
    CHECK(controller.mode_list == 0xB00);
    CHECK(controller.memory_kb == 1024);
    CHECK(controller.vendor_name == 0);

    put16(block, 4, 0x0300);
    put32(block, 26, 0xC0000090);
    put32(block, 30, 0xC00000A0);
    CHECK(vbe_decode_controller(block, &controller));
    CHECK(controller.vendor_name == 0xC0080);
    CHECK(controller.product_name == 0xC0090);
    CHECK(controller.product_revision == 0xC00A0);

    vbe_format_version(0x0300, text);
    CHECK(same(text, "3.0"));
    vbe_format_version(0x0102, text);
    CHECK(same(text, "1.2"));
    vbe_format_version(0x0200, text);
    CHECK(same(text, "2.0"));

    const uint8_t oem[] = "  SeaBIOS VBE(C) 2011  \0garbage";
    vbe_copy_string(oem, sizeof(oem), text, sizeof(text));
    CHECK(same(text, "SeaBIOS VBE(C) 2011"));

    const uint8_t odd[] = {'A', 0x01, 'B', 0xFF, 'C'};
    vbe_copy_string(odd, sizeof(odd), text, sizeof(text));
    CHECK(same(text, "A?B?C"));
    vbe_copy_string(odd, 2, text, sizeof(text));
    CHECK(same(text, "A?"));
    vbe_copy_string(odd, sizeof(odd), text, 3);
    CHECK(same(text, "A?"));
}

// A mode information block: attributes, size, bits per pixel, memory model
static void make_mode_info(uint8_t * info, uint16_t attributes, uint16_t width, uint16_t height, uint8_t bpp,
                           uint8_t model)
{
    for (int i = 0; i < VBE_MODE_INFO_SIZE; i++)
    {
        info[i] = 0;
    }

    put16(info, 0, attributes);
    info[2] = 0x07;                 // Window A exists, readable, writable
    put16(info, 6, 64);             // 64 KB window
    put16(info, 8, 0xA000);
    // Planar modes give the bytes of a line of one plane
    put16(info, 16, (uint16_t) ((model == 3) ? width / 8 : (width * (bpp == 15 ? 16 : bpp) + 7) / 8));
    put16(info, 18, width);
    put16(info, 20, height);
    info[23] = 16;
    info[24] = (model == 3) ? bpp : 1;
    info[25] = (bpp == 15) ? 16 : bpp;
    info[27] = model;
    put32(info, 40, 0xFD000000);
}

static void test_vbe_decode_mode(void)
{
    uint8_t info[VBE_MODE_INFO_SIZE];
    struct video_mode mode;

    // 640x480, 256 colors, linear framebuffer
    make_mode_info(info, 0x9B, 640, 480, 8, 4);
    CHECK(vbe_decode_mode(info, 0x101, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.device == VIDEO_DEVICE_SVGA && mode.model == VIDEO_MODEL_PACKED && mode.id == 0x101);
    CHECK(mode.flags == VIDEO_FLAG_LINEAR && mode.bpp == 8);
    CHECK(mode.address == 0xFD000000 && mode.pitch == 640);
    CHECK(mode.cols == 80 && mode.rows == 30 && mode.char_height == 16);

    // VBE 3.0 linear pitch is used when it is given
    put16(info, 50, 1024);
    CHECK(vbe_decode_mode(info, 0x101, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.pitch == 1024);
    CHECK(vbe_decode_mode(info, 0x101, 0x0200, &mode) == VBE_MODE_USABLE);
    CHECK(mode.pitch == 640);

    // Without VBE 2.0 there is no linear framebuffer
    CHECK(vbe_decode_mode(info, 0x101, 0x0102, &mode) == VBE_MODE_NO_ACCESS);

    // Not supported by the hardware
    make_mode_info(info, 0x9A, 640, 480, 8, 4);
    CHECK(vbe_decode_mode(info, 0x101, 0x0300, &mode) == VBE_MODE_UNSUPPORTED);

    // 64K colors: 5:6:5; 32K colors: 16 bits with 5 green bits
    make_mode_info(info, 0x9B, 800, 600, 16, 6);
    info[31] = 5; info[32] = 11; info[33] = 6; info[34] = 5; info[35] = 5; info[36] = 0;
    CHECK(vbe_decode_mode(info, 0x114, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.bpp == 16 && mode.format.green_size == 6 && mode.format.red_position == 11);
    info[31] = 5; info[32] = 10; info[33] = 5; info[34] = 5;
    CHECK(vbe_decode_mode(info, 0x113, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.bpp == 15 && mode.format.red_position == 10);

    // VBE 3.0 linear masks win; missing masks get the usual layout
    make_mode_info(info, 0x9B, 1024, 768, 32, 6);
    info[54] = 8; info[55] = 0; info[56] = 8; info[57] = 8; info[58] = 8; info[59] = 16;
    CHECK(vbe_decode_mode(info, 0x144, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.format.red_position == 0 && mode.format.blue_position == 16);
    info[54] = 0;
    CHECK(vbe_decode_mode(info, 0x144, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.format.red_size == 8 && mode.format.red_position == 16 && mode.format.blue_position == 0);
    CHECK(mode.cols == 128 && mode.rows == 48);

    // 24 bits: 3 bytes per pixel
    make_mode_info(info, 0x9B, 640, 480, 24, 6);
    CHECK(vbe_decode_mode(info, 0x112, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.bpp == 24 && mode.pitch == 1920);
    put16(info, 16, 1000);  // A pitch too short for the width
    CHECK(vbe_decode_mode(info, 0x112, 0x0300, &mode) == VBE_MODE_FORMAT);

    // Too small and too large for the console
    make_mode_info(info, 0x9B, 1600, 1200, 8, 4);
    CHECK(vbe_decode_mode(info, 0x11C, 0x0300, &mode) == VBE_MODE_TOO_LARGE);
    make_mode_info(info, 0x9B, 1280, 1024, 8, 4);
    CHECK(vbe_decode_mode(info, 0x107, 0x0300, &mode) == VBE_MODE_USABLE);
    make_mode_info(info, 0x9B, 160, 100, 8, 4);
    CHECK(vbe_decode_mode(info, 0x150, 0x0300, &mode) == VBE_MODE_TOO_SMALL);

    // 16 color planar modes whose planes fit in the 64 KB window
    make_mode_info(info, 0x1B, 800, 600, 4, 3);
    CHECK(vbe_decode_mode(info, 0x102, 0x0102, &mode) == VBE_MODE_USABLE);
    CHECK(mode.model == VIDEO_MODEL_PLANAR && mode.address == 0xA0000 && mode.pitch == 100);
    CHECK(mode.cols == 100 && mode.rows == 37 && !(mode.flags & VIDEO_FLAG_LINEAR));
    make_mode_info(info, 0x1B, 1024, 768, 4, 3);
    CHECK(vbe_decode_mode(info, 0x104, 0x0300, &mode) == VBE_MODE_NO_ACCESS);
    make_mode_info(info, 0x3B, 800, 600, 4, 3);   // Not VGA compatible
    CHECK(vbe_decode_mode(info, 0x102, 0x0300, &mode) == VBE_MODE_NO_ACCESS);
    make_mode_info(info, 0x1B, 800, 600, 4, 3);
    info[2] = 0x03;                                // Window A cannot be written
    CHECK(vbe_decode_mode(info, 0x102, 0x0300, &mode) == VBE_MODE_NO_ACCESS);

    // A monochrome planar mode, and 1 bit packed pixels
    make_mode_info(info, 0x13, 640, 480, 1, 3);
    CHECK(vbe_decode_mode(info, 0x170, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.model == VIDEO_MODEL_PLANAR && (mode.flags & VIDEO_FLAG_MONO));
    make_mode_info(info, 0x9B, 640, 480, 1, 4);
    CHECK(vbe_decode_mode(info, 0x171, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.model == VIDEO_MODEL_PACKED && mode.bpp == 1 && (mode.flags & VIDEO_FLAG_MONO));
    CHECK(mode.pitch == 80);

    // YUV and CGA graphics are not drawn
    make_mode_info(info, 0x9B, 640, 480, 16, 7);
    CHECK(vbe_decode_mode(info, 0x180, 0x0300, &mode) == VBE_MODE_FORMAT);
    make_mode_info(info, 0x9B, 640, 200, 1, 1);
    CHECK(vbe_decode_mode(info, 0x181, 0x0300, &mode) == VBE_MODE_FORMAT);

    // 132x25 text
    make_mode_info(info, 0x0F, 132, 25, 4, 0);
    put16(info, 8, 0xB800);
    CHECK(vbe_decode_mode(info, 0x109, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.model == VIDEO_MODEL_TEXT && mode.cols == 132 && mode.rows == 25 && mode.bpp == 0);
    CHECK(mode.address == 0xB8000 && mode.pitch == 264 && mode.char_height == 16 && mode.flags == 0);
    make_mode_info(info, 0x07, 132, 43, 4, 0);
    put16(info, 8, 0xB000);
    CHECK(vbe_decode_mode(info, 0x10A, 0x0300, &mode) == VBE_MODE_USABLE);
    CHECK(mode.flags == VIDEO_FLAG_MONO && mode.address == 0xB0000);
    make_mode_info(info, 0x0F, 200, 60, 4, 0);
    put16(info, 8, 0xB800);
    CHECK(vbe_decode_mode(info, 0x10B, 0x0300, &mode) == VBE_MODE_TOO_LARGE);

    // VBE 1.0 without the optional information
    make_mode_info(info, 0x19, 640, 480, 4, 3);
    CHECK(vbe_decode_mode(info, 0x102, 0x0100, &mode) == VBE_MODE_UNSUPPORTED);
}

static void test_vbe_insert_mode(void)
{
    struct video_mode modes[4];
    struct video_mode mode = {0};
    uint16_t count = 0;

    mode.model = VIDEO_MODEL_PACKED;
    mode.width = 800;
    mode.height = 600;
    mode.bpp = 8;
    mode.id = 1;
    CHECK(vbe_insert_mode(modes, &count, 4, &mode));
    mode.width = 640;
    mode.height = 480;
    mode.id = 2;
    CHECK(vbe_insert_mode(modes, &count, 4, &mode));
    mode.bpp = 32;
    mode.id = 3;
    CHECK(vbe_insert_mode(modes, &count, 4, &mode));
    CHECK(count == 3);
    CHECK(modes[0].id == 2 && modes[1].id == 3 && modes[2].id == 1);

    // The same mode again is left out
    mode.id = 4;
    CHECK(!vbe_insert_mode(modes, &count, 4, &mode));
    CHECK(count == 3);

    // Text modes come first
    mode.model = VIDEO_MODEL_TEXT;
    mode.width = 132;
    mode.height = 25;
    mode.bpp = 0;
    mode.id = 5;
    CHECK(vbe_insert_mode(modes, &count, 4, &mode));
    CHECK(count == 4 && modes[0].id == 5 && modes[3].id == 1);

    // Full: a mode that sorts last is left out, another drops the last
    mode.model = VIDEO_MODEL_PACKED;
    mode.width = 1024;
    mode.height = 768;
    mode.bpp = 8;
    mode.id = 6;
    CHECK(!vbe_insert_mode(modes, &count, 4, &mode));
    mode.width = 320;
    mode.height = 200;
    mode.id = 7;
    CHECK(vbe_insert_mode(modes, &count, 4, &mode));
    CHECK(count == 4);
    CHECK(modes[0].id == 5 && modes[1].id == 7 && modes[2].id == 2 && modes[3].id == 3);
}

static void test_ibm8514_decode(void)
{
    struct ibm8514_info info;
    struct video_mode modes[2];

    // 8514 color monitor, 1 MB
    ibm8514_decode_status(0x00A0, &info);
    CHECK(info.monitor_id == 2 && info.eight_planes && !info.mono && info.high_resolution);
    CHECK(same(ibm8514_monitor_name(info.monitor_id), "IBM 8514"));
    CHECK(ibm8514_build_modes(&info, modes) == 2);
    CHECK(modes[0].width == 640 && modes[0].height == 480 && modes[0].bpp == 8);
    CHECK(modes[0].model == VIDEO_MODEL_ENGINE && modes[0].device == VIDEO_DEVICE_8514);
    CHECK(modes[0].cols == 80 && modes[0].rows == 30 && modes[0].flags == 0);
    CHECK(modes[1].width == 1024 && modes[1].id == IBM8514_MODE_1024x768);
    CHECK(modes[1].flags == VIDEO_FLAG_INTERLACED && modes[1].rows == 48);

    // 8503 monochrome monitor, 512 KB: 640x480 in 16 grays only
    ibm8514_decode_status(0x0050, &info);
    CHECK(info.monitor_id == 5 && !info.eight_planes && info.mono && !info.high_resolution);
    CHECK(ibm8514_build_modes(&info, modes) == 1);
    CHECK(modes[0].bpp == 4 && modes[0].flags == VIDEO_FLAG_GRAY);

    // 8507 monochrome, 1024x768
    ibm8514_decode_status(0x0010, &info);
    CHECK(info.mono && info.high_resolution);
    CHECK(ibm8514_build_modes(&info, modes) == 2);
    CHECK(modes[1].flags == (VIDEO_FLAG_GRAY | VIDEO_FLAG_INTERLACED));

    // 8512/8513 color, no monitor
    ibm8514_decode_status(0x0060, &info);
    CHECK(!info.mono && !info.high_resolution);
    CHECK(same(ibm8514_monitor_name(7), "none"));
    CHECK(same(ibm8514_monitor_name(0), "unknown"));
}

static void test_xga_decode(void)
{
    struct xga_info info;
    struct video_mode modes[XGA_MODE_LIMIT];

    CHECK(!xga_decode_pos(0x8FD7, 0x01, &info));
    CHECK(!xga_decode_pos(0x8FDB, 0x0C, &info));      // Not enabled
    CHECK(xga_decode_pos(0x8FDB, 0x0D, &info));       // Instance 6
    CHECK(info.instance == 6 && info.io_base == 0x2160 && info.adapter_id == 0x8FDB);
    CHECK(!info.xga2 && !info.isa && same(xga_adapter_name(&info), "XGA"));
    CHECK(xga_adapter_id_ok(0x8FD8) && xga_adapter_id_ok(0x8FDB) && !xga_adapter_id_ok(0x8FDC));
    CHECK(!xga_adapter_id_ok(0xFFFF));

    // 512 KB and an 8515: no 1024x768 with 256 colors
    xga_decode_display(0xFB, 0x01, &info);
    CHECK(info.monitor_id == 0x0B && info.memory_kb == 512 && !info.mono && info.high_resolution);
    CHECK(same(xga_monitor_name(info.monitor_id), "IBM 8515"));
    CHECK(xga_build_modes(&info, modes) == 3);
    CHECK(modes[0].width == 640 && modes[0].bpp == 4 && modes[0].pitch == 320);
    CHECK(modes[0].flags == (VIDEO_FLAG_BANKED | VIDEO_FLAG_LSB_FIRST));
    CHECK(modes[1].bpp == 8 && modes[1].flags == VIDEO_FLAG_BANKED && modes[1].pitch == 640);
    CHECK(modes[2].width == 1024 && modes[2].bpp == 4 && (modes[2].flags & VIDEO_FLAG_INTERLACED));
    CHECK(modes[2].id == 2 && modes[2].pitch == 512);
    CHECK(modes[1].address == 0xA0000 && modes[1].model == VIDEO_MODEL_PACKED && modes[1].device == VIDEO_DEVICE_XGA);

    // 1 MB: all 4 modes, none of 1 bit per pixel
    xga_decode_display(0x0A, 0x02, &info);
    CHECK(info.memory_kb == 1024);
    CHECK(xga_build_modes(&info, modes) == 4);
    CHECK(modes[3].width == 1024 && modes[3].bpp == 8 && modes[3].id == 3);

    for (uint8_t i = 0; i < 4; i++)
    {
        CHECK(modes[i].bpp != 1 && !(modes[i].flags & VIDEO_FLAG_MONO));
    }

    // An 8503: 640x480 only, in grays
    xga_decode_display(0x0D, 0x02, &info);
    CHECK(info.mono && !info.high_resolution);
    CHECK(xga_build_modes(&info, modes) == 2);
    CHECK((modes[0].flags & VIDEO_FLAG_GRAY) && (modes[1].flags & VIDEO_FLAG_GRAY));
    CHECK(same(xga_monitor_name(0x0F), "none"));

    // An XGA-2 always has 1 MB, whatever register 00h says; the INMOS
    // card as 86Box has it: POS register 2 reads with bits 4-5 set
    CHECK(xga_decode_pos(0x8FDA, 0x33, &info));
    CHECK(info.xga2 && info.instance == 1 && info.io_base == 0x2110 && info.memory_kb == 1024);
    CHECK(same(xga_adapter_name(&info), "XGA-2"));
    xga_decode_display(0x0B, 0x01, &info);
    CHECK(info.memory_kb == 1024 && xga_build_modes(&info, modes) == 4);
    info.isa = TRUE;
    CHECK(same(xga_adapter_name(&info), "INMOS XGA-2"));
    CHECK(xga_decode_pos(0x8FDB, 0x33, &info) && !info.isa && !info.xga2);
    info.isa = TRUE;
    CHECK(same(xga_adapter_name(&info), "INMOS XGA"));
}

static void test_isa_dma(void)
{
    CHECK(isa_dma_buffer_ok(0x10000, 0x10000));
    CHECK(!isa_dma_buffer_ok(0x10000, 0x10001));
    CHECK(!isa_dma_buffer_ok(0xFFFF, 2));
    CHECK(isa_dma_buffer_ok(0xFFFF, 1));
    CHECK(isa_dma_buffer_ok(0xFFFFFF, 1));
    CHECK(!isa_dma_buffer_ok(0x1000000, 1));
    CHECK(isa_dma_buffer_ok(0xFFF000, 0x1000));
    CHECK(!isa_dma_buffer_ok(0x12345, 0));
    CHECK(isa_dma_buffer_ok(0x12345, 0x4800));
    CHECK(!isa_dma_buffer_ok(0xFFFFFFFF, 2));

    // A track buffer of 18 KB in an area of 36 KB
    CHECK(isa_dma_place(0x108000, 0x9000, 0x4800) == 0);
    CHECK(isa_dma_place(0x10F000, 0x9000, 0x4800) == 0x1000);
    CHECK(isa_dma_place(0x10C000, 0x9000, 0x4800) == 0x4000);
    CHECK(isa_dma_place(0x10B900, 0x9000, 0x4800) == 0x4700);
    CHECK(isa_dma_place(0x10B7FF, 0x9000, 0x4800) == 0);
    // Too small an area, past 16 MB, a size of 0
    CHECK(isa_dma_place(0x10C000, 0x4800, 0x4800) == ISA_DMA_NO_PLACE);
    CHECK(isa_dma_place(0x10C000, 0x4000, 0x4800) == ISA_DMA_NO_PLACE);
    CHECK(isa_dma_place(0xFFF000, 0x9000, 0x4800) == ISA_DMA_NO_PLACE);
    CHECK(isa_dma_place(0x1000000, 0x9000, 0x4800) == ISA_DMA_NO_PLACE);
    CHECK(isa_dma_place(0xFFFF8000, 0x9000, 0x4800) == ISA_DMA_NO_PLACE);
    CHECK(isa_dma_place(0x100000, 0x9000, 0) == ISA_DMA_NO_PLACE);

    // An area of twice the size has a place wherever it is below 16 MB
    int all = 1;

    for (uint32_t address = 0x100000; address < 0x140000; address += 0x80)
    {
        uint32_t offset = isa_dma_place(address, 0x9000, 0x4800);

        all = all && offset != ISA_DMA_NO_PLACE && offset + 0x4800 <= 0x9000 &&
              isa_dma_buffer_ok(address + offset, 0x4800);
    }
    CHECK(all);

    // The 16-bit channels: even addresses and sizes, 128 KB pages
    CHECK(isa_dma16_buffer_ok(0x20000, 0x20000));
    CHECK(!isa_dma16_buffer_ok(0x20000, 0x20002));
    CHECK(isa_dma16_buffer_ok(0xFFFE, 4));
    CHECK(!isa_dma16_buffer_ok(0x1FFFE, 4));
    CHECK(!isa_dma16_buffer_ok(0x10001, 2));
    CHECK(!isa_dma16_buffer_ok(0x10000, 3));
    CHECK(!isa_dma16_buffer_ok(0x10000, 0));
    CHECK(isa_dma16_buffer_ok(0xFFFFFE, 2));
    CHECK(!isa_dma16_buffer_ok(0x1000000, 2));
    CHECK(!isa_dma16_buffer_ok(0xFFFFFFFE, 2));

    // A Sound Blaster 16 buffer of 8 KB in an area of 16 KB at an even
    // address suits a 16-bit channel too
    all = 1;

    for (uint32_t address = 0x100000; address < 0x140000; address += 0x22)
    {
        uint32_t offset = isa_dma_place(address, 0x4000, 0x2000);

        all = all && offset != ISA_DMA_NO_PLACE && isa_dma16_buffer_ok(address + offset, 0x2000);
    }
    CHECK(all);
}

static void test_uart_type_and_divisor(void)
{
    CHECK(uart_type_from_probe(FALSE, 0xC1) == UART_8250);
    CHECK(uart_type_from_probe(TRUE, 0x01) == UART_16450);
    CHECK(uart_type_from_probe(TRUE, 0x81) == UART_16550);
    CHECK(uart_type_from_probe(TRUE, 0xC1) == UART_16550A);
    CHECK(uart_type_from_probe(TRUE, 0xE1) == UART_16550A);
    CHECK(same(uart_type_name(UART_8250), "8250"));
    CHECK(same(uart_type_name(UART_16550A), "16550A"));
    CHECK(same(uart_type_name(9), "?"));

    CHECK(uart_divisor(115200) == 1);
    CHECK(uart_divisor(9600) == 12);
    CHECK(uart_divisor(19200) == 6);
    CHECK(uart_divisor(50) == 2304);
    CHECK(uart_divisor(110) == 0);      // 1047.27 is not a divisor
    CHECK(uart_divisor(40) == 0);
    CHECK(uart_divisor(230400) == 0);
    CHECK(uart_divisor(0) == 0);
}

static void test_uart_console_parameter(void)
{
    uint8_t port = 0;
    uint32_t baud = 0;

    CHECK(uart_parse_console("com1", &port, &baud) && port == 1 && baud == 9600);
    CHECK(uart_parse_console("COM2,19200 vga_mode=1", &port, &baud) && port == 2 && baud == 19200);
    CHECK(uart_parse_console("com4,115200", &port, &baud) && port == 4 && baud == 115200);
    CHECK(uart_parse_console("com3 mono=1", &port, &baud) && port == 3 && baud == 9600);
    CHECK(!uart_parse_console("com0", &port, &baud));
    CHECK(!uart_parse_console("com5", &port, &baud));
    CHECK(!uart_parse_console("com", &port, &baud));
    CHECK(!uart_parse_console("tty1", &port, &baud));
    CHECK(!uart_parse_console("com1,", &port, &baud));
    CHECK(!uart_parse_console("com1,110", &port, &baud));
    CHECK(!uart_parse_console("com1,96x0", &port, &baud));
    CHECK(!uart_parse_console("com1,1152000", &port, &baud));
    CHECK(!uart_parse_console("com12", &port, &baud));
}

static void test_uart_line_and_ansi(void)
{
    char text[UART_ANSI_SIZE];

    uart_format_line(0x03, text);
    CHECK(same(text, "8N1"));
    uart_format_line(0x1A, text);       // 7 bits, even parity
    CHECK(same(text, "7E1"));
    uart_format_line(0x0F, text);       // 8 bits, odd parity, 2 stop bits
    CHECK(same(text, "8O2"));
    uart_format_line(0x04, text);       // 5 bits and 1.5 stop bits
    CHECK(same(text, "5N1.5"));
    uart_format_line(0x3B, text);       // Stick parity 0
    CHECK(same(text, "8S1"));

    CHECK(uart_ansi_color(0x07, text) == 4 && same(text, "\x1B[0m"));
    CHECK(uart_ansi_color(0x0F, text) == 9 && same(text, "\x1B[0;1;37m"));
    // Light cyan (blue and green) on blue: cyan is 6, blue 4 in ANSI
    CHECK(same((uart_ansi_color(0x1B, text), text), "\x1B[0;1;36;44m"));
    // Red (CGA 4) is ANSI 1, brown (CGA 6) is ANSI 3
    CHECK(same((uart_ansi_color(0x04, text), text), "\x1B[0;31m"));
    CHECK(same((uart_ansi_color(0x06, text), text), "\x1B[0;33m"));
    // The blink bit is left out; white on light gray
    CHECK(same((uart_ansi_color(0xF0, text), text), "\x1B[0;30;47m"));
    CHECK(uart_ansi_color(0x7F, text) == 12 && same(text, "\x1B[0;1;37;47m"));

    CHECK(uart_ansi_move(1, 'A', text) == 4 && same(text, "\x1B[1A"));
    CHECK(uart_ansi_move(79, 'D', text) == 5 && same(text, "\x1B[79D"));
    CHECK(uart_ansi_move(160, 'C', text) == 6 && same(text, "\x1B[160C"));
    CHECK(uart_ansi_move(0, 'B', text) == 0 && text[0] == '\0');
    CHECK(uart_ansi_move(5, 'E', text) == 0);
}

// The keys of a string of bytes from a terminal
static int uart_keys(struct uart_input * input, const char * bytes, char * keys)
{
    int count = 0;

    for (; *bytes != '\0'; bytes++)
    {
        char key = uart_input_byte(input, (uint8_t) *bytes);

        if (key != 0)
        {
            keys[count++] = key;
        }
    }

    keys[count] = '\0';
    return count;
}

static void test_uart_input(void)
{
    struct uart_input input = { 0 };
    char keys[32];

    CHECK(uart_keys(&input, "ver\r", keys) == 4 && same(keys, "ver\n"));
    // CR LF is one Enter, LF alone is one too
    CHECK(uart_keys(&input, "a\r\nb\n\n", keys) == 5 && same(keys, "a\nb\n\n"));
    CHECK(uart_keys(&input, "x\x7F\x08", keys) == 3 && keys[1] == KEY_CHAR_BACKSPACE && keys[2] == KEY_CHAR_BACKSPACE);
    CHECK(uart_keys(&input, "\x03", keys) == 1 && keys[0] == KEY_CHAR_BREAK);
    // Other control characters are dropped, and so are bytes above 7Eh
    CHECK(uart_keys(&input, "\x01\x11\x1F\x80\xC3\xA9", keys) == 0);

    CHECK(uart_keys(&input, "\x1B[A\x1B[B\x1B[C\x1B[D", keys) == 4 && keys[0] == KEY_CHAR_UP &&
          keys[1] == KEY_CHAR_DOWN && keys[2] == KEY_CHAR_RIGHT && keys[3] == KEY_CHAR_LEFT);
    CHECK(uart_keys(&input, "\x1BOA\x1BOD\x1BOH\x1BOF", keys) == 4 && keys[0] == KEY_CHAR_UP &&
          keys[1] == KEY_CHAR_LEFT && keys[2] == KEY_CHAR_HOME && keys[3] == KEY_CHAR_END);
    CHECK(uart_keys(&input, "\x1B[2~\x1B[3~\x1B[5~\x1B[6~", keys) == 4 && keys[0] == KEY_CHAR_INSERT &&
          keys[1] == KEY_CHAR_DELETE && keys[2] == KEY_CHAR_PAGE_UP && keys[3] == KEY_CHAR_PAGE_DOWN);
    CHECK(uart_keys(&input, "\x1B[H\x1B[F\x1B[1~\x1B[4~\x1B[7~\x1B[8~", keys) == 6 && keys[0] == KEY_CHAR_HOME &&
          keys[1] == KEY_CHAR_END && keys[2] == KEY_CHAR_HOME && keys[3] == KEY_CHAR_END &&
          keys[4] == KEY_CHAR_HOME && keys[5] == KEY_CHAR_END);
    CHECK(uart_keys(&input, "\x1BOP\x1BOS\x1B[11~\x1B[14~", keys) == 4 && keys[0] == KEY_CHAR_F1 &&
          keys[1] == KEY_CHAR_F4 && keys[2] == KEY_CHAR_F1 && keys[3] == KEY_CHAR_F4);
    // Modifiers after ';' are left out: Shift+Up, Ctrl+Delete, Shift+F2
    CHECK(uart_keys(&input, "\x1B[1;2A\x1B[3;5~\x1B[1;2Q", keys) == 3 && keys[0] == KEY_CHAR_UP &&
          keys[1] == KEY_CHAR_DELETE && keys[2] == KEY_CHAR_F2);
    // Unknown sequences are dropped whole, and the text after them is kept
    CHECK(uart_keys(&input, "\x1B[15~\x1B[Zq\x1B[999999~\x1BOxz\x1Bkw", keys) == 3 && same(keys, "qzw"));

    // A lone Escape is the Escape key after UART_ESCAPE_TICKS ticks
    CHECK(uart_keys(&input, "\x1B", keys) == 0);
    for (int i = 1; i < UART_ESCAPE_TICKS; i++)
    {
        CHECK(uart_input_tick(&input) == 0);
    }
    CHECK(uart_input_tick(&input) == KEY_CHAR_ESCAPE);
    CHECK(uart_input_tick(&input) == 0);
    CHECK(uart_keys(&input, "a", keys) == 1 && same(keys, "a"));
    // Two Escapes: the first is the key, the second waits
    CHECK(uart_keys(&input, "\x1B\x1B", keys) == 1 && keys[0] == KEY_CHAR_ESCAPE);
    for (int i = 1; i < UART_ESCAPE_TICKS; i++)
    {
        CHECK(uart_input_tick(&input) == 0);
    }
    CHECK(uart_input_tick(&input) == KEY_CHAR_ESCAPE);
    // A sequence that comes in time is not the Escape key; an unfinished
    // one is dropped after the ticks
    CHECK(uart_keys(&input, "\x1B", keys) == 0);
    CHECK(uart_input_tick(&input) == 0);
    CHECK(uart_keys(&input, "[A", keys) == 1 && keys[0] == KEY_CHAR_UP);
    CHECK(uart_keys(&input, "\x1B[1", keys) == 0);
    for (int i = 0; i < UART_ESCAPE_TICKS; i++)
    {
        CHECK(uart_input_tick(&input) == 0);
    }
    CHECK(uart_keys(&input, "~b", keys) == 2 && same(keys, "~b"));
    // No ticks without a sequence
    CHECK(uart_input_tick(&input) == 0);
}

static void test_sb16_mixer(void)
{
    CHECK(sb16_decode_irq(0x01) == 2);
    CHECK(sb16_decode_irq(0x02) == 5);
    CHECK(sb16_decode_irq(0x04) == 7);
    CHECK(sb16_decode_irq(0x08) == 10);
    CHECK(sb16_decode_irq(0x06) == 5);
    CHECK(sb16_decode_irq(0x00) == SB16_NONE);
    CHECK(sb16_decode_irq(0xF0) == SB16_NONE);

    CHECK(sb16_decode_dma8(0x01) == 0);
    CHECK(sb16_decode_dma8(0x22) == 1);
    CHECK(sb16_decode_dma8(0x08) == 3);
    CHECK(sb16_decode_dma8(0x04) == SB16_NONE);
    CHECK(sb16_decode_dma8(0xE0) == SB16_NONE);
    CHECK(sb16_decode_dma16(0x22) == 5);
    CHECK(sb16_decode_dma16(0x40) == 6);
    CHECK(sb16_decode_dma16(0xC0) == 6);
    CHECK(sb16_decode_dma16(0x80) == 7);
    CHECK(sb16_decode_dma16(0x10) == SB16_NONE);
    CHECK(sb16_decode_dma16(0x0B) == SB16_NONE);

    CHECK(sb16_irq_line(2) == 9);
    CHECK(sb16_irq_line(5) == 5);
    CHECK(sb16_irq_line(10) == 10);

    // 5-bit volumes in bits 7-3, 4-bit and 2-bit ones
    CHECK(sb16_volume_percent(0xF8, 5) == 100);
    CHECK(sb16_volume_percent(0xFF, 5) == 100);
    CHECK(sb16_volume_percent(0x00, 5) == 0);
    CHECK(sb16_volume_percent(0xC0, 5) == 77);
    CHECK(sb16_volume_percent(0x20, 5) == 13);
    CHECK(sb16_volume_percent(0x80, 4) == 53);
    CHECK(sb16_volume_percent(0xC0, 2) == 100);
    CHECK(sb16_volume_percent(0x40, 2) == 33);
    CHECK(sb16_volume_percent(0xFF, 0) == 0);
    CHECK(sb16_volume_percent(0xFF, 9) == 0);

    CHECK(same(sb16_error_text(SB16_ERROR_NO_INTERRUPT), "no interrupt from the Sound Blaster"));
    CHECK(same(sb16_error_text(SB16_OK), "OK"));
    CHECK(same(sb16_error_text(99), "unknown error"));
}

static void test_sb16_transfers(void)
{
    struct sb16_commands commands;

    CHECK(sb16_output_commands(8, TRUE, &commands));
    CHECK(commands.start == 0xC6 && commands.mode == 0x00 && commands.exit_auto == 0xDA && commands.pause == 0xD0);
    CHECK(commands.ack_offset == 0x0E && commands.status_bit == SB16_STATUS_8BIT);
    CHECK(sb16_output_commands(16, TRUE, &commands));
    CHECK(commands.start == 0xB6 && commands.mode == 0x10 && commands.exit_auto == 0xD9 && commands.pause == 0xD5);
    CHECK(commands.ack_offset == 0x0F && commands.status_bit == SB16_STATUS_16BIT);
    CHECK(sb16_output_commands(8, FALSE, &commands) && commands.start == 0xC2);
    CHECK(sb16_output_commands(16, FALSE, &commands) && commands.start == 0xB2);
    CHECK(!sb16_output_commands(12, TRUE, &commands));

    CHECK(commands.has_mode && commands.auto_init);

    // The DSPs before 4.00: 8-bit only, auto-initialize from 2.00 on
    CHECK(sb16_dsp_commands(4, 16, &commands) && commands.start == 0xB6 && commands.has_mode);
    CHECK(sb16_dsp_commands(3, 8, &commands) && commands.start == 0x1C && commands.auto_init);
    CHECK(!commands.has_mode && commands.exit_auto == 0xDA && commands.pause == 0xD0 && commands.ack_offset == 0x0E);
    CHECK(sb16_dsp_commands(2, 8, &commands) && commands.start == 0x1C && commands.auto_init);
    CHECK(sb16_dsp_commands(1, 8, &commands) && commands.start == 0x14 && !commands.auto_init);
    CHECK(!sb16_dsp_commands(3, 16, &commands));
    CHECK(!sb16_dsp_commands(1, 12, &commands));

    CHECK(sb16_format_ok(4, 8, 22050));
    CHECK(sb16_format_ok(4, 16, 44100));
    CHECK(sb16_format_ok(4, 16, 5000));
    CHECK(!sb16_format_ok(4, 8, 4999));
    CHECK(!sb16_format_ok(4, 8, 44101));
    CHECK(!sb16_format_ok(4, 12, 22050));
    CHECK(sb16_format_ok(1, 8, 22050) && sb16_format_ok(3, 8, 5000));
    CHECK(!sb16_format_ok(3, 8, 22051) && !sb16_format_ok(2, 16, 22050));

    // The time constants of the older DSPs
    CHECK(sb16_time_constant(22050) == 211 && sb16_time_constant_rate(211) == 22222);
    CHECK(sb16_time_constant(11025) == 165 && sb16_time_constant_rate(165) == 10989);
    CHECK(sb16_time_constant(1000000) == 255 && sb16_time_constant(3000) == 0);
    CHECK(sb16_time_constant_rate(0) == 3906);

    // The IRQs and DMA channels that are looked for
    CHECK(sb16_old_irqs[0] == 5 && sb16_old_irqs[SB16_OLD_IRQ_COUNT - 1] == 7);
    CHECK(sb16_old_dmas[0] == 1);

    // The audio devices of the Creative Plug and Play cards
    CHECK(sb16_pnp_audio_id("CTL0031") && sb16_pnp_audio_id("CTL0045") && sb16_pnp_audio_id("CTL0001"));
    CHECK(!sb16_pnp_audio_id("CTL7002") && !sb16_pnp_audio_id("CTL2011") && !sb16_pnp_audio_id("CTL00310"));
    CHECK(!sb16_pnp_audio_id("CTL003") && !sb16_pnp_audio_id(""));

    CHECK(sb16_block_samples(8192, 8) == 4096);
    CHECK(sb16_block_samples(8192, 16) == 2048);
    CHECK(sb16_block_samples(8192, 12) == 0);
    CHECK(sb16_block_count(22050, 4096) == 6);
    CHECK(sb16_block_count(22050, 2048) == 11);
    CHECK(sb16_block_count(4096, 4096) == 1);
    CHECK(sb16_block_count(4097, 4096) == 2);
    CHECK(sb16_block_count(0, 4096) == 0);
    CHECK(sb16_block_count(5, 0) == 0);

    CHECK(sb16_block_ms(4096, 22050) == 186);
    CHECK(sb16_block_ms(2048, 22050) == 93);
    CHECK(sb16_block_ms(22050, 22050) == 1000);
    CHECK(sb16_block_ms(4000000000u, 44100) == 90702948);
    CHECK(sb16_block_ms(100, 0) == 0);
    CHECK(sb16_samples_for_ms(22050, 1000) == 22050);
    CHECK(sb16_samples_for_ms(22050, 1) == 23);
    CHECK(sb16_samples_for_ms(8000, 125) == 1000);
    CHECK(sb16_samples_for_ms(44100, 10000) == 441000);
    CHECK(sb16_samples_for_ms(44100, 0) == 0);
}

// The rises of 16-bit samples through zero, or of 8-bit ones through 80h
static uint32_t sb16_rises(const uint8_t * buffer, uint32_t samples, uint8_t bits)
{
    uint32_t rises = 0;
    int32_t before = 0;

    for (uint32_t i = 0; i < samples; i++)
    {
        int32_t value = (bits == 8) ? (int32_t) buffer[i] - 128
                                    : (int16_t) (uint16_t) (buffer[2 * i] | (buffer[2 * i + 1] << 8));

        if (i > 0 && before <= 0 && value > 0)
        {
            rises++;
        }

        before = value;
    }

    return rises;
}

static void test_sb16_tone(void)
{
    // The quarters of a turn, and between two steps of the table
    CHECK(sb16_sine(0) == 0);
    CHECK(sb16_sine(0x40000000) == 32767);
    CHECK(sb16_sine(0x80000000) == 0);
    CHECK(sb16_sine(0xC0000000) == -32767);
    CHECK(sb16_sine(0x20000000) == 23170);
    CHECK(sb16_sine(0x00800000) == 402);

    // Rises in the first quarter, falls in the second as it rose (but for
    // the rounding of the interpolation), the second half is the first
    // one below zero
    int good = 1;

    for (uint32_t phase = 0; phase < 0x40000000; phase += 0x00100000)
    {
        good = good && sb16_sine(phase + 0x00100000) >= sb16_sine(phase) &&
               sb16_sine(0x80000000 - phase) - sb16_sine(phase) >= -1 &&
               sb16_sine(0x80000000 - phase) - sb16_sine(phase) <= 1 &&
               sb16_sine(phase + 0x80000000) == -sb16_sine(phase);
    }
    CHECK(good);

    // The phase step is frequency * 2^32 / rate, rounded down
    struct sb16_tone tone;
    static const uint32_t frequencies[5] = { 1, 440, 880, 11024, 22049 };

    good = 1;

    for (int i = 0; i < 5; i++)
    {
        sb16_tone_start(&tone, frequencies[i], 22050, 16384);
        good = good && tone.step == (uint32_t) (((uint64_t) frequencies[i] << 32) / 22050) && tone.phase == 0;
    }
    CHECK(good);
    sb16_tone_start(&tone, 22050, 22050, 16384);
    CHECK(tone.step == 0);
    sb16_tone_start(&tone, 0, 22050, 16384);
    CHECK(tone.step == 0);
    sb16_tone_start(&tone, 440, 22050, 40000);
    CHECK(tone.amplitude == 32767);

    // A second of 440 Hz in 8-bit samples, of 880 Hz in 16-bit ones
    static uint8_t samples[2 * 22050 + 2];
    uint8_t lowest = 0xFF;
    uint8_t highest = 0;

    sb16_tone_start(&tone, 440, 22050, 16384);
    sb16_tone_fill(&tone, samples, 22050, 8);

    for (uint32_t i = 0; i < 22050; i++)
    {
        lowest = (samples[i] < lowest) ? samples[i] : lowest;
        highest = (samples[i] > highest) ? samples[i] : highest;
    }
    CHECK(samples[0] == 0x80);
    CHECK(lowest >= 0x40 && lowest <= 0x41 && highest >= 0xBE && highest <= 0xC0);
    CHECK(sb16_rises(samples, 22050, 8) >= 439 && sb16_rises(samples, 22050, 8) <= 440);

    samples[2 * 22050] = 0x5A;
    sb16_tone_start(&tone, 880, 22050, 16384);
    sb16_tone_fill(&tone, samples, 22050, 16);
    CHECK(sb16_rises(samples, 22050, 16) >= 879 && sb16_rises(samples, 22050, 16) <= 880);
    CHECK(samples[2 * 22050] == 0x5A);

    int16_t peak = 0;

    for (uint32_t i = 0; i < 22050; i++)
    {
        int16_t value = (int16_t) (uint16_t) (samples[2 * i] | (samples[2 * i + 1] << 8));

        peak = (value > peak) ? value : peak;
    }
    CHECK(peak > 16300 && peak <= 16384);

    // Block by block, the tone goes on where it was
    static uint8_t whole[400];
    static uint8_t parts[400];

    sb16_tone_start(&tone, 1000, 22050, 30000);
    sb16_tone_fill(&tone, whole, 200, 16);
    sb16_tone_start(&tone, 1000, 22050, 30000);
    sb16_tone_fill(&tone, parts, 77, 16);
    sb16_tone_fill(&tone, parts + 2 * 77, 123, 16);
    good = 1;

    for (int i = 0; i < 400; i++)
    {
        good = good && whole[i] == parts[i];
    }
    CHECK(good);

    // Silence
    parts[10] = 0x5A;
    sb16_silence_fill(parts, 10, 8);
    CHECK(parts[0] == 0x80 && parts[9] == 0x80 && parts[10] == 0x5A);
    sb16_silence_fill(parts, 5, 16);
    CHECK(parts[0] == 0 && parts[9] == 0 && parts[10] == 0x5A);
}

static void test_floppy_types(void)
{
    const struct floppy_drive_type * type = floppy_drive_type(4);
    uint8_t rates[FLOPPY_MAX_FORMATS];

    CHECK(type != NULL && same(type->name, "1.44 MB 3.5\"") && type->change_line);
    CHECK(floppy_drive_type(1) != NULL && !floppy_drive_type(1)->change_line);
    CHECK(floppy_drive_type(0) == NULL && floppy_drive_type(7) == NULL && floppy_drive_type(15) == NULL);

    // The same names as ISADEVS
    for (uint8_t cmos = 1; cmos <= 6; cmos++)
    {
        CHECK(floppy_drive_type(cmos) != NULL && same(floppy_drive_type(cmos)->name, isa_floppy_drive_name(cmos)));
    }

    // The data rates to try, the drive's own first
    CHECK(floppy_drive_rates(floppy_drive_type(5), TRUE, rates) == 3);
    CHECK(rates[0] == FLOPPY_RATE_1M && rates[1] == FLOPPY_RATE_500K && rates[2] == FLOPPY_RATE_250K);
    CHECK(floppy_drive_rates(floppy_drive_type(6), FALSE, rates) == 2);
    CHECK(rates[0] == FLOPPY_RATE_500K && rates[1] == FLOPPY_RATE_250K);
    CHECK(floppy_drive_rates(floppy_drive_type(2), FALSE, rates) == 2);
    CHECK(rates[0] == FLOPPY_RATE_500K && rates[1] == FLOPPY_RATE_300K);
    CHECK(floppy_drive_rates(floppy_drive_type(1), TRUE, rates) == 1 && rates[0] == FLOPPY_RATE_250K);
    CHECK(floppy_drive_rates(floppy_drive_type(3), TRUE, rates) == 1 && rates[0] == FLOPPY_RATE_250K);

    // The format of each rate
    CHECK(floppy_drive_format(floppy_drive_type(2), FLOPPY_RATE_300K) == floppy_format(FLOPPY_FORMAT_360K_IN_1200K));
    CHECK(floppy_format(FLOPPY_FORMAT_360K_IN_1200K)->geometry.double_step == 1);
    CHECK(floppy_drive_format(floppy_drive_type(2), FLOPPY_RATE_500K) == floppy_format(FLOPPY_FORMAT_1200K));
    CHECK(floppy_drive_format(floppy_drive_type(4), FLOPPY_RATE_300K) == NULL);
    CHECK(floppy_drive_format(floppy_drive_type(5), FLOPPY_RATE_250K) == floppy_format(FLOPPY_FORMAT_720K));
    CHECK(floppy_drive_format(floppy_drive_type(1), FLOPPY_RATE_250K) == floppy_format(FLOPPY_FORMAT_360K));
    CHECK(floppy_format(FLOPPY_FORMAT_COUNT) == NULL);

    CHECK(floppy_geometry_sectors(&floppy_format(FLOPPY_FORMAT_360K)->geometry) == 720);
    CHECK(floppy_geometry_sectors(&floppy_format(FLOPPY_FORMAT_360K_IN_1200K)->geometry) == 720);
    CHECK(floppy_geometry_sectors(&floppy_format(FLOPPY_FORMAT_720K)->geometry) == 1440);
    CHECK(floppy_geometry_sectors(&floppy_format(FLOPPY_FORMAT_1200K)->geometry) == 2400);
    CHECK(floppy_geometry_sectors(&floppy_format(FLOPPY_FORMAT_1440K)->geometry) == 2880);
    CHECK(floppy_geometry_sectors(&floppy_format(FLOPPY_FORMAT_2880K)->geometry) == 5760);
    CHECK(same(floppy_format(FLOPPY_FORMAT_1440K)->name, "1.44 MB"));

    CHECK(floppy_rate_kbps(FLOPPY_RATE_500K) == 500 && floppy_rate_kbps(FLOPPY_RATE_300K) == 300);
    CHECK(floppy_rate_kbps(FLOPPY_RATE_250K) == 250 && floppy_rate_kbps(FLOPPY_RATE_1M) == 1000);
    CHECK(floppy_rate_kbps(4) == 0);
}

static int chs_is(const struct floppy_chs * chs, uint8_t cylinder, uint8_t head, uint8_t sector)
{
    return chs->cylinder == cylinder && chs->head == head && chs->sector == sector;
}

static void test_floppy_chs(void)
{
    const struct floppy_geometry * f144 = &floppy_format(FLOPPY_FORMAT_1440K)->geometry;
    const struct floppy_geometry * f720 = &floppy_format(FLOPPY_FORMAT_720K)->geometry;
    const struct floppy_geometry * f360 = &floppy_format(FLOPPY_FORMAT_360K_IN_1200K)->geometry;
    struct floppy_geometry empty = { 0, 0, 0, 0, 0, 0 };
    struct floppy_chs chs;

    floppy_lba_to_chs(f144, 0, &chs);
    CHECK(chs_is(&chs, 0, 0, 1));
    floppy_lba_to_chs(f144, 17, &chs);
    CHECK(chs_is(&chs, 0, 0, 18));
    floppy_lba_to_chs(f144, 18, &chs);
    CHECK(chs_is(&chs, 0, 1, 1));
    floppy_lba_to_chs(f144, 35, &chs);
    CHECK(chs_is(&chs, 0, 1, 18));
    floppy_lba_to_chs(f144, 36, &chs);
    CHECK(chs_is(&chs, 1, 0, 1));
    floppy_lba_to_chs(f144, 2879, &chs);
    CHECK(chs_is(&chs, 79, 1, 18));
    floppy_lba_to_chs(f720, 9, &chs);
    CHECK(chs_is(&chs, 0, 1, 1));
    floppy_lba_to_chs(f720, 1439, &chs);
    CHECK(chs_is(&chs, 79, 1, 9));
    floppy_lba_to_chs(&empty, 5, &chs);
    CHECK(chs_is(&chs, 0, 0, 1));

    // A 40-track disk in an 80-track drive steps twice for each cylinder
    CHECK(floppy_physical_cylinder(f360, 39) == 78);
    CHECK(floppy_physical_cylinder(f360, 1) == 2);
    CHECK(floppy_physical_cylinder(f144, 5) == 5);
}

static int transfer_is(const struct floppy_transfer * part, uint32_t lba, uint32_t count, uint8_t cylinder,
                       uint8_t head, uint8_t sector, int multi_track)
{
    return part->lba == lba && part->count == count && chs_is(&part->start, cylinder, head, sector) &&
           (part->multi_track != 0) == multi_track;
}

static void test_floppy_split(void)
{
    const struct floppy_geometry * f144 = &floppy_format(FLOPPY_FORMAT_1440K)->geometry;
    const struct floppy_geometry * f288 = &floppy_format(FLOPPY_FORMAT_2880K)->geometry;
    const struct floppy_geometry * f720 = &floppy_format(FLOPPY_FORMAT_720K)->geometry;
    struct floppy_geometry single = { 40, 1, 9, FLOPPY_RATE_250K, 0x2A, 0 };
    struct floppy_transfer part;

    // The unit of the track buffer: a cylinder that fits, or a track
    floppy_unit(f144, 40, 36, &part);
    CHECK(transfer_is(&part, 36, 36, 1, 0, 1, 1));
    floppy_unit(f144, 2879, 36, &part);
    CHECK(transfer_is(&part, 2844, 36, 79, 0, 1, 1));
    floppy_unit(f288, 40, 36, &part);
    CHECK(transfer_is(&part, 36, 36, 0, 1, 1, 0));
    floppy_unit(f288, 80, 36, &part);
    CHECK(transfer_is(&part, 72, 36, 1, 0, 1, 0));
    floppy_unit(f720, 30, 36, &part);
    CHECK(transfer_is(&part, 18, 18, 1, 0, 1, 1));
    floppy_unit(&single, 10, 36, &part);
    CHECK(transfer_is(&part, 9, 9, 1, 0, 1, 0));
    floppy_unit(f144, 20, 18, &part);
    CHECK(transfer_is(&part, 18, 18, 0, 1, 1, 0));

    // The commands of a request stay in a unit; MT only across the heads
    floppy_chunk(f144, 10, 100, 36, &part);
    CHECK(transfer_is(&part, 10, 26, 0, 0, 11, 1));
    floppy_chunk(f144, 20, 5, 36, &part);
    CHECK(transfer_is(&part, 20, 5, 0, 1, 3, 0));
    floppy_chunk(f144, 17, 2, 36, &part);
    CHECK(transfer_is(&part, 17, 2, 0, 0, 18, 1));
    floppy_chunk(f144, 17, 1, 36, &part);
    CHECK(transfer_is(&part, 17, 1, 0, 0, 18, 0));
    floppy_chunk(f288, 30, 20, 36, &part);
    CHECK(transfer_is(&part, 30, 6, 0, 0, 31, 0));
    floppy_chunk(f144, 2879, 1, 36, &part);
    CHECK(transfer_is(&part, 2879, 1, 79, 1, 18, 0));

    // A long request, command by command: each in one cylinder, one after another
    uint32_t lba = 5;
    uint32_t left = 200;
    int parts = 0;
    int good = 1;

    while (left > 0)
    {
        floppy_chunk(f144, lba, left, 36, &part);
        good = good && part.lba == lba && part.count > 0 && part.count <= left &&
               part.lba / 36 == (part.lba + part.count - 1) / 36;
        lba += part.count;
        left -= part.count;
        parts++;
    }
    CHECK(good && parts == 6 && lba == 205);
}

static void test_floppy_status(void)
{
    CHECK(floppy_decode_status(0x00, 0x00, 0x00) == FLOPPY_RESULT_OK);
    CHECK(floppy_decode_status(0x01, 0x00, 0x00) == FLOPPY_RESULT_OK);
    CHECK(floppy_decode_status(0x40, 0x02, 0x00) == FLOPPY_RESULT_WRITE_PROTECTED);
    CHECK(floppy_decode_status(0x41, 0x03, 0x00) == FLOPPY_RESULT_WRITE_PROTECTED);
    CHECK(floppy_decode_status(0x40, 0x04, 0x00) == FLOPPY_RESULT_NOT_FOUND);
    CHECK(floppy_decode_status(0x40, 0x01, 0x00) == FLOPPY_RESULT_NOT_FOUND);
    CHECK(floppy_decode_status(0x40, 0x00, 0x01) == FLOPPY_RESULT_NOT_FOUND);
    CHECK(floppy_decode_status(0x40, 0x20, 0x20) == FLOPPY_RESULT_CRC);
    CHECK(floppy_decode_status(0x40, 0x20, 0x00) == FLOPPY_RESULT_CRC);
    CHECK(floppy_decode_status(0x40, 0x04, 0x10) == FLOPPY_RESULT_WRONG_CYLINDER);
    CHECK(floppy_decode_status(0x40, 0x04, 0x02) == FLOPPY_RESULT_WRONG_CYLINDER);
    CHECK(floppy_decode_status(0x40, 0x10, 0x00) == FLOPPY_RESULT_OVERRUN);
    CHECK(floppy_decode_status(0x40, 0x80, 0x00) == FLOPPY_RESULT_END_OF_CYLINDER);
    CHECK(floppy_decode_status(0x40, 0x84, 0x00) == FLOPPY_RESULT_NOT_FOUND);
    CHECK(floppy_decode_status(0x80, 0x00, 0x00) == FLOPPY_RESULT_INVALID);
    CHECK(floppy_decode_status(0xC0, 0x00, 0x00) == FLOPPY_RESULT_NOT_READY);
    CHECK(floppy_decode_status(0x48, 0x00, 0x00) == FLOPPY_RESULT_NOT_READY);
    CHECK(floppy_decode_status(0x50, 0x00, 0x00) == FLOPPY_RESULT_EQUIPMENT);
    // QEMU's answer for a drive without a disk
    CHECK(floppy_decode_status(0x40, 0x00, 0x00) == FLOPPY_RESULT_FAILED);

    CHECK(floppy_decode_seek(0x20, 0, 0) == FLOPPY_RESULT_OK);
    CHECK(floppy_decode_seek(0x21, 40, 40) == FLOPPY_RESULT_OK);
    CHECK(floppy_decode_seek(0x20, 5, 6) == FLOPPY_RESULT_SEEK_ERROR);
    CHECK(floppy_decode_seek(0x70, 0, 0) == FLOPPY_RESULT_EQUIPMENT);
    CHECK(floppy_decode_seek(0x80, 0, 0) == FLOPPY_RESULT_INVALID);
    CHECK(floppy_decode_seek(0x00, 0, 0) == FLOPPY_RESULT_FAILED);
    CHECK(floppy_decode_seek(0x60, 0, 0) == FLOPPY_RESULT_FAILED);

    CHECK(floppy_result_retry(FLOPPY_RESULT_OK) == FLOPPY_RETRY_NO);
    CHECK(floppy_result_retry(FLOPPY_RESULT_WRITE_PROTECTED) == FLOPPY_RETRY_NO);
    CHECK(floppy_result_retry(FLOPPY_RESULT_CRC) == FLOPPY_RETRY_YES);
    CHECK(floppy_result_retry(FLOPPY_RESULT_NOT_FOUND) == FLOPPY_RETRY_YES);
    CHECK(floppy_result_retry(FLOPPY_RESULT_OVERRUN) == FLOPPY_RETRY_YES);
    CHECK(floppy_result_retry(FLOPPY_RESULT_WRONG_CYLINDER) == FLOPPY_RETRY_RECALIBRATE);
    CHECK(floppy_result_retry(FLOPPY_RESULT_SEEK_ERROR) == FLOPPY_RETRY_RECALIBRATE);
    CHECK(floppy_result_retry(FLOPPY_RESULT_EQUIPMENT) == FLOPPY_RETRY_RECALIBRATE);
    CHECK(floppy_result_retry(FLOPPY_RESULT_TIMEOUT) == FLOPPY_RETRY_RESET);
    CHECK(floppy_result_retry(FLOPPY_RESULT_INVALID) == FLOPPY_RETRY_RESET);

    CHECK(floppy_result_block_error(FLOPPY_RESULT_OK) == BLOCK_OK);
    CHECK(floppy_result_block_error(FLOPPY_RESULT_WRITE_PROTECTED) == BLOCK_ERROR_READ_ONLY);
    CHECK(floppy_result_block_error(FLOPPY_RESULT_TIMEOUT) == BLOCK_ERROR_TIMEOUT);
    CHECK(floppy_result_block_error(FLOPPY_RESULT_CRC) == BLOCK_ERROR_IO);
    CHECK(floppy_result_block_error(FLOPPY_RESULT_NOT_FOUND) == BLOCK_ERROR_IO);
}

// A FAT boot sector with the BPB of a floppy disk
static void make_bpb(uint8_t sector[512], uint16_t total, uint16_t per_track, uint16_t heads, uint8_t media)
{
    for (int i = 0; i < 512; i++)
    {
        sector[i] = 0;
    }

    sector[0] = 0xEB;
    sector[1] = 0x3C;
    sector[2] = 0x90;
    sector[11] = 0x00;          // 512 bytes per sector
    sector[12] = 0x02;
    sector[13] = 1;             // Sectors per cluster
    sector[14] = 1;             // Reserved sectors
    sector[16] = 2;             // FATs
    sector[17] = 224;           // Root entries
    sector[19] = (uint8_t) total;
    sector[20] = (uint8_t) (total >> 8);
    sector[21] = media;
    sector[22] = 9;             // Sectors per FAT
    sector[24] = (uint8_t) per_track;
    sector[25] = (uint8_t) (per_track >> 8);
    sector[26] = (uint8_t) heads;
    sector[27] = (uint8_t) (heads >> 8);
    sector[510] = 0x55;
    sector[511] = 0xAA;
}

static int geometry_is(const struct floppy_geometry * geometry, uint8_t cylinders, uint8_t heads, uint8_t sectors,
                       uint8_t rate, uint8_t double_step)
{
    return geometry->cylinders == cylinders && geometry->heads == heads && geometry->sectors == sectors &&
           geometry->rate == rate && geometry->double_step == double_step;
}

static void test_floppy_bpb(void)
{
    const struct floppy_geometry * f144 = &floppy_format(FLOPPY_FORMAT_1440K)->geometry;
    const struct floppy_geometry * f288 = &floppy_format(FLOPPY_FORMAT_2880K)->geometry;
    const struct floppy_geometry * f720 = &floppy_format(FLOPPY_FORMAT_720K)->geometry;
    const struct floppy_geometry * f360 = &floppy_format(FLOPPY_FORMAT_360K_IN_1200K)->geometry;
    struct floppy_geometry geometry;
    uint8_t sector[512];

    make_bpb(sector, 2880, 18, 2, 0xF0);
    CHECK(floppy_geometry_from_bpb(sector, f144, &geometry));
    CHECK(geometry_is(&geometry, 80, 2, 18, FLOPPY_RATE_500K, 0) && geometry.gap == 0x1B);
    make_bpb(sector, 1440, 9, 2, 0xF9);
    CHECK(floppy_geometry_from_bpb(sector, f720, &geometry) && geometry_is(&geometry, 80, 2, 9, FLOPPY_RATE_250K, 0));
    // A 1.68 MB DMF-like format: 21 sectors per track
    make_bpb(sector, 3360, 21, 2, 0xF0);
    CHECK(floppy_geometry_from_bpb(sector, f144, &geometry) && geometry_is(&geometry, 80, 2, 21, FLOPPY_RATE_500K, 0));
    // 360 KB in a 1.2 MB drive keeps its double steps; 80 cylinders do not
    make_bpb(sector, 720, 9, 2, 0xFD);
    CHECK(floppy_geometry_from_bpb(sector, f360, &geometry) && geometry_is(&geometry, 40, 2, 9, FLOPPY_RATE_300K, 1));
    make_bpb(sector, 1440, 9, 2, 0xF9);
    CHECK(floppy_geometry_from_bpb(sector, f360, &geometry) && geometry_is(&geometry, 80, 2, 9, FLOPPY_RATE_300K, 0));
    // Single-sided 160 KB, and a total that is not whole cylinders
    make_bpb(sector, 320, 8, 1, 0xFE);
    CHECK(floppy_geometry_from_bpb(sector, f360, &geometry) && geometry_is(&geometry, 40, 1, 8, FLOPPY_RATE_300K, 1));
    make_bpb(sector, 2870, 18, 2, 0xF0);
    CHECK(floppy_geometry_from_bpb(sector, f144, &geometry) && geometry.cylinders == 80);
    // The 32-bit total when the 16-bit one is 0
    make_bpb(sector, 0, 18, 2, 0xF0);
    sector[32] = 0x40;
    sector[33] = 0x0B;
    CHECK(floppy_geometry_from_bpb(sector, f144, &geometry) && geometry.cylinders == 80);
    // 36 sectors per track only at 1 Mbps
    make_bpb(sector, 5760, 36, 2, 0xF0);
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    CHECK(floppy_geometry_from_bpb(sector, f288, &geometry) && geometry_is(&geometry, 80, 2, 36, FLOPPY_RATE_1M, 0));

    // What a floppy disk cannot have
    make_bpb(sector, 2880, 18, 2, 0xF0);
    sector[12] = 0x04;
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    make_bpb(sector, 2880, 0, 2, 0xF0);
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    make_bpb(sector, 2880, 18, 3, 0xF0);
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    make_bpb(sector, 2880, 18, 0, 0xF0);
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    make_bpb(sector, 2880, 18, 2, 0x00);
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    make_bpb(sector, 0, 18, 2, 0xF0);
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    make_bpb(sector, 2880, 18, 2, 0xF0);
    sector[13] = 3;
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    make_bpb(sector, 2880, 18, 2, 0xF0);
    sector[16] = 0;
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    make_bpb(sector, 3600, 18, 2, 0xF0);    // 100 cylinders
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
    for (int i = 0; i < 512; i++)
    {
        sector[i] = 0;
    }
    CHECK(!floppy_geometry_from_bpb(sector, f144, &geometry));
}

static void test_floppy_specify(void)
{
    uint8_t bytes[2];

    // 500 Kbps: 4 ms steps (SRT 12), 240 ms unload (15 x 16 ms), 16 ms load (8 x 2 ms)
    floppy_specify_bytes(FLOPPY_RATE_500K, 4000, 16000, 240000, bytes);
    CHECK(bytes[0] == 0xCF && bytes[1] == 0x10);
    // 250 Kbps: the units are twice as long
    floppy_specify_bytes(FLOPPY_RATE_250K, 6000, 16000, 240000, bytes);
    CHECK(bytes[0] == 0xD8 && bytes[1] == 0x08);
    // 1 Mbps: half as long, and the unload time is cut at its largest (0)
    floppy_specify_bytes(FLOPPY_RATE_1M, 4000, 16000, 240000, bytes);
    CHECK(bytes[0] == 0x80 && bytes[1] == 0x20);
    // 300 Kbps: units of 1.67 ms, rounded up
    floppy_specify_bytes(FLOPPY_RATE_300K, 4000, 16000, 240000, bytes);
    CHECK(bytes[0] == 0xDA && bytes[1] == 0x0A);
    // The limits of the fields; bit 0 (non-DMA) always clear
    floppy_specify_bytes(FLOPPY_RATE_500K, 100000, 1000000, 1, bytes);
    CHECK(bytes[0] == 0x01 && bytes[1] == 0x00);
    floppy_specify_bytes(FLOPPY_RATE_500K, 0, 0, 0, bytes);
    CHECK(bytes[0] == 0xF1 && bytes[1] == 0x02);
}

// Writes a little-endian number of 2 or 4 bytes
static void put_le(uint8_t * bytes, uint32_t value, int size)
{
    for (int i = 0; i < size; i++)
    {
        bytes[i] = (uint8_t) (value >> (8 * i));
    }
}

// Makes the headers of a user-mode program: an i386 executable with the
// program headers after the ELF header, and the segments of the arguments
// (type, offset, address, file size, memory size, flags each)
static void make_elf(uint8_t * file, uint32_t entry, int count, const uint32_t segments[][6])
{
    for (int i = 0; i < APP_ELF_HEADER_SIZE; i++)
    {
        file[i] = 0;
    }

    file[0] = 0x7F;
    file[1] = 'E';
    file[2] = 'L';
    file[3] = 'F';
    file[4] = 1;                    // 32-bit
    file[5] = 1;                    // Little-endian
    file[6] = 1;
    put_le(file + 16, 2, 2);        // An executable
    put_le(file + 18, 3, 2);        // i386
    put_le(file + 20, 1, 4);
    put_le(file + 24, entry, 4);
    put_le(file + 28, 52, 4);       // The program headers follow
    put_le(file + 40, 52, 2);
    put_le(file + 42, 32, 2);
    put_le(file + 44, (uint32_t) count, 2);

    for (int i = 0; i < count; i++)
    {
        uint8_t * program = file + 52 + 32 * i;
        put_le(program, segments[i][0], 4);
        put_le(program + 4, segments[i][1], 4);
        put_le(program + 8, segments[i][2], 4);
        put_le(program + 12, segments[i][2], 4);
        put_le(program + 16, segments[i][3], 4);
        put_le(program + 20, segments[i][4], 4);
        put_le(program + 24, segments[i][5], 4);
    }
}

static void test_app_elf(void)
{
    static uint8_t file[APP_ELF_HEADER_SIZE];
    struct app_elf_image image;

    // Code (read and execute), and data with its BSS
    const uint32_t two[][6] = {
        { 1, 0x80, 0, 0x2111, 0x2111, 5 },
        { 1, 0x21A0, 0x2120, 0x258, 0x26A0, 6 }
    };
    make_elf(file, 0, 2, two);
    CHECK(app_elf_read(file, sizeof(file), 0x2400, 65536, 16384, &image) == APP_ELF_OK);
    CHECK(image.entry == 0 && image.segment_count == 2);
    CHECK(image.segments[1].offset == 0x21A0 && image.segments[1].address == 0x2120);
    CHECK(image.segments[1].file_size == 0x258 && image.segments[1].memory_size == 0x26A0);
    CHECK(image.end == 0x47C0);
    // The stack follows at a 16-byte boundary
    CHECK(image.size == 0x47C0 + 16384);

    // Other program headers are left out
    const uint32_t with_note[][6] = {
        { 4, 0x80, 0x100, 0x10, 0x10, 4 },
        { 1, 0x80, 0, 0x100, 0x105, 5 }
    };
    make_elf(file, 0x10, 2, with_note);
    CHECK(app_elf_read(file, sizeof(file), 0x200, 65536, 4096, &image) == APP_ELF_OK);
    CHECK(image.segment_count == 1 && image.end == 0x105 && image.size == 0x110 + 4096);

    // Only as much of the header as the file has is read
    make_elf(file, 0, 2, two);
    CHECK(app_elf_read(file, 40, 40, 65536, 16384, &image) == APP_ELF_NOT_ELF);
    CHECK(app_elf_read(file, sizeof(file), 0x70, 65536, 16384, &image) == APP_ELF_BAD_HEADERS);

    // Not ELF, or another kind of ELF file
    file[1] = 'X';
    CHECK(app_elf_read(file, sizeof(file), 0x2400, 65536, 16384, &image) == APP_ELF_NOT_ELF);
    const struct
    {
        int position;
        uint8_t value;
    } kinds[] = {
        { 4, 2 },       // 64-bit
        { 5, 2 },       // Big-endian
        { 16, 3 },      // A shared object
        { 18, 62 },     // x86-64
    };
    for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++)
    {
        make_elf(file, 0, 2, two);
        file[kinds[i].position] = kinds[i].value;
        CHECK(app_elf_read(file, sizeof(file), 0x2400, 65536, 16384, &image) == APP_ELF_WRONG_KIND);
    }

    // The data is beyond the end of the file
    make_elf(file, 0, 2, two);
    CHECK(app_elf_read(file, sizeof(file), 0x23F0, 65536, 16384, &image) == APP_ELF_BAD_HEADERS);

    // More data in the file than in the memory
    const uint32_t file_larger[][6] = { { 1, 0x80, 0, 0x200, 0x100, 5 } };
    make_elf(file, 0, 1, file_larger);
    CHECK(app_elf_read(file, sizeof(file), 0x400, 65536, 4096, &image) == APP_ELF_BAD_HEADERS);

    // Overlapping segments
    const uint32_t overlap[][6] = {
        { 1, 0x80, 0, 0x100, 0x100, 5 },
        { 1, 0x180, 0xF0, 0x10, 0x10, 6 }
    };
    make_elf(file, 0, 2, overlap);
    CHECK(app_elf_read(file, sizeof(file), 0x400, 65536, 4096, &image) == APP_ELF_BAD_HEADERS);

    // The entry must be in a segment of code
    make_elf(file, 0x2200, 2, two);
    CHECK(app_elf_read(file, sizeof(file), 0x2400, 65536, 16384, &image) == APP_ELF_BAD_HEADERS);
    make_elf(file, 0x3000, 2, two);
    CHECK(app_elf_read(file, sizeof(file), 0x2400, 65536, 16384, &image) == APP_ELF_BAD_HEADERS);

    // The program headers must be in the bytes read
    make_elf(file, 0, 2, two);
    put_le(file + 28, 500, 4);
    CHECK(app_elf_read(file, sizeof(file), 0x2400, 65536, 16384, &image) == APP_ELF_BAD_HEADERS);
    make_elf(file, 0, 2, two);
    put_le(file + 42, 40, 2);
    CHECK(app_elf_read(file, sizeof(file), 0x2400, 65536, 16384, &image) == APP_ELF_BAD_HEADERS);

    // Too many segments
    const uint32_t many[][6] = {
        { 1, 0x80, 0x000, 0x10, 0x10, 5 }, { 1, 0x80, 0x100, 0x10, 0x10, 6 }, { 1, 0x80, 0x200, 0x10, 0x10, 6 },
        { 1, 0x80, 0x300, 0x10, 0x10, 6 }, { 1, 0x80, 0x400, 0x10, 0x10, 6 }
    };
    make_elf(file, 0, 5, many);
    CHECK(app_elf_read(file, sizeof(file), 0x400, 65536, 4096, &image) == APP_ELF_BAD_HEADERS);

    // It must fit in the memory with its stack; an address near the end of
    // the 32-bit space does not wrap around
    make_elf(file, 0, 2, two);
    CHECK(app_elf_read(file, sizeof(file), 0x2400, 0x47C0 + 16384, 16384, &image) == APP_ELF_OK);
    CHECK(app_elf_read(file, sizeof(file), 0x2400, 0x47C0 + 16383, 16384, &image) == APP_ELF_TOO_LARGE);
    CHECK(app_elf_read(file, sizeof(file), 0x2400, 0x4000, 16384, &image) == APP_ELF_TOO_LARGE);
    const uint32_t high[][6] = { { 1, 0x80, 0xFFFFFF00, 0x10, 0x200, 5 } };
    make_elf(file, 0xFFFFFF00, 1, high);
    CHECK(app_elf_read(file, sizeof(file), 0x400, 65536, 4096, &image) == APP_ELF_TOO_LARGE);
}

// Makes the checksum byte at offset right for size bytes
static void acpi_fix_checksum(uint8_t * data, uint32_t size, uint32_t offset)
{
    uint8_t sum = 0;

    data[offset] = 0;
    for (uint32_t i = 0; i < size; i++)
    {
        sum = (uint8_t) (sum + data[i]);
    }
    data[offset] = (uint8_t) (0x100 - sum);
}

static void acpi_put32(uint8_t * bytes, uint32_t value)
{
    for (int i = 0; i < 4; i++)
    {
        bytes[i] = (uint8_t) (value >> (8 * i));
    }
}

// A table header with the signature and the length, checksum not yet made
static void acpi_header(uint8_t * table, const char * signature, uint32_t length)
{
    for (uint32_t i = 0; i < length; i++)
    {
        table[i] = 0;
    }
    for (int i = 0; i < 4; i++)
    {
        table[i] = (uint8_t) signature[i];
    }
    acpi_put32(table + 4, length);
}

static void test_acpi_rsdp(void)
{
    uint8_t memory[256] = {0};
    struct acpi_rsdp rsdp;

    CHECK(acpi_find_rsdp(memory, sizeof(memory), &rsdp) == ACPI_NOT_FOUND);

    // An ACPI 1.0 RSDP at offset 48
    uint8_t * candidate = memory + 48;
    for (int i = 0; i < 8; i++)
    {
        candidate[i] = (uint8_t) "RSD PTR "[i];
    }
    acpi_put32(candidate + 16, 0x07FE1234);
    acpi_fix_checksum(candidate, ACPI_RSDP_SIZE, 8);
    CHECK(acpi_find_rsdp(memory, sizeof(memory), &rsdp) == 48);
    CHECK(rsdp.revision == 0 && rsdp.rsdt == 0x07FE1234 && rsdp.xsdt == 0);

    // Not on a 16-byte boundary, or with a wrong checksum: not found
    CHECK(acpi_find_rsdp(memory + 8, sizeof(memory) - 8, &rsdp) == ACPI_NOT_FOUND);
    candidate[8]++;
    CHECK(acpi_find_rsdp(memory, sizeof(memory), &rsdp) == ACPI_NOT_FOUND);

    // ACPI 2.0: the XSDT, when the extended checksum is right too
    candidate[15] = 2;
    acpi_put32(candidate + 20, ACPI_RSDP_SIZE_2);
    acpi_put32(candidate + 24, 0x07FE2000);
    acpi_put32(candidate + 28, 0);
    acpi_fix_checksum(candidate, ACPI_RSDP_SIZE, 8);
    acpi_fix_checksum(candidate, ACPI_RSDP_SIZE_2, 32);
    CHECK(acpi_find_rsdp(memory, sizeof(memory), &rsdp) == 48);
    CHECK(rsdp.revision == 2 && rsdp.rsdt == 0x07FE1234 && rsdp.xsdt == 0x07FE2000);
    candidate[32]++;
    CHECK(acpi_find_rsdp(memory, sizeof(memory), &rsdp) == 48);
    CHECK(rsdp.xsdt == 0);
}

static void test_acpi_tables(void)
{
    uint8_t rsdt[ACPI_HEADER_SIZE + 8];
    uint8_t xsdt[ACPI_HEADER_SIZE + 16];

    acpi_header(rsdt, "RSDT", sizeof(rsdt));
    acpi_put32(rsdt + ACPI_HEADER_SIZE, 0x1000);
    acpi_put32(rsdt + ACPI_HEADER_SIZE + 4, 0x2000);
    acpi_fix_checksum(rsdt, sizeof(rsdt), 9);
    CHECK(acpi_table_ok(rsdt, sizeof(rsdt), "RSDT"));
    CHECK(!acpi_table_ok(rsdt, sizeof(rsdt), "XSDT"));
    CHECK(!acpi_table_ok(rsdt, sizeof(rsdt) - 1, "RSDT"));
    CHECK(acpi_sdt_count(rsdt, 4) == 2);
    CHECK(acpi_sdt_entry(rsdt, 4, 1) == 0x2000);
    rsdt[20]++;
    CHECK(!acpi_table_ok(rsdt, sizeof(rsdt), "RSDT"));

    acpi_header(xsdt, "XSDT", sizeof(xsdt));
    acpi_put32(xsdt + ACPI_HEADER_SIZE + 8, 0x3000);
    acpi_put32(xsdt + ACPI_HEADER_SIZE + 12, 0x1);
    acpi_fix_checksum(xsdt, sizeof(xsdt), 9);
    CHECK(acpi_table_ok(xsdt, sizeof(xsdt), "XSDT"));
    CHECK(acpi_sdt_count(xsdt, 8) == 2);
    CHECK(acpi_sdt_entry(xsdt, 8, 1) == 0x100003000ULL);

    // A length shorter than the header
    acpi_put32(xsdt + 4, 20);
    CHECK(!acpi_table_ok(xsdt, sizeof(xsdt), "XSDT"));
}

static void test_acpi_fadt(void)
{
    uint8_t table[244] = {0};
    struct acpi_fadt fadt;

    // An ACPI 1.0 FADT (116 bytes): no reset register
    acpi_header(table, "FACP", 116);
    acpi_put32(table + 40, 0x07FE0040);
    acpi_put32(table + 48, 0xB2);
    table[52] = 0xF1;
    acpi_put32(table + 64, 0x604);
    acpi_put32(table + 68, 0);
    acpi_put32(table + 112, 1u << 10);
    acpi_read_fadt(table, &fadt);
    CHECK(fadt.dsdt == 0x07FE0040 && fadt.smi_command == 0xB2 && fadt.acpi_enable == 0xF1);
    CHECK(fadt.pm1a_control == 0x604 && fadt.pm1b_control == 0);
    CHECK(!fadt.reset_supported);

    // A later FADT with the reset register in I/O space, and X_DSDT
    acpi_put32(table + 4, sizeof(table));
    table[116] = ACPI_SPACE_IO;
    table[117] = 8;
    acpi_put32(table + 120, 0xCF9);
    table[128] = 0x06;
    acpi_read_fadt(table, &fadt);
    CHECK(fadt.reset_supported && fadt.reset_space == ACPI_SPACE_IO);
    CHECK(fadt.reset_address == 0xCF9 && fadt.reset_value == 0x06);
    acpi_put32(table + 40, 0);
    acpi_put32(table + 140, 0x07FE5000);
    acpi_read_fadt(table, &fadt);
    CHECK(fadt.dsdt == 0x07FE5000);

    // Without the flag, or in another address space, there is no reset
    acpi_put32(table + 112, 0);
    acpi_read_fadt(table, &fadt);
    CHECK(!fadt.reset_supported);
    acpi_put32(table + 112, 1u << 10);
    table[116] = 2;
    acpi_read_fadt(table, &fadt);
    CHECK(!fadt.reset_supported);
}

static void test_acpi_s5(void)
{
    uint8_t type_a = 0xEE;
    uint8_t type_b = 0xEE;

    // Name (_S5_, Package (4) {Zero, Zero, Zero, Zero}), as QEMU has it
    const uint8_t qemu[] = {0x10, 0x08, 0x08, '_', 'S', '5', '_', 0x12, 0x06, 0x04, 0x00, 0x00, 0x00, 0x00};
    CHECK(acpi_find_s5(qemu, sizeof(qemu), &type_a, &type_b));
    CHECK(type_a == 0 && type_b == 0);

    // Name (\_S5_, Package (2) {0x07, One}), after a use of the name
    const uint8_t root[] = {0xA0, '_', 'S', '5', '_', 0x08, '\\', '_', 'S', '5', '_', 0x12, 0x07, 0x02,
                            0x0A, 0x07, 0x01};
    CHECK(acpi_find_s5(root, sizeof(root), &type_a, &type_b));
    CHECK(type_a == 7 && type_b == 1);

    // A package length of two bytes and word values
    const uint8_t longer[] = {0x08, '_', 'S', '5', '_', 0x12, 0x40, 0x00, 0x02, 0x0B, 0x05, 0x00, 0x0A, 0x05};
    CHECK(acpi_find_s5(longer, sizeof(longer), &type_a, &type_b));
    CHECK(type_a == 5 && type_b == 5);

    // One element: SLP_TYPb is the same
    const uint8_t one[] = {0x08, '_', 'S', '5', '_', 0x12, 0x03, 0x01, 0x0A, 0x03};
    CHECK(acpi_find_s5(one, sizeof(one), &type_a, &type_b));
    CHECK(type_a == 3 && type_b == 3);

    // No package, not there, or cut off
    const uint8_t no_package[] = {0x08, '_', 'S', '5', '_', 0x0A, 0x05};
    CHECK(!acpi_find_s5(no_package, sizeof(no_package), &type_a, &type_b));
    const uint8_t s4[] = {0x08, '_', 'S', '4', '_', 0x12, 0x06, 0x04, 0x00, 0x00, 0x00, 0x00};
    CHECK(!acpi_find_s5(s4, sizeof(s4), &type_a, &type_b));
    CHECK(!acpi_find_s5(qemu, 9, &type_a, &type_b));
    const uint8_t cut[] = {0x08, '_', 'S', '5', '_', 0x12, 0x06, 0x02, 0x0A};
    CHECK(!acpi_find_s5(cut, sizeof(cut), &type_a, &type_b));
}

static void test_legacy_video_decode(void)
{
    struct ega_info ega;
    struct video_mode modes[EGA_MODE_LIMIT];

    // Without an EGA BIOS, BX comes back as it was given (BL = 10h)
    CHECK(!ega_decode_info(0x0010, 0x0000, &ega));
    CHECK(!ega_decode_info(0x0203, 0x0009, &ega));

    // 256 KB and an Enhanced Color Display (switches 1001b)
    CHECK(ega_decode_info(0x0003, 0x0009, &ega));
    CHECK(ega.memory_kb == 256 && !ega.mono && ega.high_resolution && ega.switches == 9);
    CHECK(same(ega_display_name(&ega), "Enhanced Color Display"));
    CHECK(ega_build_modes(&ega, modes) == 5);
    CHECK(modes[0].id == 0x01 && modes[0].cols == 40 && modes[0].char_height == 14);
    CHECK(modes[1].id == 0x03 && modes[1].model == VIDEO_MODEL_TEXT && modes[1].address == 0xB8000);
    CHECK(modes[2].id == 0x0D && modes[2].model == VIDEO_MODEL_PLANAR && modes[2].pitch == 40);
    CHECK(modes[2].cols == 40 && modes[2].rows == 25 && modes[2].char_height == 8);
    CHECK(modes[3].id == 0x0E && modes[3].width == 640 && modes[3].pitch == 80 && modes[3].bpp == 4);
    CHECK(modes[4].id == 0x10 && modes[4].height == 350 && modes[4].rows == 43);
    CHECK(modes[4].address == 0xA0000 && modes[4].device == VIDEO_DEVICE_EGA);

    // 64 KB: no 640x350 with 16 colors; a color display has 200 lines
    CHECK(ega_decode_info(0x0000, 0x0003, &ega) && ega.high_resolution);
    CHECK(ega_build_modes(&ega, modes) == 4);
    CHECK(ega_decode_info(0x0001, 0x0008, &ega) && !ega.high_resolution);
    CHECK(same(ega_display_name(&ega), "Color Display"));
    CHECK(ega_build_modes(&ega, modes) == 4 && modes[1].char_height == 8);

    // A monochrome display: 80x25 monochrome text only
    CHECK(ega_decode_info(0x0101, 0x000B, &ega) && ega.mono && !ega.high_resolution);
    CHECK(same(ega_display_name(&ega), "Monochrome Display"));
    CHECK(ega_build_modes(&ega, modes) == 1);
    CHECK(modes[0].id == 0x07 && modes[0].address == 0xB0000 && modes[0].flags == VIDEO_FLAG_MONO);

    // CGA: the graphics modes have their odd lines in a bank of their own
    CHECK(cga_build_modes(modes) == CGA_MODE_LIMIT);
    CHECK(modes[0].id == 0x01 && modes[0].char_height == 8 && modes[0].pitch == 80);
    CHECK(modes[2].id == 0x04 && modes[2].model == VIDEO_MODEL_PACKED && modes[2].bpp == 2);
    CHECK(modes[2].pitch == 80 && modes[2].flags == VIDEO_FLAG_LINE_BANKS && modes[2].cols == 40);
    CHECK(modes[3].id == 0x06 && modes[3].bpp == 1 && modes[3].pitch == 80 && modes[3].rows == 25);
    CHECK(modes[3].flags == (VIDEO_FLAG_LINE_BANKS | VIDEO_FLAG_MONO));
    CHECK(video_color_value(0x0F, &modes[3]) == 1);

    char text[16];

    video_format_colors(&modes[2], text);
    CHECK(same(text, "4 colors"));

    // The 4 colors of mode 04h
    CHECK(video_color_value(0x00, &modes[2]) == 0 && video_color_value(0x03, &modes[2]) == 1);
    CHECK(video_color_value(0x05, &modes[2]) == 2 && video_color_value(0x0E, &modes[2]) == 3);
    CHECK(video_cga_color(0x06) == 2 && video_cga_color(0x09) == 1 && video_cga_color(0x07) == 3);
    CHECK(video_cga_attribute(0x07) == 0x07);           // White on black
    CHECK(video_cga_attribute(0x11) == 0x11);           // Blue on blue: the same, on purpose
    CHECK(video_cga_attribute(0x13) == 0x10);           // Cyan on blue: black on blue
    CHECK(video_cga_attribute(0x1B) == 0x10);           // Light cyan on blue: black on blue
    CHECK(video_cga_attribute(0x7F) == 0x70);           // White on light gray
    CHECK(video_cga_attribute(0x08) == 0x08);

    // MDA
    CHECK(mda_build_modes(modes) == 1);
    CHECK(modes[0].device == VIDEO_DEVICE_MDA && modes[0].address == 0xB0000 && modes[0].char_height == 14);
}

static void test_mcga_decode(void)
{
    struct video_mode modes[MCGA_MODE_LIMIT];
    boolean mono = TRUE;
    char text[16];

    // INT 10h, AX = 1A00h: AL = 1Ah and the display code in BL
    CHECK(mcga_decode_display(0x001A, 0x000C, &mono) && !mono);
    CHECK(mcga_decode_display(0x001A, 0x000B, &mono) && mono);
    CHECK(!mcga_decode_display(0x001A, 0x0008, &mono));     // A VGA with a color display
    CHECK(!mcga_decode_display(0x1A00, 0x000C, &mono));     // A BIOS without the function
    CHECK(!mcga_decode_display(0x001A, 0x0004, &mono));     // A CGA

    CHECK(mcga_build_modes(modes) == MCGA_MODE_LIMIT);

    for (uint8_t i = 0; i < MCGA_MODE_LIMIT; i++)
    {
        CHECK(modes[i].device == VIDEO_DEVICE_MCGA);
    }

    CHECK(modes[1].id == 0x03 && modes[1].model == VIDEO_MODEL_TEXT && modes[1].char_height == 16);
    CHECK(modes[1].address == 0xB8000 && modes[1].pitch == 160);
    CHECK(modes[2].id == 0x04 && modes[2].bpp == 2 && modes[2].flags == VIDEO_FLAG_LINE_BANKS);

    // Mode 11h: one bit a pixel at 0xA0000, 80x30 characters
    CHECK(modes[4].id == 0x11 && modes[4].bpp == 1 && modes[4].flags == VIDEO_FLAG_MONO);
    CHECK(modes[4].address == 0xA0000 && modes[4].pitch == 80 && modes[4].cols == 80 && modes[4].rows == 30);
    CHECK(video_color_value(0x00, &modes[4]) == 0 && video_color_value(0x07, &modes[4]) == 1);

    // Mode 13h: one byte a pixel; the console colors are the first 16 entries
    CHECK(modes[5].id == 0x13 && modes[5].bpp == 8 && modes[5].flags == 0 && modes[5].model == VIDEO_MODEL_PACKED);
    CHECK(modes[5].address == 0xA0000 && modes[5].pitch == 320 && modes[5].cols == 40 && modes[5].rows == 25);
    CHECK(video_color_value(0x0E, &modes[5]) == 0x0E);
    video_format_colors(&modes[5], text);
    CHECK(same(text, "256 colors"));
}

static void test_hercules_olivetti_decode(void)
{
    struct video_mode modes[OLIVETTI_MODE_LIMIT];
    char text[16];

    // The identification bits of the status register; bit 7 is the retrace
    CHECK(hercules_decode_id(0x00) == HERCULES_GRAPHICS && hercules_decode_id(0xF0) == HERCULES_GRAPHICS);
    CHECK(hercules_decode_id(0x90) == HERCULES_PLUS && hercules_decode_id(0x5F) == HERCULES_INCOLOR);
    CHECK(same(hercules_card_name(HERCULES_INCOLOR), "Hercules InColor Card"));
    CHECK(same(hercules_card_name(HERCULES_PLUS), "Hercules Graphics Card Plus"));

    // 720x348 in four banks of scan lines at 0xB0000, 90x43 characters
    CHECK(hercules_build_modes(HERCULES_GRAPHICS, modes) == HERCULES_MODE_LIMIT);
    CHECK(modes[0].id == 0x07 && modes[0].address == 0xB0000 && modes[0].device == VIDEO_DEVICE_HERCULES);
    CHECK(modes[1].model == VIDEO_MODEL_PACKED && modes[1].bpp == 1 && modes[1].address == 0xB0000);
    CHECK(modes[1].flags == (VIDEO_FLAG_LINE_BANKS | VIDEO_FLAG_MONO) && modes[1].pitch == 90);
    CHECK(modes[1].cols == 90 && modes[1].rows == 43 && modes[1].char_height == 8);
    CHECK(video_line_banks(&modes[1]) == 4 && video_line_banks(&modes[0]) == 1);
    CHECK(hercules_build_modes(HERCULES_INCOLOR, modes) == HERCULES_MODE_LIMIT);
    CHECK(modes[1].bpp == 4 && modes[1].flags == VIDEO_FLAG_LINE_BANKS && modes[1].pitch == 90);
    video_format_colors(&modes[1], text);
    CHECK(same(text, "16 colors"));

    // Bits 4-5 of 3DAh are 10b with a color display
    CHECK(olivetti_decode_status(0x20) && olivetti_decode_status(0xE9));
    CHECK(!olivetti_decode_status(0x00) && !olivetti_decode_status(0xF0) && !olivetti_decode_status(0x10));

    // Mode 40h: 640x400 in four banks at 0xB8000; mode 06h has two
    CHECK(olivetti_build_modes(modes) == OLIVETTI_MODE_LIMIT);
    CHECK(modes[1].id == 0x03 && modes[1].char_height == 16 && modes[1].device == VIDEO_DEVICE_OLIVETTI);
    CHECK(modes[3].id == 0x06 && video_line_banks(&modes[3]) == 2);
    CHECK(modes[4].id == 0x40 && modes[4].height == 400 && modes[4].pitch == 80 && modes[4].address == 0xB8000);
    CHECK(modes[4].flags == (VIDEO_FLAG_LINE_BANKS | VIDEO_FLAG_MONO) && video_line_banks(&modes[4]) == 4);
    CHECK(modes[4].cols == 80 && modes[4].rows == 25 && modes[4].char_height == 16);
}

static void test_colorplus_pgc_decode(void)
{
    struct video_mode modes[COLORPLUS_MODE_LIMIT];

    // The ColorPlus modes are BIOS mode 04h with the mode register
    CHECK(colorplus_build_modes(modes) == COLORPLUS_MODE_LIMIT);
    CHECK(modes[0].id == 0x1004 && modes[0].bpp == 4 && modes[0].width == 320 && modes[0].cols == 40);
    CHECK(modes[0].flags == (VIDEO_FLAG_LINE_BANKS | VIDEO_FLAG_TWO_PLANES) && modes[0].pitch == 80);
    CHECK(modes[1].id == 0x2004 && modes[1].bpp == 2 && modes[1].width == 640 && modes[1].cols == 80);
    CHECK(modes[1].device == VIDEO_DEVICE_CGA && modes[1].model == VIDEO_MODEL_PACKED);

    char text[16];

    video_format_colors(&modes[0], text);
    CHECK(same(text, "16 colors"));
    CHECK(video_color_value(0x0C, &modes[0]) == 0x0C && video_color_value(0x0C, &modes[1]) == 2);

    // 16 colors: red and green in the first plane, blue and intensity in
    // the second; 4 colors: one bit in each plane
    CHECK(colorplus_plane_bits(0x0C, 4, 0) == 2 && colorplus_plane_bits(0x0C, 4, 1) == 1);
    CHECK(colorplus_plane_bits(0x03, 4, 0) == 1 && colorplus_plane_bits(0x03, 4, 1) == 2);
    CHECK(colorplus_plane_bits(0x0F, 4, 0) == 3 && colorplus_plane_bits(0x0F, 4, 1) == 3);
    CHECK(colorplus_plane_bits(2, 2, 0) == 0 && colorplus_plane_bits(2, 2, 1) == 1);
    CHECK(colorplus_plane_bits(3, 2, 0) == 1 && colorplus_plane_bits(1, 2, 1) == 0);

    // PGC
    struct video_mode mode;
    uint8_t command[PGC_COMMAND_LIMIT];

    pgc_build_mode(&mode);
    CHECK(mode.device == VIDEO_DEVICE_PGC && mode.model == VIDEO_MODEL_COMMANDS);
    CHECK(mode.cols == 80 && mode.rows == 30 && mode.char_height == 16 && mode.bpp == 8);

    CHECK(pgc_encode_display(1, command) == 2 && command[0] == 0xD0 && command[1] == 1);
    CHECK(pgc_encode_clear(4, command) == 2 && command[0] == 0x0F && command[1] == 4);
    CHECK(pgc_encode_lut(6, 0xAA5500, command) == 5);
    CHECK(command[0] == 0xEE && command[1] == 6 && command[2] == 0x0A && command[3] == 0x05 && command[4] == 0);

    // IMAGEW: row 0 is at the bottom; a run, or 8 bytes as they are
    CHECK(pgc_encode_pixels(16, 0, 0xFF, 7, 1, command) == 9);
    CHECK(command[0] == 0xD9 && command[1] == 0xDF && command[2] == 0x01);
    CHECK(command[3] == 16 && command[4] == 0 && command[5] == 23 && command[6] == 0);
    CHECK(command[7] == 7 && command[8] == 7);
    CHECK(pgc_encode_pixels(0, 479, 0x00, 7, 1, command) == 9 && command[1] == 0 && command[8] == 1);
    CHECK(pgc_encode_pixels(632, 10, 0x81, 15, 0, command) == 16);
    CHECK(command[5] == 0x7F && command[6] == 0x02 && command[7] == 0x87);
    CHECK(command[8] == 15 && command[9] == 0 && command[14] == 0 && command[15] == 15);

    // IMAGEW of one run: 128 pixels of color 4 from x = 10 on row 5
    CHECK(pgc_encode_run(10, 5, PGC_RUN_LIMIT, 4, command) == 9);
    CHECK(command[0] == 0xD9 && command[1] == 0xDA && command[2] == 0x01);
    CHECK(command[3] == 10 && command[5] == 137 && command[7] == 127 && command[8] == 4);
}

static void test_video_clip(void)
{
    int32_t x = -5, y = 10, width = 20, height = 1000;

    CHECK(video_clip_rect(&x, &y, &width, &height, 640, 480));
    CHECK(x == 0 && y == 10 && width == 15 && height == 470);

    x = 630; y = 470; width = 100; height = 100;
    CHECK(video_clip_rect(&x, &y, &width, &height, 640, 480) && width == 10 && height == 10);

    x = 640; y = 0; width = 1; height = 1;
    CHECK(!video_clip_rect(&x, &y, &width, &height, 640, 480));
    x = -10; y = 0; width = 10; height = 1;
    CHECK(!video_clip_rect(&x, &y, &width, &height, 640, 480));
    x = 0; y = 0; width = 0; height = 5;
    CHECK(!video_clip_rect(&x, &y, &width, &height, 640, 480));
    x = 0x7FFFFFF0; y = 0; width = 0x7FFFFFFF; height = 1;
    CHECK(!video_clip_rect(&x, &y, &width, &height, 640, 480));

    // The colors that a mode shows apart
    struct video_mode mode = {0};

    mode.model = VIDEO_MODEL_PLANAR;
    mode.bpp = 4;
    CHECK(video_color_count(&mode) == 16);
    mode.flags = VIDEO_FLAG_MONO;
    CHECK(video_color_count(&mode) == 2);
    mode.flags = 0;
    mode.model = VIDEO_MODEL_PACKED;
    mode.bpp = 2;
    CHECK(video_color_count(&mode) == 4);
}

// The errors of the file calls that the programs get are the VFS result
// codes, and the flags of E93_SYS_FILE_OPEN those of fs/vfs_file.h
static void test_file_call_errors(void)
{
    static const struct
    {
        uint32_t call;
        uint8_t vfs;
    } errors[] = {
        { E93_FILE_ERROR_NOT_FOUND, VFS_ERROR_NOT_FOUND },
        { E93_FILE_ERROR_NOT_DIRECTORY, VFS_ERROR_NOT_DIRECTORY },
        { E93_FILE_ERROR_IS_DIRECTORY, VFS_ERROR_IS_DIRECTORY },
        { E93_FILE_ERROR_NOT_EMPTY, VFS_ERROR_NOT_EMPTY },
        { E93_FILE_ERROR_EXISTS, VFS_ERROR_EXISTS },
        { E93_FILE_ERROR_INVALID_NAME, VFS_ERROR_INVALID_NAME },
        { E93_FILE_ERROR_READ_ONLY, VFS_ERROR_READ_ONLY },
        { E93_FILE_ERROR_DISK_FULL, VFS_ERROR_DISK_FULL },
        { E93_FILE_ERROR_ROOT_FULL, VFS_ERROR_ROOT_FULL },
        { E93_FILE_ERROR_DIRECTORY_FULL, VFS_ERROR_DIRECTORY_FULL },
        { E93_FILE_ERROR_IO, VFS_ERROR_IO },
        { E93_FILE_ERROR_NO_MEDIUM, VFS_ERROR_NO_MEDIUM },
        { E93_FILE_ERROR_MEDIA_CHANGED, VFS_ERROR_MEDIA_CHANGED },
        { E93_FILE_ERROR_CORRUPT, VFS_ERROR_CORRUPT },
        { E93_FILE_ERROR_UNSUPPORTED, VFS_ERROR_UNSUPPORTED },
        { E93_FILE_ERROR_INVALID_DRIVE, VFS_ERROR_INVALID_DRIVE },
        { E93_FILE_ERROR_NO_FILE_SYSTEM, VFS_ERROR_NO_FILE_SYSTEM },
        { E93_FILE_ERROR_PATH_TOO_LONG, VFS_ERROR_PATH_TOO_LONG },
        { E93_FILE_ERROR_IS_ROOT, VFS_ERROR_IS_ROOT },
        { E93_FILE_ERROR_IS_CURRENT, VFS_ERROR_IS_CURRENT },
        { E93_FILE_ERROR_NO_DRIVE, VFS_ERROR_NO_DRIVE },
        { E93_FILE_ERROR_ACCESS_DENIED, VFS_ERROR_ACCESS_DENIED },
        { E93_FILE_ERROR_INTO_ITSELF, VFS_ERROR_INTO_ITSELF },
        { E93_FILE_ERROR_TOO_LARGE, VFS_ERROR_TOO_LARGE },
        { E93_FILE_ERROR_SAME_FILE, VFS_ERROR_SAME_FILE },
        { E93_FILE_ERROR_OTHER_DRIVE, VFS_ERROR_OTHER_DRIVE },
        { E93_FILE_ERROR_IN_USE, VFS_ERROR_IN_USE },
        { E93_FILE_ERROR_BAD_POSITION, VFS_ERROR_BAD_POSITION },
    };
    static const uint32_t handle_errors[] = { E93_FILE_ERROR_BAD_HANDLE, E93_FILE_ERROR_TOO_MANY_OPEN,
                                              E93_FILE_ERROR_WRONG_MODE, E93_FILE_ERROR_BUSY };

    for (uint32_t i = 0; i < sizeof(errors) / sizeof(errors[0]); i++)
    {
        CHECK(errors[i].call == (0xFFFFFF00u | errors[i].vfs));
        CHECK(errors[i].call >= E93_FILE_ERROR_BASE && errors[i].call != E93_SYS_ERROR);
    }

    // Every VFS error has its call error, and the errors of the handles
    // are none of them
    CHECK(sizeof(errors) / sizeof(errors[0]) == VFS_ERROR_BAD_POSITION - VFS_ERROR_NOT_FOUND + 1);

    for (uint32_t i = 0; i < sizeof(handle_errors) / sizeof(handle_errors[0]); i++)
    {
        CHECK(handle_errors[i] >= E93_FILE_ERROR_BASE && handle_errors[i] != E93_SYS_ERROR);
        CHECK((handle_errors[i] & 0xFF) > VFS_ERROR_BAD_POSITION);
    }

    CHECK(E93_OPEN_READ == VFS_FILE_READ && E93_OPEN_WRITE == VFS_FILE_WRITE && E93_OPEN_CREATE == VFS_FILE_CREATE &&
          E93_OPEN_TRUNCATE == VFS_FILE_TRUNCATE && E93_OPEN_NEW == VFS_FILE_NEW);
    CHECK(E93_NAME_SIZE == VFS_NAME_SIZE && E93_SHORT_NAME_SIZE == VFS_SHORT_NAME_SIZE);
    // The layout that the kernel and the programs share
    CHECK(sizeof(struct e93_dir_entry) == 828);
    CHECK(offsetof(struct e93_dir_entry, size_low) == 808 && offsetof(struct e93_dir_entry, attributes) == 816 &&
          offsetof(struct e93_dir_entry, year) == 818 && offsetof(struct e93_dir_entry, second) == 824);
}

// Takes the lines of the text as the shell does, from a chunk of at most
// chunk_size bytes at each line's start, and writes them to out, one
// "[line]" each, "!" for a line that was too long
static void batch_lines(const char * text, uint32_t size, uint32_t chunk_size, char * out)
{
    uint32_t offset = 0;
    uint8_t skipping = 0;
    char line[BATCH_LINE_SIZE];

    out[0] = '\0';

    for (int guard = 0; guard < 100; guard++)
    {
        uint32_t count = (size - offset < chunk_size) ? size - offset : chunk_size;
        uint32_t used = 0;
        uint8_t result = batch_next_line(text + offset, count, offset + count == size, &skipping, line, &used);

        offset += used;

        if (result == BATCH_LINE_END)
        {
            return;
        }

        if (result == BATCH_LINE_OK)
        {
            strcat(out, "[");
            strcat(out, line);
            strcat(out, "]");
        }
        else if (result == BATCH_LINE_TOO_LONG)
        {
            strcat(out, "!");
        }
    }

    strcat(out, "?");
}

static void test_batch_lines(void)
{
    static char out[4096];
    static char text[2048];

    // LF, CR LF, CR, and the last line without an end
    batch_lines("A\nB\r\nC\rD", 9, 1024, out);
    CHECK(same(out, "[A][B][C][D]"));

    // Empty lines are lines too; nothing after the last end
    batch_lines("\n\r\nX\n", 5, 1024, out);
    CHECK(same(out, "[][][X]"));

    batch_lines("", 0, 1024, out);
    CHECK(same(out, ""));

    // Ctrl+Z ends the file, also in the middle of a line
    batch_lines("A\r\nB\x1A\r\nC\r\n", 10, 1024, out);
    CHECK(same(out, "[A][B]"));

    batch_lines("\x1A" "A\n", 3, 1024, out);
    CHECK(same(out, ""));

    // A line of 511 characters fits, one of 512 is too long and is skipped
    for (int i = 0; i < 511; i++)
    {
        text[i] = 'x';
    }

    text[511] = '\n';
    text[512] = 'Y';
    text[513] = '\n';
    batch_lines(text, 514, 1024, out);
    CHECK(strlen(out) == 511 + 2 + 3 && out[512] == ']' && same(out + 513, "[Y]"));

    for (int i = 0; i < 1500; i++)
    {
        text[i] = 'x';
    }

    // Longer than a chunk: skipped in parts, and the next line is read
    text[1500] = '\r';
    text[1501] = '\n';
    text[1502] = 'Z';
    batch_lines(text, 1503, 1024, out);
    CHECK(same(out, "![Z]"));

    // Too long at the end of the file, without an end
    batch_lines(text, 1500, 1024, out);
    CHECK(same(out, "!"));

    batch_lines(text, 512, 1024, out);
    CHECK(same(out, "!"));

    // The smallest chunk that the lines need
    batch_lines("AB\r\nCD\nE", 8, BATCH_LINE_SIZE + 1, out);
    CHECK(same(out, "[AB][CD][E]"));
}

static void test_batch_classify(void)
{
    char line[64];
    uint8_t no_echo = 9;
    char * text = NULL;

    line[0] = '\0';
    strcat(line, "  \t ");
    CHECK(batch_classify(line, &no_echo, &text) == BATCH_KIND_EMPTY && !no_echo);

    line[0] = '\0';
    strcat(line, " @ ");
    CHECK(batch_classify(line, &no_echo, &text) == BATCH_KIND_EMPTY && no_echo);

    line[0] = '\0';
    strcat(line, "  @echo off");
    CHECK(batch_classify(line, &no_echo, &text) == BATCH_KIND_COMMAND && no_echo && same(text, "echo off"));

    line[0] = '\0';
    strcat(line, "dir a:");
    CHECK(batch_classify(line, &no_echo, &text) == BATCH_KIND_COMMAND && !no_echo && same(text, "dir a:"));

    line[0] = '\0';
    strcat(line, " :Loop here");
    CHECK(batch_classify(line, &no_echo, &text) == BATCH_KIND_LABEL && same(text, "Loop here"));

    line[0] = '\0';
    strcat(line, ":: a comment");
    CHECK(batch_classify(line, &no_echo, &text) == BATCH_KIND_LABEL && same(text, ": a comment"));

    line[0] = '\0';
    strcat(line, "rem A comment");
    CHECK(batch_classify(line, &no_echo, &text) == BATCH_KIND_REMARK && !no_echo);

    line[0] = '\0';
    strcat(line, "@REM");
    CHECK(batch_classify(line, &no_echo, &text) == BATCH_KIND_REMARK && no_echo);

    // REMOVE is no REM
    line[0] = '\0';
    strcat(line, "REMOVE x");
    CHECK(batch_classify(line, &no_echo, &text) == BATCH_KIND_COMMAND);

    CHECK(batch_label_matches("loop", "LOOP"));
    CHECK(batch_label_matches(" End of it", ":end"));
    CHECK(batch_label_matches("END", "End now"));
    CHECK(!batch_label_matches("ENDING", "END"));
    CHECK(!batch_label_matches("END", "ENDING"));
    CHECK(!batch_label_matches("", ":"));
    CHECK(!batch_label_matches("X", ""));
}

static void test_batch_expand(void)
{
    char environment[128];
    char out[32];
    const char * arguments[BATCH_ARGUMENTS] = { "TEST.BAT", "one", "\"two words\"" };

    batch_env_init(environment);
    CHECK(batch_env_set(environment, sizeof(environment), "name", "E93") == BATCH_ENV_OK);

    CHECK(batch_expand("Hi %NAME%, %Name%!", out, sizeof(out), environment, arguments) && same(out, "Hi E93, E93!"));
    CHECK(batch_expand("%0 %1 %2.%3.", out, sizeof(out), environment, arguments) &&
          same(out, "TEST.BAT one \"two words\".."));
    CHECK(batch_expand("100%% %MISSING%x", out, sizeof(out), environment, arguments) && same(out, "100% x"));
    // A lone % stays
    CHECK(batch_expand("50% off", out, sizeof(out), environment, arguments) && same(out, "50% off"));
    CHECK(batch_expand("%", out, sizeof(out), environment, arguments) && same(out, "%"));
    CHECK(batch_expand("", out, sizeof(out), environment, arguments) && same(out, ""));

    // 31 characters and the NUL fit; 32 do not, also from a variable
    CHECK(batch_expand("abcdefghijklmnopqrstuvwxyz01234", out, sizeof(out), environment, arguments));
    CHECK(!batch_expand("abcdefghijklmnopqrstuvwxyz012345", out, sizeof(out), environment, arguments));
    CHECK(batch_expand("abcdefghijklmnopqrstuvwxyz0%NAME%", out, sizeof(out), environment, arguments) &&
          same(out, "abcdefghijklmnopqrstuvwxyz0E93"));
    CHECK(!batch_expand("abcdefghijklmnopqrstuvwxyz012%NAME%", out, sizeof(out), environment, arguments));
    CHECK(!batch_expand("x", out, 1, environment, arguments));
}

static void test_batch_environment(void)
{
    char environment[24];
    uint32_t position = 0;

    batch_env_init(environment);
    CHECK(batch_env_next(environment, &position) == NULL);
    CHECK(batch_env_get(environment, "A") == NULL);

    CHECK(batch_env_set(environment, sizeof(environment), "path", "C:\\") == BATCH_ENV_OK);
    CHECK(batch_env_set(environment, sizeof(environment), "a", "1") == BATCH_ENV_OK);
    CHECK(same(batch_env_get(environment, "PATH"), "C:\\") && same(batch_env_get(environment, "A"), "1"));

    position = 0;
    CHECK(same(batch_env_next(environment, &position), "PATH=C:\\"));
    CHECK(same(batch_env_next(environment, &position), "A=1"));
    CHECK(batch_env_next(environment, &position) == NULL);

    // A new value goes to the end
    CHECK(batch_env_set(environment, sizeof(environment), "Path", "D:") == BATCH_ENV_OK);
    position = 0;
    CHECK(same(batch_env_next(environment, &position), "A=1"));
    CHECK(same(batch_env_next(environment, &position), "PATH=D:"));

    // "A=1\0PATH=D:\0" is 12 bytes, and the block's NUL makes 13 of 24:
    // "LONG=123456\0" (12) does not fit, "LONG=12345\0" (11) does
    CHECK(batch_env_set(environment, sizeof(environment), "LONG", "123456") == BATCH_ENV_FULL);
    CHECK(batch_env_get(environment, "LONG") == NULL && same(batch_env_get(environment, "A"), "1"));
    CHECK(batch_env_set(environment, sizeof(environment), "LONG", "12345") == BATCH_ENV_OK);
    // Replacing a value counts the space of the old one
    CHECK(batch_env_set(environment, sizeof(environment), "LONG", "abcde") == BATCH_ENV_OK);
    CHECK(batch_env_set(environment, sizeof(environment), "LONG", "abcdef") == BATCH_ENV_FULL);
    CHECK(same(batch_env_get(environment, "long"), "abcde"));

    // An empty value removes the name
    CHECK(batch_env_set(environment, sizeof(environment), "a", "") == BATCH_ENV_OK);
    CHECK(batch_env_get(environment, "A") == NULL);
    CHECK(batch_env_set(environment, sizeof(environment), "NOTSET", "") == BATCH_ENV_OK);
    position = 0;
    CHECK(same(batch_env_next(environment, &position), "PATH=D:"));
    CHECK(same(batch_env_next(environment, &position), "LONG=abcde"));
    CHECK(batch_env_next(environment, &position) == NULL);

    CHECK(batch_env_set(environment, sizeof(environment), "", "x") == BATCH_ENV_BAD_NAME);
    CHECK(batch_env_set(environment, sizeof(environment), "A B", "x") == BATCH_ENV_BAD_NAME);

    char arguments[32];
    char * name = NULL;
    char * value = NULL;

    arguments[0] = '\0';
    strcat(arguments, " Name = a value ");
    CHECK(batch_parse_set(arguments, &name, &value) && same(name, "Name") && same(value, " a value "));
    arguments[0] = '\0';
    strcat(arguments, "X=");
    CHECK(batch_parse_set(arguments, &name, &value) && same(name, "X") && same(value, ""));
    arguments[0] = '\0';
    strcat(arguments, "path  ");
    CHECK(!batch_parse_set(arguments, &name, &value) && same(name, "path"));
}

static uint8_t batch_test_exists(const char * path)
{
    return same(path, "A:\\HERE.TXT") || same(path, "two words");
}

// batch_parse_if() of the text, which is copied first
static uint8_t batch_if(const char * text, int32_t exit_code, char ** command)
{
    static char arguments[128];

    arguments[0] = '\0';
    strcat(arguments, (char *) text);
    *command = NULL;
    return batch_parse_if(arguments, exit_code, &batch_test_exists, command);
}

static void test_batch_if(void)
{
    char * command = NULL;

    CHECK(batch_if("EXIST A:\\HERE.TXT echo yes", 0, &command) == BATCH_IF_TRUE && same(command, "echo yes"));
    CHECK(batch_if("exist A:\\NOT.TXT echo yes", 0, &command) == BATCH_IF_FALSE && same(command, "echo yes"));
    CHECK(batch_if("not  exist A:\\NOT.TXT  goto x", 0, &command) == BATCH_IF_TRUE && same(command, "goto x"));
    CHECK(batch_if("EXIST \"two words\" REM", 0, &command) == BATCH_IF_TRUE && same(command, "REM"));
    CHECK(batch_if("EXIST A:\\HERE.TXT", 0, &command) == BATCH_IF_ERROR);
    CHECK(batch_if("EXIST \"two words echo", 0, &command) == BATCH_IF_ERROR);

    CHECK(batch_if("ERRORLEVEL 7 echo 7", 7, &command) == BATCH_IF_TRUE && same(command, "echo 7"));
    CHECK(batch_if("ERRORLEVEL 7 echo 7", 8, &command) == BATCH_IF_TRUE);
    CHECK(batch_if("ERRORLEVEL 7 echo 7", 6, &command) == BATCH_IF_FALSE);
    CHECK(batch_if("NOT ERRORLEVEL 1 echo ok", 0, &command) == BATCH_IF_TRUE);
    CHECK(batch_if("errorlevel 0 echo any", 0, &command) == BATCH_IF_TRUE);
    // An exit code below 0 is more than any level
    CHECK(batch_if("ERRORLEVEL 255 echo bad", -1, &command) == BATCH_IF_TRUE);
    CHECK(batch_if("ERRORLEVEL x echo", 0, &command) == BATCH_IF_ERROR);
    CHECK(batch_if("ERRORLEVEL 7", 0, &command) == BATCH_IF_ERROR);
    CHECK(batch_if("ERRORLEVEL 99999999999 echo", 0, &command) == BATCH_IF_ERROR);

    CHECK(batch_if("abc==abc echo same", 0, &command) == BATCH_IF_TRUE && same(command, "echo same"));
    CHECK(batch_if("abc==ABC echo same", 0, &command) == BATCH_IF_FALSE);
    CHECK(batch_if("\"\"==\"\" goto none", 0, &command) == BATCH_IF_TRUE && same(command, "goto none"));
    CHECK(batch_if("\"a b\" == \"a b\" echo x", 0, &command) == BATCH_IF_TRUE && same(command, "echo x"));
    CHECK(batch_if("NOT \"%1\"==\"\" shift", 0, &command) == BATCH_IF_TRUE && same(command, "shift"));
    CHECK(batch_if("a==b", 0, &command) == BATCH_IF_ERROR);
    CHECK(batch_if("a= =b echo", 0, &command) == BATCH_IF_ERROR);
    CHECK(batch_if("==b echo", 0, &command) == BATCH_IF_ERROR);
    CHECK(batch_if("", 0, &command) == BATCH_IF_ERROR);
    CHECK(batch_if("NOT", 0, &command) == BATCH_IF_ERROR);
}

// Feeds the bytes to a PS/2 or serial decoder; returns the number of
// packets, the last of which is in packet
static int mouse_bytes(struct mouse_decoder * decoder, int serial, const uint8_t * bytes, int count,
                       struct mouse_packet * packet)
{
    int packets = 0;

    for (int i = 0; i < count; i++)
    {
        packets += serial ? mouse_serial_byte(decoder, bytes[i], packet) : mouse_ps2_byte(decoder, bytes[i], packet);
    }

    return packets;
}

static void test_mouse_ps2(void)
{
    struct mouse_decoder decoder;
    struct mouse_packet packet;

    CHECK(MOUSE_BUTTON_LEFT == E93_MOUSE_LEFT && MOUSE_BUTTON_RIGHT == E93_MOUSE_RIGHT &&
          MOUSE_BUTTON_MIDDLE == E93_MOUSE_MIDDLE);

    mouse_decoder_reset(&decoder);
    // Right 5, up 3 (the mouse counts Y upward), the left button
    const uint8_t right_up[] = {0x09, 5, 3};
    CHECK(mouse_bytes(&decoder, 0, right_up, 3, &packet) == 1);
    CHECK(packet.dx == 5 && packet.dy == -3 && packet.buttons == MOUSE_BUTTON_LEFT);
    // Left 2 and down 256 with the sign bits, the right and middle buttons
    const uint8_t left_down[] = {0x3E, 0xFE, 0x00};
    CHECK(mouse_bytes(&decoder, 0, left_down, 3, &packet) == 1);
    CHECK(packet.dx == -2 && packet.dy == 256 && packet.buttons == (MOUSE_BUTTON_RIGHT | MOUSE_BUTTON_MIDDLE));
    // -255 to the left
    const uint8_t far_left[] = {0x18, 0x01, 0x00};
    CHECK(mouse_bytes(&decoder, 0, far_left, 3, &packet) == 1 && packet.dx == -255 && packet.dy == 0);
    // An overflow keeps the buttons and drops the movement
    const uint8_t overflow[] = {0x49, 0x7F, 0x10};
    CHECK(mouse_bytes(&decoder, 0, overflow, 3, &packet) == 1);
    CHECK(packet.dx == 0 && packet.dy == 0 && packet.buttons == MOUSE_BUTTON_LEFT);
    // A first byte without bit 3 is dropped until a packet starts again
    const uint8_t lost[] = {0x05, 0x00, 0x08, 1, 1};
    CHECK(mouse_bytes(&decoder, 0, lost, 5, &packet) == 1 && packet.dx == 1 && packet.dy == -1);
    // Two packets one after another
    const uint8_t two[] = {0x08, 1, 0, 0x08, 0, 2};
    CHECK(mouse_bytes(&decoder, 0, two, 6, &packet) == 2 && packet.dx == 0 && packet.dy == -2);
    // Not complete
    const uint8_t part[] = {0x08, 7};
    CHECK(mouse_bytes(&decoder, 0, part, 2, &packet) == 0);
    mouse_decoder_reset(&decoder);
    CHECK(mouse_bytes(&decoder, 0, right_up, 3, &packet) == 1 && packet.dx == 5);
}

static void test_mouse_serial(void)
{
    struct mouse_decoder decoder;
    struct mouse_packet packet;

    mouse_decoder_reset(&decoder);
    // Right 3, down 2, the left button
    const uint8_t right_down[] = {0x60, 0x03, 0x02};
    CHECK(mouse_bytes(&decoder, 1, right_down, 3, &packet) == 1);
    CHECK(packet.dx == 3 && packet.dy == 2 && packet.buttons == MOUSE_BUTTON_LEFT);
    // -1 and -128 from the top bits in the first byte, the right button
    const uint8_t left_up[] = {0x5B, 0x3F, 0x00};
    CHECK(mouse_bytes(&decoder, 1, left_up, 3, &packet) == 1);
    CHECK(packet.dx == -1 && packet.dy == -128 && packet.buttons == MOUSE_BUTTON_RIGHT);
    // Bytes before a first one are dropped, and a first byte starts again
    const uint8_t resync[] = {0x01, 0x02, 0x40, 0x05, 0x40, 0x01, 0x01};
    CHECK(mouse_bytes(&decoder, 1, resync, 7, &packet) == 1);
    CHECK(packet.dx == 1 && packet.dy == 1 && packet.buttons == 0);
}

static void test_mouse_apply(void)
{
    struct mouse_position position = {10, 10, 0};
    struct mouse_packet packet = {5, -3, MOUSE_BUTTON_LEFT};

    CHECK(mouse_apply(&position, &packet, 640, 480) == 1);
    CHECK(position.x == 15 && position.y == 7 && position.buttons == MOUSE_BUTTON_LEFT);
    // No change
    packet.dx = 0;
    packet.dy = 0;
    CHECK(mouse_apply(&position, &packet, 640, 480) == 0);
    // Kept on the screen
    packet.dx = -100;
    packet.dy = 1000;
    CHECK(mouse_apply(&position, &packet, 640, 480) == 1 && position.x == 0 && position.y == 479);
    packet.dx = 2000;
    CHECK(mouse_apply(&position, &packet, 640, 480) == 1 && position.x == 639 && position.y == 479);
    // Without an area, at 0, 0
    CHECK(mouse_apply(&position, &packet, 0, 0) == 1 && position.x == 0 && position.y == 0);
}

static uint8_t canvas_pixels[CANVAS_BYTES];

// The number of pixels of the color in the rectangle
static int canvas_count(const struct canvas * canvas, int x, int y, int width, int height, uint8_t color)
{
    int count = 0;

    for (int row = y; row < y + height; row++)
    {
        for (int column = x; column < x + width; column++)
        {
            count += canvas_get(canvas, column, row) == color;
        }
    }

    return count;
}

static void test_canvas_drawing(void)
{
    struct canvas canvas;
    struct canvas_rect rect;

    canvas_init(&canvas, canvas_pixels, 100, 50);
    CHECK(canvas.width == 100 && canvas.height == 50 && canvas.stride == 50);
    CHECK(canvas_take_changes(&canvas, &rect) && rect.x == 0 && rect.y == 0 && rect.width == 100 && rect.height == 50);
    CHECK(!canvas_take_changes(&canvas, &rect));

    // Two pixels a byte, the left one high
    canvas_point(&canvas, 2, 0, 0x0C);
    canvas_point(&canvas, 3, 0, 0x05);
    CHECK(canvas_pixels[1] == 0xC5 && canvas_get(&canvas, 2, 0) == 0x0C && canvas_get(&canvas, 3, 0) == 0x05);
    CHECK(canvas_get(&canvas, -1, 0) == 0 && canvas_get(&canvas, 100, 0) == 0);
    CHECK(canvas_take_changes(&canvas, &rect) && rect.x == 2 && rect.y == 0 && rect.width == 2 && rect.height == 1);

    // A line has both of its ends, and one pixel a column when flat
    canvas_line(&canvas, 10, 10, 30, 15, 9);
    CHECK(canvas_get(&canvas, 10, 10) == 9 && canvas_get(&canvas, 30, 15) == 9);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 9) == 21);
    CHECK(canvas_take_changes(&canvas, &rect) && rect.x == 10 && rect.y == 10 && rect.width == 21 &&
          rect.height == 6);
    // Backward and steep
    canvas_line(&canvas, 40, 30, 38, 20, 3);
    CHECK(canvas_get(&canvas, 40, 30) == 3 && canvas_get(&canvas, 38, 20) == 3);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 3) == 11);
    // A point
    canvas_line(&canvas, 50, 5, 50, 5, 4);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 4) == 1);

    // The clip
    canvas_init(&canvas, canvas_pixels, 100, 50);
    canvas_set_clip(&canvas, 10, 10, 20, 20);
    canvas_line(&canvas, 0, 15, 99, 15, 2);
    CHECK(canvas_count(&canvas, 0, 15, 100, 1, 2) == 20 && canvas_get(&canvas, 10, 15) == 2 &&
          canvas_get(&canvas, 29, 15) == 2 && canvas_get(&canvas, 30, 15) == 0);
    canvas_set_clip(&canvas, -5, -5, 500, 500);
    CHECK(canvas.clip.x == 0 && canvas.clip.y == 0 && canvas.clip.width == 100 && canvas.clip.height == 50);

    // A rectangle outline from any two corners
    canvas_init(&canvas, canvas_pixels, 100, 50);
    canvas_rect(&canvas, 30, 20, 10, 5, 7);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 7) == 2 * 21 + 2 * 14);
    CHECK(canvas_get(&canvas, 10, 5) == 7 && canvas_get(&canvas, 30, 20) == 7 && canvas_get(&canvas, 20, 12) == 0);

    // A circle: its four extreme points, symmetric, nothing at the center
    canvas_init(&canvas, canvas_pixels, 100, 50);
    canvas_circle(&canvas, 50, 25, 10, 1);
    CHECK(canvas_get(&canvas, 60, 25) == 1 && canvas_get(&canvas, 40, 25) == 1 && canvas_get(&canvas, 50, 15) == 1 &&
          canvas_get(&canvas, 50, 35) == 1 && canvas_get(&canvas, 50, 25) == 0);
    int symmetric = 1;
    for (int y = 14; y <= 36; y++)
    {
        for (int x = 39; x <= 61; x++)
        {
            symmetric &= canvas_get(&canvas, x, y) == canvas_get(&canvas, 100 - x, y) &&
                         canvas_get(&canvas, x, y) == canvas_get(&canvas, x, 50 - y);
        }
    }
    CHECK(symmetric);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 1) > 50 && canvas_count(&canvas, 0, 0, 100, 50, 1) < 70);

    CHECK(canvas_distance(0, 0, 3, 4) == 5 && canvas_distance(5, 5, 5, 5) == 0 && canvas_distance(0, 0, 1, 1) == 1 &&
          canvas_distance(639, 479, 0, 0) == 798);

    // A larger canvas is cut to 640x480
    canvas_init(&canvas, canvas_pixels, 800, 600);
    CHECK(canvas.width == CANVAS_MAX_WIDTH && canvas.height == CANVAS_MAX_HEIGHT && canvas.stride == 320);
}

static void test_canvas_fill(void)
{
    struct canvas canvas;
    struct canvas_point stack[64];

    // Inside a rectangle only
    canvas_init(&canvas, canvas_pixels, 100, 50);
    canvas_rect(&canvas, 10, 10, 40, 30, 15);
    CHECK(canvas_flood_fill(&canvas, 20, 20, 4, stack, 64) == 1);
    CHECK(canvas_count(&canvas, 11, 11, 29, 19, 4) == 29 * 19);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 4) == 29 * 19);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 15) == 2 * 31 + 2 * 19);
    // The same color again changes nothing
    CHECK(canvas_flood_fill(&canvas, 20, 20, 4, stack, 64) == 1);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 4) == 29 * 19);

    // Outside it, up to the edges of the canvas, around a U shape
    canvas_line(&canvas, 60, 5, 60, 45, 2);
    canvas_line(&canvas, 60, 45, 80, 45, 2);
    canvas_line(&canvas, 80, 45, 80, 5, 2);
    CHECK(canvas_flood_fill(&canvas, 0, 0, 1, stack, 64) == 1);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 0) == 0);
    CHECK(canvas_get(&canvas, 99, 49) == 1 && canvas_get(&canvas, 70, 10) == 1 && canvas_get(&canvas, 70, 46) == 1);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 4) == 29 * 19);

    // Not past the clip
    canvas_init(&canvas, canvas_pixels, 100, 50);
    canvas_set_clip(&canvas, 0, 10, 100, 30);
    CHECK(canvas_flood_fill(&canvas, 50, 20, 6, stack, 64) == 1);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 6) == 100 * 30 && canvas_get(&canvas, 50, 9) == 0 &&
          canvas_get(&canvas, 50, 40) == 0);
    // A point outside the clip fills nothing
    CHECK(canvas_flood_fill(&canvas, 50, 5, 3, stack, 64) == 1 && canvas_count(&canvas, 0, 0, 100, 50, 3) == 0);

    // A comb has more teeth than the stack has room for: 0 is returned,
    // and only the old color is changed
    canvas_init(&canvas, canvas_pixels, 100, 50);
    for (int x = 1; x < 100; x += 2)
    {
        canvas_line(&canvas, x, 1, x, 49, 5);
    }
    CHECK(canvas_flood_fill(&canvas, 0, 0, 8, stack, 4) == 0);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 5) == 50 * 49);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 0) > 0);
    // With room for the teeth, all of it
    canvas_init(&canvas, canvas_pixels, 100, 50);
    for (int x = 1; x < 100; x += 2)
    {
        canvas_line(&canvas, x, 1, x, 49, 5);
    }
    CHECK(canvas_flood_fill(&canvas, 0, 0, 8, stack, 64) == 1);
    CHECK(canvas_count(&canvas, 0, 0, 100, 50, 0) == 0 && canvas_count(&canvas, 0, 0, 100, 50, 8) == 100 * 50 - 50 * 49);
}

static void test_canvas_bmp(void)
{
    struct canvas canvas;
    uint8_t header[CANVAS_BMP_HEADER_SIZE];
    uint8_t row[8];

    CHECK(canvas_bmp_row_size(1) == 4 && canvas_bmp_row_size(8) == 4 && canvas_bmp_row_size(9) == 8 &&
          canvas_bmp_row_size(640) == 320);

    CHECK(canvas_bmp_header(header, 9, 3) == 118 + 24);
    CHECK(header[0] == 'B' && header[1] == 'M' && header[2] == 142 && header[3] == 0);
    CHECK(header[10] == 118 && header[14] == 40 && header[18] == 9 && header[22] == 3 && header[26] == 1 &&
          header[28] == 4 && header[30] == 0 && header[34] == 24 && header[46] == 16);
    // The palette: blue, green, red, 0
    CHECK(header[54] == 0 && header[55] == 0 && header[56] == 0 && header[57] == 0);
    CHECK(header[54 + 4 * 1] == 0xAA && header[54 + 4 * 1 + 1] == 0 && header[54 + 4 * 1 + 2] == 0);
    CHECK(header[54 + 4 * 6] == 0 && header[54 + 4 * 6 + 1] == 0x55 && header[54 + 4 * 6 + 2] == 0xAA);
    CHECK(header[54 + 4 * 12] == 0x55 && header[54 + 4 * 12 + 1] == 0x55 && header[54 + 4 * 12 + 2] == 0xFF);
    CHECK(header[54 + 4 * 15] == 0xFF && header[54 + 4 * 15 + 1] == 0xFF && header[54 + 4 * 15 + 2] == 0xFF);

    // The rows from the bottom up, the left pixel high, padded with zeros
    canvas_init(&canvas, canvas_pixels, 20, 10);
    struct canvas_rect area = {1, 2, 9, 3};
    canvas_point(&canvas, 1, 4, 0x0A);
    canvas_point(&canvas, 2, 4, 0x0B);
    canvas_point(&canvas, 9, 4, 0x0C);
    canvas_point(&canvas, 1, 2, 0x0F);
    canvas_bmp_row(&canvas, &area, 0, row);
    CHECK(row[0] == 0xAB && row[1] == 0 && row[4] == 0xC0 && row[5] == 0 && row[6] == 0 && row[7] == 0);
    canvas_bmp_row(&canvas, &area, 2, row);
    CHECK(row[0] == 0xF0 && row[4] == 0);
}

int main(void)
{
    test_app_elf();
    test_int_to_ascii();
    test_shell_history();
    test_line_edit();
    test_hex_to_ascii();
    test_reverse();
    test_append_and_backspace();
    test_strcat();
    test_strcmp();
    test_strstr();
    test_atoi();
    test_str_to_upper();
    test_memory_copy();
    test_kmalloc();
    test_kmalloc_limit();
    test_memory_map_read();
    test_memory_map_fixes();
    test_memory_map_malformed();
    test_memory_map_from_sizes();
    test_memory_heap_limit();
    test_memory_usage();
    test_memory_format();
    test_path_resolve();
    test_utf8_decode();
    test_switches_parse();
    test_cpu_decode_signature();
    test_cpu_vendor();
    test_cpu_hypervisor_name();
    test_cpu_model_name();
    test_cpu_brand_string();
    test_cpu_feature_name();
    test_cpu_caches();
    test_cpu_speed();
    test_isa_format();
    test_isa_ranges();
    test_isa_decode();
    test_isa_dma();
    test_sb16_mixer();
    test_sb16_transfers();
    test_sb16_tone();
    test_floppy_types();
    test_floppy_chs();
    test_floppy_split();
    test_floppy_status();
    test_floppy_bpb();
    test_floppy_specify();
    test_isapnp_lfsr();
    test_isapnp_decode_id();
    test_isapnp_parse();
    test_isapnp_read_ports();
    test_isapnp_scan_no_cards();
    test_isapnp_scan_one_card();
    test_isapnp_scan_cards();
    test_isapnp_scan_problems();
    test_isapnp_activate();
    test_pci_bars();
    test_pci_rom();
    test_pci_windows();
    test_pci_names();
    test_pci_capability_walk();
    test_pci_capability_details();
    test_ata_strings_and_numbers();
    test_ata_wrap();
    test_ata_old_chs_disk();
    test_ata_lba28_disk();
    test_ata_lba48_disk();
    test_ata_sector_sizes();
    test_ata_ssd();
    test_ata_atapi();
    test_ata_compact_flash();
    test_ata_bad_data();
    test_video_list();
    test_video_format();
    test_video_colors();
    test_vbe_controller();
    test_vbe_decode_mode();
    test_vbe_insert_mode();
    test_ibm8514_decode();
    test_xga_decode();
    test_legacy_video_decode();
    test_mcga_decode();
    test_hercules_olivetti_decode();
    test_colorplus_pgc_decode();
    test_video_clip();
    test_acpi_rsdp();
    test_acpi_tables();
    test_acpi_fadt();
    test_acpi_s5();
    test_file_call_errors();
    test_batch_lines();
    test_batch_classify();
    test_batch_expand();
    test_batch_environment();
    test_batch_if();
    test_uart_type_and_divisor();
    test_uart_console_parameter();
    test_uart_line_and_ansi();
    test_uart_input();
    test_mouse_ps2();
    test_mouse_serial();
    test_mouse_apply();
    test_canvas_drawing();
    test_canvas_fill();
    test_canvas_bmp();

    printf("%d checks, %d failures\n", checks, failures);

    return failures == 0 ? 0 : 1;
}
