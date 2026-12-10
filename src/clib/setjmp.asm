; DESCRIPTION: E93 Standard C Library Nonlocal Jumps Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.

; setjmp() keeps the registers that a C function must keep (EBX, ESI, EDI
; and EBP), the stack pointer of its caller and the address that it
; returns to in a jmp_buf (setjmp.h); longjmp() puts them back and
; returns there again, with its value (1 for 0) in EAX.

bits 32
global setjmp
global longjmp

section .text

JMP_EBX equ 0
JMP_ESI equ 4
JMP_EDI equ 8
JMP_EBP equ 12
JMP_ESP equ 16
JMP_EIP equ 20

; int setjmp(jmp_buf environment)
setjmp:
    mov edx, [esp + 4]
    mov [edx + JMP_EBX], ebx
    mov [edx + JMP_ESI], esi
    mov [edx + JMP_EDI], edi
    mov [edx + JMP_EBP], ebp
    lea ecx, [esp + 4]              ; The stack after the return
    mov [edx + JMP_ESP], ecx
    mov ecx, [esp]                  ; The return address
    mov [edx + JMP_EIP], ecx
    xor eax, eax
    ret

; void longjmp(jmp_buf environment, int value)
longjmp:
    mov edx, [esp + 4]
    mov eax, [esp + 8]
    test eax, eax
    jnz .value
    inc eax

.value:
    mov ebx, [edx + JMP_EBX]
    mov esi, [edx + JMP_ESI]
    mov edi, [edx + JMP_EDI]
    mov ebp, [edx + JMP_EBP]
    mov esp, [edx + JMP_ESP]
    jmp dword [edx + JMP_EIP]
