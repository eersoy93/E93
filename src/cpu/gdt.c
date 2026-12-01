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

    gdt_register.limit = sizeof(gdt_entry_type) * GDT_ENTRIES_COUNT - 1;
    gdt_register.base = (uint32_t) &gdt;

    gdt_flush((uint32_t) &gdt_register);
}
