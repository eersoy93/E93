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

extern uint32_t free_memory_address;

uint32_t kmalloc(size_t size, int align, uint32_t * physical_address);

#endif
