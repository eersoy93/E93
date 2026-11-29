/* DESCRIPTION: E93 C Library Memory Information Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef MEM_LIBC_H
#define MEM_LIBC_H

#include <stdint.h>

#include "boolean.h"
#include "memory_map.h"

// Reads the memory information that the boot loader gives: the BIOS memory
// map (map_length bytes at map_address; map_address 0 if there is none) and
// the sizes of the memory below 1 MB and from 1 MB up in KB (if has_sizes).
// The map is used when it has available RAM, the sizes otherwise. Then sets
// the end of the kernel heap (memory_heap_end in memory.h) to the end of
// the RAM that the kernel is in.
//
// Call it first at startup: the information is in the boot loader's
// memory, which E93 may use later. Before it, kmalloc() gives no memory.
void memory_init(uint32_t map_address, uint32_t map_length, boolean has_sizes, uint32_t lower_kb,
                 uint32_t upper_kb);

// Returns the memory map that memory_init() has made
struct memory_map * memory_get_map(void);

// The MEM command: the total, used and free memory; with /V, the same as
// MEMMAP
void memory_command(char * arguments);

// The MEMMAP command: the memory map and where the kernel is in it
void memory_map_command(void);

#endif
