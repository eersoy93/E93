; DESCRIPTION: E93 Shell Image Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.

; The ELF file of the shell (built from src/shell), which the kernel loads
; and runs in user mode at startup (kernel/app_loader.c). The Makefile
; gives its path in SHELL_ELF.

global shell_image
global shell_image_end

section .rodata
align 4

shell_image:
    incbin SHELL_ELF
shell_image_end:
