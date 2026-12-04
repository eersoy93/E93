; DESCRIPTION: E93 Real Mode Call Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.
;
; Calls a BIOS interrupt in real mode and comes back to protected mode.
; realmode.c prepares the registers and the PICs; see realmode.h for the
; low memory that this uses. The 16-bit part runs below 1 MB, so it is
; copied to REALMODE_CODE first. The way there goes through a 16-bit
; protected mode segment, so that the segment registers have 64 KB limits
; when PE is cleared.

bits 32

global realmode_call

; These must match realmode.h and gdt.h
REALMODE_CODE       equ 0x0600
REALMODE_DATA       equ 0x0800
REALMODE_STACK_TOP  equ 0x2000

REGISTER_EAX        equ REALMODE_DATA + 0
REGISTER_EBX        equ REALMODE_DATA + 4
REGISTER_ECX        equ REALMODE_DATA + 8
REGISTER_EDX        equ REALMODE_DATA + 12
REGISTER_ESI        equ REALMODE_DATA + 16
REGISTER_EDI        equ REALMODE_DATA + 20
REGISTER_EBP        equ REALMODE_DATA + 24
REGISTER_DS         equ REALMODE_DATA + 28
REGISTER_ES         equ REALMODE_DATA + 30
REGISTER_FLAGS      equ REALMODE_DATA + 32
KERNEL_GDTR         equ REALMODE_DATA + 40   ; 6 bytes, for the way back

CODE32_SELECTOR     equ 0x08
DATA32_SELECTOR     equ 0x10
CODE16_SELECTOR     equ 0x18
DATA16_SELECTOR     equ 0x20

; The address of a label of the 16-bit part after it is copied
%define LOW(label) (REALMODE_CODE + ((label) - low_code_start))

section .data

saved_esp:
    dd 0
saved_idtr:
    dw 0
    dd 0
saved_cr0:
    dd 0
saved_cr3:
    dd 0

section .text

; void realmode_call(uint8_t interrupt_number)
; The caller has turned the interrupts off.
realmode_call:
    push ebp
    push ebx
    push esi
    push edi
    pushfd
    cli

    mov edx, [esp + 24]             ; The interrupt number
    mov [saved_esp], esp
    sidt [saved_idtr]
    sgdt [KERNEL_GDTR]

    mov esi, low_code_start
    mov edi, REALMODE_CODE
    mov ecx, low_code_end - low_code_start
    cld
    rep movsb
    mov [LOW(interrupt_number)], dl

    ; Real mode has no paging: it is turned off here, where the code runs
    ; at the same addresses without it (cpu/paging.h), and the TLB is
    ; emptied as the processor manuals ask
    mov eax, cr3
    mov [saved_cr3], eax
    mov eax, cr0
    mov [saved_cr0], eax
    and eax, 0x7FFFFFFF
    mov cr0, eax
    jmp .paging_off
.paging_off:
    xor eax, eax
    mov cr3, eax

    jmp CODE16_SELECTOR:REALMODE_CODE

; Back from real mode, with the kernel's GDT loaded again
back_in_protected_mode:
    mov ax, DATA32_SELECTOR
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, [saved_esp]
    lidt [saved_idtr]

    ; Paging on again, if it was on, with the same page directory
    mov eax, [saved_cr3]
    mov cr3, eax
    mov eax, [saved_cr0]
    mov cr0, eax
    jmp .paging_back
.paging_back:

    popfd
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

; The 16-bit part, copied to REALMODE_CODE

bits 16

low_code_start:
    ; 16-bit protected mode: segments with 64 KB limits and base 0
    mov ax, DATA16_SELECTOR
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    mov eax, cr0
    and eax, 0xFFFFFFFE
    mov cr0, eax
    jmp 0x0000:LOW(real_mode)

real_mode:
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov sp, REALMODE_STACK_TOP
    lidt [LOW(interrupt_vector_table)]

    mov eax, [REGISTER_EAX]
    mov ebx, [REGISTER_EBX]
    mov ecx, [REGISTER_ECX]
    mov edx, [REGISTER_EDX]
    mov esi, [REGISTER_ESI]
    mov edi, [REGISTER_EDI]
    mov ebp, [REGISTER_EBP]
    mov es, [REGISTER_ES]
    mov ds, [REGISTER_DS]          ; The last memory access through DS 0

    db 0xCD                         ; INT imm8
interrupt_number:
    db 0x10

    ; CS is 0, so it addresses the data while DS and ES are the BIOS's
    mov [cs:REGISTER_EAX], eax
    mov [cs:REGISTER_EBX], ebx
    mov [cs:REGISTER_ECX], ecx
    mov [cs:REGISTER_EDX], edx
    mov [cs:REGISTER_ESI], esi
    mov [cs:REGISTER_EDI], edi
    mov [cs:REGISTER_EBP], ebp
    mov [cs:REGISTER_DS], ds
    mov [cs:REGISTER_ES], es
    pushf
    pop word [cs:REGISTER_FLAGS]

    cli
    xor ax, ax
    mov ds, ax
    o32 lgdt [KERNEL_GDTR]          ; In case the BIOS loaded another one
    mov eax, cr0
    or al, 1
    mov cr0, eax
    jmp dword CODE32_SELECTOR:back_in_protected_mode

interrupt_vector_table:
    dw 0x03FF
    dd 0

low_code_end:

; The 16-bit part must end before the register data; nasm stops the build
; with a negative TIMES count otherwise
    times -((low_code_end - low_code_start) > (REALMODE_DATA - REALMODE_CODE)) db 0
