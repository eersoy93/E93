; DESCRIPTION: E93 GDT Loading Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.

bits 32
global gdt_flush

section .text

; void gdt_flush(uint32_t gdt_register_address)
gdt_flush:
    mov eax, [esp + 4]
    lgdt [eax]

    ; Reload the data segment registers with the kernel data selector
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ; Reload CS with the kernel code selector through a far jump
    jmp 0x08:.reload_cs

.reload_cs:
    ret
