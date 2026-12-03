/* DESCRIPTION: E93 User Mode Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef USERMODE_H
#define USERMODE_H

#include <stdint.h>

#include "registers.h"

// Programs in user mode (ring 3): the shells, and the application that
// one of them runs. Each has its own memory, and code and data segments that cover
// only that memory (cpu/gdt.h), so the addresses of a program are offsets
// in its memory. Without paging, the segments are what keeps a program
// out of the kernel's memory. The I/O ports are closed to ring 3 (IOPL 0
// and no I/O permission bitmap in the TSS), and the program calls the
// kernel with INT 80h (kernel/syscall.c).
//
// usermode_run() starts a program and returns when it has ended: when it
// makes the exit call, or when an exception stops it. The kernel stack is
// the one that usermode_run() was called on: the shell runs from the
// kernel's own stack, and the application from the system call of the
// shell that started it, below that call.

struct user_program
{
    const char * name;          // For the messages: "The shell", "E93HELLO.elf"
    uint32_t base;              // The address of its memory
    uint32_t size;              // The bytes of memory, which its segments cover
    uint16_t code_selector;     // USER_..._SELECTOR of cpu/gdt.h
    uint16_t data_selector;
    uint32_t entry;             // Where it starts, and its stack (offsets)
    uint32_t stack;
    uint8_t stopped;            // Set by usermode_run(): 1 if an exception stopped it
    // For usermode_run()
    uint32_t kernel_esp;
    struct user_program * caller;
};

// Sets up the TSS; after the GDT and before the first program
void usermode_init(void);

// Runs the program, whose memory has been loaded, until it ends, and
// returns its exit code; program->stopped tells whether an exception
// stopped it instead (the exit code is 0 then)
uint32_t usermode_run(struct user_program * program);

// The program that is running, or NULL in the kernel's own code
struct user_program * usermode_current(void);

// Ends the running program: from its exit call, with its exit code
void usermode_exit(uint32_t code) __attribute__((noreturn));

// An exception in user mode: prints which one and where, and stops the
// running program
void usermode_exception(registers_struct_type * registers, const char * exception_name) __attribute__((noreturn));

// Whether size bytes from the offset are in the program's memory
uint8_t usermode_check(struct user_program * program, uint32_t offset, uint32_t size);

#endif
