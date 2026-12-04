/* DESCRIPTION: E93 C Library Memory Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef MEM_H
#define MEM_H

#include <stddef.h>
#include <stdint.h>

void memory_copy(uint8_t * source, uint8_t * destination, uint32_t n_bytes);

// The kernel heap gives memory from the end of the kernel image (kernel_end
// in link.ld) up to memory_heap_end, the end of the RAM that the kernel is
// in; memory_init() (mem_libc.h) sets it from the memory map at startup.
// The memory is not freed again, but paging gives the frames of the
// programs again (cpu/paging.h). Addresses are physical: the kernel's
// pages are at the same addresses as the physical memory. With paging on,
// the heap ends below USER_BASE.

// The next address that the heap gives; 0 before the first kmalloc()
extern uint32_t free_memory_address;

// The end of the heap (the first address after it); 0 gives no memory
extern uint32_t memory_heap_end;

// The start of the heap: 0 for the end of the kernel image, or the address
// after the memory that memory_reserve_until() keeps
extern uint32_t memory_heap_start;

// Gives size bytes, at an address aligned to 4 KB if align is 1, and
// writes the address to *physical_address if it is not NULL. Returns the
// address, or 0 (and writes 0) when the heap does not have size bytes left.
uint32_t kmalloc(size_t size, int align, uint32_t * physical_address);

// Keeps the heap from giving the memory below end, such as a module that
// the boot loader loaded after the kernel image: the heap then starts at
// the first 4 KB boundary from end. Called before the first kmalloc().
void memory_reserve_until(uint32_t end);

#endif
