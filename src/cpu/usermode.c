/* DESCRIPTION: E93 User Mode Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "usermode.h"

#include <stddef.h>

#include "gdt.h"
#include "../kernel/process.h"
#include "../libc/io.h"
#include "../libc/string.h"

// The 32-bit task state segment. E93 does not switch tasks with it: the
// CPU only takes the kernel stack (SS0:ESP0) from it when an interrupt or
// an exception comes in ring 3; each process has its own kernel stack,
// which usermode_prepare() puts here.
struct task_state_segment
{
    uint32_t previous_task;
    uint32_t esp0;
    uint32_t ss0;
    uint32_t esp1, ss1, esp2, ss2;
    uint32_t cr3, eip, eflags;
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
    uint32_t es, cs, ss, ds, fs, gs;
    uint32_t ldt;
    uint16_t trap;
    uint16_t io_map_base;
};

// The fields are aligned, so the structure has no padding
_Static_assert(sizeof(struct task_state_segment) == 104, "The TSS is 104 bytes");

static struct task_state_segment tss;

// In usermode_switch.asm: where usermode_task_switch() goes to start a
// program, with the IRET frame above it
extern void usermode_start(void);

// EFLAGS in ring 3: interrupts on (IF), IOPL 0, and bit 1, which is always set
#define USER_EFLAGS 0x00000202

void usermode_init(void)
{
    tss.ss0 = KERNEL_DATA_SELECTOR;

    // The I/O permission bitmap would start after the end of the TSS, so
    // there is none, and no I/O port can be used in ring 3
    tss.io_map_base = sizeof(tss);

    gdt_set_tss((uint32_t) &tss, sizeof(tss));
    asm volatile("ltr %0" : : "r" (TSS_SELECTOR));
}

void usermode_prepare(struct user_program * program, uint32_t kernel_stack_top)
{
    // The programs of a kind share their selectors, so the segments are
    // set again for each one; the segment registers load them on the way
    // back to ring 3
    gdt_set_user_segments(program->code_selector, program->data_selector, program->base, program->size);
    tss.esp0 = kernel_stack_top;
}

uint32_t usermode_initial_stack(struct user_program * program, uint32_t kernel_stack_top)
{
    uint32_t * stack = (uint32_t *) (uintptr_t) kernel_stack_top;

    // The frame of IRET to another ring: SS, ESP, EFLAGS, CS, EIP
    *--stack = program->data_selector;
    *--stack = program->stack;
    *--stack = USER_EFLAGS;
    *--stack = program->code_selector;
    *--stack = program->entry;

    // The return address of usermode_task_switch(), and the EBP, EBX, ESI
    // and EDI that it takes from the stack, in that order from the top
    *--stack = (uint32_t) (uintptr_t) &usermode_start;

    for (uint32_t i = 0; i < 4; i++)
    {
        *--stack = 0;
    }

    return (uint32_t) (uintptr_t) stack;
}

void usermode_exception(registers_struct_type * registers, const char * exception_name)
{
    struct process * process = process_current();
    char number[12] = "";

    print((char *) process->program.name, ERROR_COLOR);
    print(" was stopped: ", ERROR_COLOR);
    print((char *) exception_name, ERROR_COLOR);
    print(" at ", ERROR_COLOR);
    hex_to_ascii(registers->eip, number);
    print(number, ERROR_COLOR);

    if (registers->error_code != 0)
    {
        print(", error code ", ERROR_COLOR);
        number[0] = '\0';
        hex_to_ascii(registers->error_code, number);
        print(number, ERROR_COLOR);
    }

    println("", ERROR_COLOR);
    process_exit(0, 1);
}

uint8_t usermode_check(struct user_program * program, uint32_t offset, uint32_t size)
{
    return program != NULL && offset <= program->size && size <= program->size - offset;
}
