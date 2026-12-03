/* DESCRIPTION: E93 C Library Memory Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "memory.h"

// End of the kernel image, defined in link.ld
extern uint8_t kernel_end[];

// Next free address; 0 means "not initialized yet" and starts after the kernel
uint32_t free_memory_address = 0;

// Start of the heap; 0 means the end of the kernel image
uint32_t memory_heap_start = 0;

// End of the heap; 0 until the memory map is read, and no memory is given then
uint32_t memory_heap_end = 0;

void memory_copy(uint8_t * source, uint8_t * destination, uint32_t n_bytes)
{
    uint32_t i = 0;
    for (i = 0; i < n_bytes; i++)
    {
        *(destination + i) = *(source + i);
    }
}

uint32_t kmalloc(size_t size, int align, uint32_t * physical_address)
{
    if (free_memory_address == 0)
    {
        free_memory_address = (uint32_t) kernel_end;
    }

    uint32_t address = free_memory_address;

    if (align == 1 && (address & 0x00000FFF))
    {
        address &= 0xFFFFF000;
        address += 0x1000;
    }

    // The memory past memory_heap_end is not RAM, or is not free; the
    // aligned address wraps around to 0 at the top of the address space
    if (address < free_memory_address || address > memory_heap_end || size > memory_heap_end - address)
    {
        if (physical_address)
        {
            *physical_address = 0;
        }

        return 0;
    }

    if (physical_address)
    {
        *physical_address = address;
    }

    free_memory_address = address + size;
    return address;
}

void memory_reserve_until(uint32_t end)
{
    if (free_memory_address == 0)
    {
        free_memory_address = (uint32_t) kernel_end;
    }

    // At the next 4 KB, as at the end of the kernel image; an end in the
    // last 4 KB of the address space leaves the heap empty
    if (end > free_memory_address)
    {
        free_memory_address = (end <= 0xFFFFF000) ? ((end + 0xFFF) & 0xFFFFF000) : 0xFFFFFFFF;
    }

    memory_heap_start = free_memory_address;
}
