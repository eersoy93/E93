; DESCRIPTION: E93 User-Mode Program Start Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.

; Where a program in user mode starts (the entry of its ELF file). The
; kernel has set the segment registers and the stack, at the end of the
; program's memory; main() returns the exit code.

bits 32
global _start

extern main
extern e93_exit

section .text.start

_start:
    call main
    push eax
    call e93_exit

    ; e93_exit() does not return
.stop:
    jmp .stop
