/* DESCRIPTION: E93 C Library Memory Map Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef MEMORY_MAP_H
#define MEMORY_MAP_H

#include <stdint.h>

// The pure part of the memory detection: it reads the memory map that the
// boot loader gives, checks it, and counts the memory in it. It does not
// touch the hardware, so the host unit tests can give it made-up maps.

// The types of the ranges of the BIOS memory map (INT 15h, AX=E820h), as
// the ACPI specification numbers them. Only MEMORY_TYPE_AVAILABLE is RAM
// that E93 may use; other numbers are kept as they are and not used.
#define MEMORY_TYPE_AVAILABLE   1
#define MEMORY_TYPE_RESERVED    2
#define MEMORY_TYPE_ACPI        3   // ACPI tables; RAM after the OS has read them
#define MEMORY_TYPE_ACPI_NVS    4   // Kept by the firmware across sleep states
#define MEMORY_TYPE_BAD         5   // Memory with errors
#define MEMORY_TYPE_DISABLED    6
#define MEMORY_TYPE_PERSISTENT  7

// Where the map came from
#define MEMORY_SOURCE_NONE      0   // No memory information
#define MEMORY_SOURCE_BIOS_MAP  1   // The BIOS memory map (Multiboot mmap_*)
#define MEMORY_SOURCE_SIZES     2   // Only the sizes (Multiboot mem_lower and mem_upper)

// What was wrong in the BIOS map; memory_map_read() fixes or leaves out
// these entries. One bit for each kind of problem.
#define MEMORY_PROBLEM_BAD_SIZE      0x01   // An entry size below 20 bytes: the rest was not read
#define MEMORY_PROBLEM_CUT_ENTRY     0x02   // The last entry goes past the end of the map
#define MEMORY_PROBLEM_TOO_MANY      0x04   // More than MEMORY_MAP_MAX_ENTRIES entries
#define MEMORY_PROBLEM_EMPTY         0x08   // Entries of 0 bytes
#define MEMORY_PROBLEM_WRAPS         0x10   // Entries past the end of the 64-bit address space
#define MEMORY_PROBLEM_UNSORTED      0x20   // Entries out of order: they were sorted
#define MEMORY_PROBLEM_OVERLAP       0x40   // Overlapping entries: the type that is not RAM wins
#define MEMORY_PROBLEM_NO_RAM        0x80   // No available RAM in the map: the sizes were used
#define MEMORY_PROBLEM_LOWER_SIZE    0x100  // mem_lower above 640 KB: it was cut to 640 KB

// The entries read from the BIOS map, and the ranges kept after the
// overlapping entries are split (each entry adds at most two boundaries)
#define MEMORY_MAP_MAX_ENTRIES  32
#define MEMORY_MAP_MAX_RANGES   (2 * MEMORY_MAP_MAX_ENTRIES)

// The smallest entry of the BIOS map: a 64-bit base, a 64-bit length and
// a 32-bit type. Each entry has a 32-bit size before it, which does not
// count itself.
#define MEMORY_MAP_ENTRY_SIZE   20

#define MEMORY_1_MB  0x100000ULL
#define MEMORY_4_GB  0x100000000ULL

// A range of the memory map: length bytes from base, of the type
struct memory_range
{
    uint64_t base;
    uint64_t length;
    uint32_t type;
};

// A memory map: sorted, without overlaps or empty ranges, and with the
// ranges next to each other of the same type joined
struct memory_map
{
    uint8_t source;         // MEMORY_SOURCE_
    uint32_t problems;      // MEMORY_PROBLEM_ bits
    uint32_t entry_count;   // The entries read from the BIOS map, empty ones too
    uint32_t count;
    struct memory_range ranges[MEMORY_MAP_MAX_RANGES];
};

// Makes the map from the BIOS memory map of the Multiboot information:
// length bytes at buffer, entries of a 32-bit size and the entry. Empty,
// cut and malformed entries are left out, and the rest is sorted and
// its overlaps removed; map->problems tells what was found. Gives a map
// with count 0 when there is no entry to keep.
void memory_map_read(struct memory_map * map, const uint8_t * buffer, uint32_t length);

// Makes the map from the sizes of the memory below 1 MB (at most 640 KB)
// and from 1 MB up, in KB, for boot loaders and BIOSes without a map
void memory_map_from_sizes(struct memory_map * map, uint32_t lower_kb, uint32_t upper_kb);

// Returns the end of the range (base + length; ranges end before 2^64)
uint64_t memory_range_end(struct memory_range * range);

// Returns the bytes of available RAM of the map from start up to end
uint64_t memory_map_available(struct memory_map * map, uint64_t start, uint64_t end);

// Returns the index of the range that has the address, or -1
int32_t memory_map_find(struct memory_map * map, uint64_t address);

// Returns the end of the heap that may start after the kernel: the end of
// the available range that has the kernel image (kernel_start up to
// kernel_end), at most 0xFFFFF000. Returns kernel_end, so no heap, if the
// image is not all in one available range.
uint32_t memory_heap_limit(struct memory_map * map, uint32_t kernel_start, uint32_t kernel_end);

// What MEM shows. Sizes in KB are rounded down for the RAM and up for
// what is used, so that free_kb is total_kb - used_kb.
struct memory_usage
{
    uint64_t total;         // Bytes of available RAM below 4 GB
    uint64_t low;           // Of them below 1 MB
    uint64_t above_4gb;     // Bytes of available RAM that a 32-bit kernel cannot reach
    uint32_t total_kb;
    uint32_t low_kb;
    uint32_t kernel_kb;     // The kernel image
    uint32_t modules_kb;    // The boot modules after the kernel image (the shell), up to the heap
    uint32_t heap_kb;       // What the heap has given
    uint32_t used_kb;       // kernel_kb + modules_kb + heap_kb
    uint32_t free_kb;
    uint32_t heap_free_kb;  // What the heap can still give
};

// Counts the memory of the map, of the kernel image, of the boot modules
// (from kernel_end up to heap_start) and of the heap, which has given the
// bytes from heap_start up to heap_next and can give more up to heap_end
void memory_usage_count(struct memory_map * map, uint32_t kernel_start, uint32_t kernel_end,
                        uint32_t heap_start, uint32_t heap_next, uint32_t heap_end, struct memory_usage * usage);

// Returns the name of a type, such as "Available", or NULL if it has none
char * memory_type_name(uint32_t type);

// Writes a size in a unit that suits it, with one decimal when it is not a
// whole number: "512 bytes", "639 KB", "126.6 MB", "4 GB". Needs 16 bytes.
void memory_format_size(uint64_t bytes, char text[16]);

// Writes "0x" and the value in digits (8 or 16) upper case hex digits,
// with zeros in front. Needs 19 bytes.
void memory_format_hex(uint64_t value, uint8_t digits, char text[19]);

#endif
