/* DESCRIPTION: E93 C Library Memory Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2024 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "memory.h"

// End of the kernel image, defined in link.ld
extern uint8_t kernel_end[];

// Next free address; 0 means "not initialized yet" and starts after the kernel
uint32_t free_memory_address = 0;

void memory_copy(uint8_t * source, uint8_t * destination, uint32_t n_bytes)
{
    uint32_t i = 0;
    for (i = 0; i < n_bytes; i++)
    {
        *(destination + i) = *(source + i);
    }
}

void memory_set(uint8_t * destination, uint8_t value, uint32_t length)
{
    uint8_t * tmp = (uint8_t *) destination;
    for( ; length != 0; length--)
    {
        *tmp = value;
        tmp++;
    }
}

uint32_t kmalloc(size_t size, int align, uint32_t * physical_address)
{
    if (free_memory_address == 0)
    {
        free_memory_address = (uint32_t) kernel_end;
    }

    if (align == 1 && (free_memory_address & 0x00000FFF))
    {
        free_memory_address &= 0xFFFFF000;
        free_memory_address += 0x1000; 
    }

    if (physical_address)
    {
        *physical_address = free_memory_address;
    }

    uint32_t temp = free_memory_address;
    free_memory_address += size;
    return temp;
}
