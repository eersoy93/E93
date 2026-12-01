; DESCRIPTION: E93 User Mode Switch Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.

bits 32
global usermode_enter
global usermode_leave

section .text

; uint32_t usermode_enter(uint32_t eip, uint32_t esp, uint32_t code_selector,
;                         uint32_t data_selector, uint32_t * kernel_esp,
;                         uint32_t * tss_esp0)
;
; Saves the registers that the C calling convention keeps, writes where
; they are to *kernel_esp and *tss_esp0, and goes to ring 3 with IRET.
; Interrupts in ring 3 then use the kernel stack below the saved registers.
; usermode_leave() comes back to them.
usermode_enter:
    push ebp
    push ebx
    push esi
    push edi

    mov eax, [esp + 36]             ; kernel_esp
    mov [eax], esp
    mov eax, [esp + 40]             ; tss_esp0
    mov [eax], esp

    mov esi, [esp + 20]             ; eip
    mov edi, [esp + 24]             ; esp
    mov edx, [esp + 28]             ; code_selector
    mov ecx, [esp + 32]             ; data_selector

    ; The frame of IRET to another ring: SS, ESP, EFLAGS, CS, EIP. EFLAGS
    ; has interrupts on (IF) and IOPL 0.
    push ecx
    push edi
    push dword 0x00000202
    push edx
    push esi

    mov ds, cx
    mov es, cx
    mov fs, cx
    mov gs, cx

    ; The program does not get the kernel's values
    xor eax, eax
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor ebp, ebp
    iretd

; void usermode_leave(uint32_t kernel_esp, uint32_t code)
;
; Called in the kernel (a system call or an exception handler, whose
; segment registers are the kernel's) to end the program: returns the code
; from the usermode_enter() call whose registers are at kernel_esp.
usermode_leave:
    mov eax, [esp + 8]
    mov esp, [esp + 4]

    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
