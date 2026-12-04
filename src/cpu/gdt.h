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

// The segments of the programs in user mode (cpu/usermode.h): the shells'
// and the applications' code and data, with their bases at USER_BASE
// (cpu/paging.h), where each program's memory is in its address space,
// and with ring 3 (RPL 3) in the selectors. The programs of a kind share
// them: the limits are set for each one when it goes on.
#define USER_SHELL_CODE_SELECTOR (uint16_t)0x2B
#define USER_SHELL_DATA_SELECTOR (uint16_t)0x33
#define USER_APP_CODE_SELECTOR (uint16_t)0x3B
#define USER_APP_DATA_SELECTOR (uint16_t)0x43

// The task state segment, which has the kernel stack for interrupts in
// user mode
#define TSS_SELECTOR (uint16_t)0x48

#define GDT_ENTRIES_COUNT 10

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

// Sets the code and data segments of the selectors (USER_..._SELECTOR) to
// size bytes from base, for ring 3; size is at most 1 MB
void gdt_set_user_segments(uint16_t code_selector, uint16_t data_selector, uint32_t base, uint32_t size);

// Sets the descriptor of the task state segment of size bytes at base
void gdt_set_tss(uint32_t base, uint32_t size);

#endif
