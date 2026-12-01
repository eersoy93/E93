; DESCRIPTION: E93 Kernel Entry Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.

bits 32
global kernel_entry
global kernel_stack
global kernel_stack_end

MAGIC_NUMBER       equ 0x1BADB002
FLAGS              equ 0x00000003  ; Page-align modules (bit 0) and pass memory information (bit 1)
CHECKSUM           equ -(MAGIC_NUMBER + FLAGS)
KERNEL_STACK_SIZE  equ 16384

extern gdt_install
extern kernel_main

section .multiboot
align 4
    dd MAGIC_NUMBER
    dd FLAGS
    dd CHECKSUM

section .text
align 4
kernel_entry:
    ; At this point:
    ; EAX contains the magic number
    ; EBX contains the pointer to multiboot_info

    ; Set up your own stack
    mov esp, kernel_stack_end

    ; Push parameters onto the stack in reverse order (cdecl calling convention)
    push ebx              ; Push multiboot_info pointer
    push eax              ; Push magic number

    ; Load the kernel's own GDT (takes no arguments, so the pushed values stay intact)
    call gdt_install

    call kernel_main

    ; Halt forever if kernel_main returns
    cli
.loop:
    hlt
    jmp .loop

section .bss
align 4
kernel_stack:
    resb KERNEL_STACK_SIZE
kernel_stack_end:
