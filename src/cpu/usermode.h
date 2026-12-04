/* DESCRIPTION: E93 User Mode Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef USERMODE_H
#define USERMODE_H

#include <stdint.h>

#include "registers.h"

// Programs in user mode (ring 3): the shells and the applications. Each
// runs as a process (kernel/process.h) in an address space of its own
// (cpu/paging.h), whose pages are at USER_BASE, and has code and data
// segments (cpu/gdt.h) from USER_BASE that cover only its memory, so the
// addresses of a program are offsets in its memory. The kernel's pages
// are for ring 0 only. The I/O ports are closed to ring 3 (IOPL 0 and no
// I/O permission bitmap in the TSS), and the program calls the kernel with
// INT 80h (kernel/syscall.c).

struct user_program
{
    const char * name;          // For the messages: "The shell", "E93HELLO.elf"
    uint32_t base;              // Where its memory starts: USER_BASE
    uint32_t size;              // The bytes of memory, which its segments cover
    uint16_t code_selector;     // USER_..._SELECTOR of cpu/gdt.h
    uint16_t data_selector;
    uint32_t entry;             // Where it starts, and its stack (offsets)
    uint32_t stack;
};

// Sets up the TSS; after the GDT and before the first program
void usermode_init(void);

// Before the program goes on (or starts) in ring 3: sets its segments
// and the kernel stack that its interrupts and system calls use
void usermode_prepare(struct user_program * program, uint32_t kernel_stack_top);

// Fills in the frame of IRET to ring 3 at the top of a kernel stack, and
// what usermode_task_switch() takes from below it: switching to the
// returned stack pointer starts the program. Its segments must be set
// (usermode_prepare()) first.
uint32_t usermode_initial_stack(struct user_program * program, uint32_t kernel_stack_top);

// In usermode_switch.asm: saves the registers that the C calling
// convention keeps on this stack and the stack pointer in *old_esp, loads
// CR3 with the directory if it is another one, and goes on with the
// stack at new_esp. Called with the interrupts off.
void usermode_task_switch(uint32_t * old_esp, uint32_t new_esp, uint32_t directory);

// An exception in user mode: prints which one and where, and stops the
// running program
void usermode_exception(registers_struct_type * registers, const char * exception_name) __attribute__((noreturn));

// Whether size bytes from the offset are in the program's memory
uint8_t usermode_check(struct user_program * program, uint32_t offset, uint32_t size);

#endif
