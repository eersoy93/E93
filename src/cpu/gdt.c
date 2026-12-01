/* DESCRIPTION: E93 Global Descriptor Table Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "gdt.h"

static gdt_entry_type gdt[GDT_ENTRIES_COUNT];
static gdt_register_type gdt_register;

// Defined in gdt_flush.asm
extern void gdt_flush(uint32_t gdt_register_address);

static void set_gdt_gate(int n, uint32_t base, uint32_t limit, uint8_t access, uint8_t granularity)
{
    gdt[n].base_low = (uint16_t)(base & 0xFFFF);
    gdt[n].base_middle = (uint8_t)((base >> 16) & 0xFF);
    gdt[n].base_high = (uint8_t)((base >> 24) & 0xFF);

    gdt[n].limit_low = (uint16_t)(limit & 0xFFFF);
    gdt[n].granularity = (uint8_t)(((limit >> 16) & 0x0F) | (granularity & 0xF0));

    gdt[n].access = access;
}

// Install a flat memory model GDT. The boot loader's GDT may be invalid
// (see the Multiboot specification), so the kernel must load its own.
void gdt_install(void)
{
    set_gdt_gate(0, 0, 0, 0, 0);                 // Null segment
    set_gdt_gate(1, 0, 0xFFFFFFFF, 0x9A, 0xCF);  // Kernel code segment (0x08)
    set_gdt_gate(2, 0, 0xFFFFFFFF, 0x92, 0xCF);  // Kernel data segment (0x10)

    // 16-bit segments with 64 KB limits, for the way to real mode of the
    // BIOS calls (realmode_call.asm)
    set_gdt_gate(3, 0, 0xFFFF, 0x9A, 0x00);      // 16-bit code segment (0x18)
    set_gdt_gate(4, 0, 0xFFFF, 0x92, 0x00);      // 16-bit data segment (0x20)

    // The user-mode segments and the TSS are set when they are used
    for (int i = 5; i < GDT_ENTRIES_COUNT; i++)
    {
        set_gdt_gate(i, 0, 0, 0, 0);
    }

    gdt_register.limit = sizeof(gdt_entry_type) * GDT_ENTRIES_COUNT - 1;
    gdt_register.base = (uint32_t) &gdt;

    gdt_flush((uint32_t) &gdt_register);
}

void gdt_set_user_segments(uint16_t code_selector, uint16_t data_selector, uint32_t base, uint32_t size)
{
    // Present, ring 3, code (execute and read) or data (read and write);
    // 32-bit with the limit in bytes
    set_gdt_gate(code_selector >> 3, base, size - 1, 0xFA, 0x40);
    set_gdt_gate(data_selector >> 3, base, size - 1, 0xF2, 0x40);
}

void gdt_set_tss(uint32_t base, uint32_t size)
{
    // Present, ring 0, an available 32-bit TSS
    set_gdt_gate(TSS_SELECTOR >> 3, base, size - 1, 0x89, 0x00);
}
