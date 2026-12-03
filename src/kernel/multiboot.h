/* DESCRIPTION: E93 Multiboot Information Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef MULTIBOOT_H
#define MULTIBOOT_H

#include <stdint.h>

// What a Multiboot boot loader (GRUB 2) gives to E93, as the Multiboot
// Specification version 0.6.96 describes it. The Multiboot header of E93
// is in shell_entry.asm.

// EAX holds this at the entry point when a Multiboot boot loader started
// E93; EBX then points to the information below
#define MULTIBOOT_LOADER_MAGIC 0x2BADB002

// The bits of flags: which fields of the information are valid
#define MULTIBOOT_HAS_MEMORY      0x00000001   // mem_lower and mem_upper
#define MULTIBOOT_HAS_BOOT_DEVICE 0x00000002
#define MULTIBOOT_HAS_COMMAND     0x00000004   // command_line
#define MULTIBOOT_HAS_MODULES     0x00000008   // modules_count and modules_address
#define MULTIBOOT_HAS_MEMORY_MAP  0x00000040   // memory_map_length and memory_map_address

// The information, in the order of its fields in memory. E93 reads the
// fields up to the memory map; the others are here for their places.
struct multiboot_info
{
    uint32_t flags;
    uint32_t mem_lower;               // KB of memory below 1 MB
    uint32_t mem_upper;               // KB of memory from 1 MB to the first hole
    uint32_t boot_device;
    uint32_t command_line;            // Address of a string that ends with a NUL
    uint32_t modules_count;
    uint32_t modules_address;
    uint32_t symbols[4];              // a.out symbols or ELF section headers
    uint32_t memory_map_length;       // Bytes of the BIOS memory map
    uint32_t memory_map_address;
    uint32_t drives_length;
    uint32_t drives_address;
    uint32_t config_table;
    uint32_t boot_loader_name;
    uint32_t apm_table;
    uint32_t vbe_control_info;
    uint32_t vbe_mode_info;
    uint16_t vbe_mode;
    uint16_t vbe_interface_segment;
    uint16_t vbe_interface_offset;
    uint16_t vbe_interface_length;
};

// A module, which the boot loader loaded into memory with the kernel;
// modules_address points to modules_count of them
struct multiboot_module
{
    uint32_t start;                   // Address of its first byte
    uint32_t end;                     // Address after its last byte
    uint32_t string;                  // Address of its string (which ends with a NUL), or 0
    uint32_t reserved;
};

#endif
