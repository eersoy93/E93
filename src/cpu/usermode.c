/* DESCRIPTION: E93 User Mode Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "usermode.h"

#include <stddef.h>

#include "gdt.h"
#include "../libc/io.h"
#include "../libc/string.h"

// The 32-bit task state segment. E93 does not switch tasks with it: the
// CPU only takes the kernel stack (SS0:ESP0) from it when an interrupt or
// an exception comes in ring 3.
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

static struct user_program * current_program = NULL;

// In usermode_switch.asm: usermode_enter() saves the kernel's registers and
// stack in *kernel_esp, sets the kernel stack of ring 3 (*tss_esp0) below
// them and starts the program; it returns the exit code that
// usermode_leave() gives it, on that saved stack.
extern uint32_t usermode_enter(uint32_t eip, uint32_t esp, uint32_t code_selector, uint32_t data_selector,
                               uint32_t * kernel_esp, uint32_t * tss_esp0);
extern void usermode_leave(uint32_t kernel_esp, uint32_t code) __attribute__((noreturn));

void usermode_init(void)
{
    tss.ss0 = KERNEL_DATA_SELECTOR;

    // The I/O permission bitmap would start after the end of the TSS, so
    // there is none, and no I/O port can be used in ring 3
    tss.io_map_base = sizeof(tss);

    gdt_set_tss((uint32_t) &tss, sizeof(tss));
    asm volatile("ltr %0" : : "r" (TSS_SELECTOR));
}

uint32_t usermode_run(struct user_program * program)
{
    gdt_set_user_segments(program->code_selector, program->data_selector, program->base, program->size);

    // The program that called this one (the shell for an application) gets
    // its kernel stack back afterwards
    uint32_t caller_esp0 = tss.esp0;
    program->caller = current_program;
    program->stopped = 0;
    current_program = program;

    uint32_t code = usermode_enter(program->entry, program->stack, program->code_selector, program->data_selector,
                                   &program->kernel_esp, &tss.esp0);

    current_program = program->caller;
    tss.esp0 = caller_esp0;

    // A shell that another shell started has the same selectors as that
    // one, so they get its memory back; the segment registers load them
    // again on the way back to ring 3
    if (current_program != NULL)
    {
        gdt_set_user_segments(current_program->code_selector, current_program->data_selector,
                              current_program->base, current_program->size);
    }

    return code;
}

struct user_program * usermode_current(void)
{
    return current_program;
}

void usermode_exit(uint32_t code)
{
    usermode_leave(current_program->kernel_esp, code);
}

void usermode_exception(registers_struct_type * registers, const char * exception_name)
{
    char number[12] = "";

    print((char *) current_program->name, ERROR_COLOR);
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
    current_program->stopped = 1;
    usermode_exit(0);
}

uint8_t usermode_check(struct user_program * program, uint32_t offset, uint32_t size)
{
    return program != NULL && offset <= program->size && size <= program->size - offset;
}
