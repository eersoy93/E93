/* DESCRIPTION: E93 Global Descriptor Table Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef GDT_H
#define GDT_H

#include <stdint.h>

// Segment selectors
#define KERNEL_CODE_SELECTOR (uint16_t)0x08
#define KERNEL_DATA_SELECTOR (uint16_t)0x10
#define REALMODE_CODE16_SELECTOR (uint16_t)0x18  // Used by realmode_call.asm
#define REALMODE_DATA16_SELECTOR (uint16_t)0x20

#define GDT_ENTRIES_COUNT 5

// Segment descriptor struct
typedef struct
{
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t base_middle;

    /* 7:   Segment is present
     * 6-5: Descriptor privilege level
     * 4:   Code or data segment
     * 3-0: Segment type */
    uint8_t access;

    /* 7:   4 KiB granularity
     * 6:   32-bit segment
     * 3-0: Limit bits 16-19 */
    uint8_t granularity;
    uint8_t base_high;
} __attribute__((packed)) gdt_entry_type;

// GDT register struct
typedef struct
{
    uint16_t limit;
    uint32_t base;
} __attribute__((packed)) gdt_register_type;

// GDT Functions
void gdt_install(void);

#endif
