/* DESCRIPTION: E93 Paging Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PAGING_H_CPU
#define PAGING_H_CPU

#include <stdint.h>

#include "../libc/boolean.h"

// Paging with 4 KB pages, as the 386 has it (no 4 MB pages, no INVLPG).
//
// The kernel's memory is mapped at the same addresses as the physical
// memory (identity mapping), for ring 0 only: the RAM up to the end of the
// heap when paging starts, and any other 4 MB of the address space (such
// as a frame buffer or the ACPI tables) when the kernel first touches it
// (paging_kernel_fault()). So the kernel's addresses are still physical
// ones.
//
// Each program in user mode has an address space of its own: a page
// directory with the kernel's page tables and one page table of its own
// for USER_BASE to USER_BASE + USER_SPACE_SIZE, where its pages are, for
// ring 3. Its segments (cpu/gdt.h) start at USER_BASE, so a program sees
// its memory from address 0 on. The pages of the programs are frames
// (4 KB of physical memory) that the kernel heap gave; the frames of a
// program that has ended are given again to the next ones.

#define PAGE_SIZE 4096

// Where the programs' memory is in their address spaces; the kernel heap
// ends below it
#define USER_BASE 0x40000000
#define USER_SPACE_SIZE (4 * 1024 * 1024)

// Turns paging on, with the kernel's identity mapping in the page
// directory of the kernel itself. Called once, after the interrupts have
// been set up. Returns FALSE if the heap has no room for the page tables.
boolean paging_init(void);

// Whether paging_init() has turned paging on
boolean paging_enabled(void);

// The page directory of the kernel (its physical address, for CR3)
uint32_t paging_kernel_directory(void);

// Makes an address space with size bytes of zeroed pages from USER_BASE
// on, and returns its page directory, or 0 if the heap has no room for it.
// size is at most USER_SPACE_SIZE.
uint32_t paging_create_space(uint32_t size);

// Gives the frames of the address space back, with its page directory and
// page table; it must not be the one in CR3
void paging_free_space(uint32_t directory);

// The page directory in CR3, and loading another one into it (which also
// empties the TLB)
uint32_t paging_current_directory(void);
void paging_switch(uint32_t directory);

// For the page fault handler: a page fault of the kernel (ring 0) at the
// address. If the address is outside the programs' memory, its 4 MB are
// mapped for the kernel and TRUE is returned, so that the instruction can
// run again; FALSE for an error of the kernel.
boolean paging_kernel_fault(uint32_t address);

// The page fault address in CR2
uint32_t paging_fault_address(void);

#endif
