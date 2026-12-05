/* DESCRIPTION: E93 Interrupt Service Routine Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "isr.h"

#include "halt.h"
#include "idt.h"
#include "paging.h"
#include "ports.h"
#include "timer.h"
#include "usermode.h"
#include "drvutils.h"
#include "../drivers/ide.h"
#include "../drivers/keyboard.h"
#include "../drivers/mouse.h"
#include "../drivers/screen.h"
#include "../kernel/process.h"
#include "../kernel/syscall.h"
#include "../user/syscalls.h"

isr_t interrupt_handlers[256];

void isr_install()
{
    printl_color("Initializing the interrupts...\n", OUTPUT_COLOR);

    set_idt_gate(0, (uint32_t) isr0);
    set_idt_gate(1, (uint32_t) isr1);
    set_idt_gate(2, (uint32_t) isr2);
    set_idt_gate(3, (uint32_t) isr3);
    set_idt_gate(4, (uint32_t) isr4);
    set_idt_gate(5, (uint32_t) isr5);
    set_idt_gate(6, (uint32_t) isr6);
    set_idt_gate(7, (uint32_t) isr7);
    set_idt_gate(8, (uint32_t) isr8);
    set_idt_gate(9, (uint32_t) isr9);
    set_idt_gate(10, (uint32_t) isr10);
    set_idt_gate(11, (uint32_t) isr11);
    set_idt_gate(12, (uint32_t) isr12);
    set_idt_gate(13, (uint32_t) isr13);
    set_idt_gate(14, (uint32_t) isr14);
    set_idt_gate(15, (uint32_t) isr15);
    set_idt_gate(16, (uint32_t) isr16);
    set_idt_gate(17, (uint32_t) isr17);
    set_idt_gate(18, (uint32_t) isr18);
    set_idt_gate(19, (uint32_t) isr19);
    set_idt_gate(20, (uint32_t) isr20);
    set_idt_gate(21, (uint32_t) isr21);
    set_idt_gate(22, (uint32_t) isr22);
    set_idt_gate(23, (uint32_t) isr23);
    set_idt_gate(24, (uint32_t) isr24);
    set_idt_gate(25, (uint32_t) isr25);
    set_idt_gate(26, (uint32_t) isr26);
    set_idt_gate(27, (uint32_t) isr27);
    set_idt_gate(28, (uint32_t) isr28);
    set_idt_gate(29, (uint32_t) isr29);
    set_idt_gate(30, (uint32_t) isr30);
    set_idt_gate(31, (uint32_t) isr31);

    // Programs in user mode call the kernel with INT 80h
    set_idt_user_gate(E93_SYSCALL_INTERRUPT, (uint32_t) isr128);

    // Remap the PIC
    port_byte_out(0x20, 0x11);
    port_byte_out(0xA0, 0x11);
    port_byte_out(0x21, 0x20);
    port_byte_out(0xA1, 0x28);
    port_byte_out(0x21, 0x04);
    port_byte_out(0xA1, 0x02);
    port_byte_out(0x21, 0x01);
    port_byte_out(0xA1, 0x01);
    port_byte_out(0x21, 0x0);
    port_byte_out(0xA1, 0x0);

    // Install the IRQs
    set_idt_gate(32, (uint32_t) irq0);
    set_idt_gate(33, (uint32_t) irq1);
    set_idt_gate(34, (uint32_t) irq2);
    set_idt_gate(35, (uint32_t) irq3);
    set_idt_gate(36, (uint32_t) irq4);
    set_idt_gate(37, (uint32_t) irq5);
    set_idt_gate(38, (uint32_t) irq6);
    set_idt_gate(39, (uint32_t) irq7);
    set_idt_gate(40, (uint32_t) irq8);
    set_idt_gate(41, (uint32_t) irq9);
    set_idt_gate(42, (uint32_t) irq10);
    set_idt_gate(43, (uint32_t) irq11);
    set_idt_gate(44, (uint32_t) irq12);
    set_idt_gate(45, (uint32_t) irq13);
    set_idt_gate(46, (uint32_t) irq14);
    set_idt_gate(47, (uint32_t) irq15);

    set_idt();
}

char * isr_exception_messages[] =
{
    "Division By Zero",
    "Debug",
    "Non Maskable Interrupt",
    "Breakpoint",
    "Overflow",
    "Out of Bounds",
    "Invalid Opcode",
    "Coprocessor Not Available",
    "Double Fault",
    "Coprocessor Segment Overrun",
    "Invalid Task State Segment",
    "Segment Not Present",
    "Stack Segment Fault",
    "General Protection Fault",
    "Page Fault",
    "Reserved",
    "x87 Floating Point Fault",
    "Alignment Check",
    "Machine Check",
    "SIMD Floating Point Exception",
    "Virtualization Exception",
    "Control Protection Exception",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Hypervisor Injection Exception",
    "VMM Communication Exception",
    "Security Exception",
    "Reserved"
};

void isr_handler(registers_struct_type * registers)
{
    uint32_t interrupt_no = registers->interrupt_no;

    if (interrupt_no == E93_SYSCALL_INTERRUPT)
    {
        syscall_handler(registers);
        return;
    }

    // A page fault of the kernel outside the programs' memory: the kernel
    // reached memory that it has not mapped yet, such as a frame buffer
    if (interrupt_no == 14 && (registers->cs & 3) == 0 && paging_kernel_fault(paging_fault_address()))
    {
        return;
    }

    // An exception in user mode stops the program, and E93 goes on
    if ((registers->cs & 3) == 3)
    {
        usermode_exception(registers, interrupt_no < 32 ? isr_exception_messages[interrupt_no] : "Exception");
    }

    printl_color("Received interrupt: ", ERROR_COLOR);
    char interrupt_no_str[12] = "";
    int_to_ascii(interrupt_no, interrupt_no_str);
    printl_color(interrupt_no_str, ERROR_COLOR);
    printl_color("\n", ERROR_COLOR);

    if (interrupt_no < 32)
    {
        printl_color(isr_exception_messages[interrupt_no], ERROR_COLOR);
        printl_color("\n", ERROR_COLOR);
    }

    char error_code_str[12] = "";
    hex_to_ascii(registers->error_code, error_code_str);
    printl_color("Error code: ", ERROR_COLOR);
    printl_color(error_code_str, ERROR_COLOR);
    printl_color("\n", ERROR_COLOR);

    char eip_str[12] = "";
    hex_to_ascii(registers->eip, eip_str);
    printl_color("EIP: ", ERROR_COLOR);
    printl_color(eip_str, ERROR_COLOR);
    printl_color("\n", ERROR_COLOR);

    // Debug, breakpoint and overflow are traps: execution can continue
    // after the instruction that caused them.
    if (interrupt_no == 1 || interrupt_no == 3 || interrupt_no == 4)
    {
        return;
    }

    // Returning from a fault would execute the faulting instruction again
    // and loop forever, so stop here.
    printl_color("The system has been halted.\n", ERROR_COLOR);
    halt();
}

void register_interrupt_handler(uint8_t n, isr_t handler)
{
    interrupt_handlers[n] = handler;
}

isr_t get_interrupt_handler(uint8_t n)
{
    return interrupt_handlers[n];
}

void irq_handler(registers_struct_type * registers)
{
    if (registers->interrupt_no >= 40) port_byte_out(0xA0, 0x20);
    port_byte_out(0x20, 0x20);

    if (interrupt_handlers[registers->interrupt_no] != 0)
    {
        isr_t handler = interrupt_handlers[registers->interrupt_no];
        handler(registers);
    }

    // The timer gives the CPU to the next process, when it has interrupted
    // a program; the kernel's code goes on until it waits
    if (registers->interrupt_no == IRQ0 && (registers->cs & 3) == 3)
    {
        process_preempt();
    }
}

void irq_install(void)
{
    init_timer(TIMER_FREQUENCY);
    // The mouse is set up first: the keyboard's LED command needs IRQ 1
    mouse_init();
    init_keyboard();

    // Enable interrupts after the handlers have been registered
    asm volatile("sti");

    // Without a PS/2 mouse, a bus or a serial mouse is looked for, which
    // needs the timer
    mouse_init_ports();

    if (mouse_present())
    {
        printl_color("Found a ", OUTPUT_COLOR);
        printl_color((char *) mouse_name(), OUTPUT_COLOR);
        printl_color(".\n", OUTPUT_COLOR);
    }
}
