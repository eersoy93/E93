; DESCRIPTION: E93 User Mode Switch Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.

bits 32
global usermode_task_switch
global usermode_start

section .text

; void usermode_task_switch(uint32_t * old_esp, uint32_t new_esp,
;                           uint32_t directory)
;
; Switches from the kernel stack of one task (a process, or the kernel's
; own code) to another's: saves the registers that the C calling
; convention keeps, writes the stack pointer to *old_esp, loads CR3 with
; the page directory of the other task if it is another one, and takes
; the other task's registers from its stack. The call returns when a
; later switch comes back to this stack.
usermode_task_switch:
    push ebp
    push ebx
    push esi
    push edi

    mov eax, [esp + 20]             ; old_esp
    mov ecx, [esp + 24]             ; new_esp
    mov edx, [esp + 28]             ; directory
    mov [eax], esp
    mov esp, ecx

    ; Loading CR3 empties the TLB, so it is done only when needed
    mov eax, cr3
    cmp eax, edx
    je .same_directory
    mov cr3, edx
.same_directory:

    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

; The first switch to a new process returns here, with the frame of IRET
; to ring 3 (EIP, CS, EFLAGS, ESP, SS) on its kernel stack
; (usermode_initial_stack() in usermode.c).
usermode_start:
    mov eax, [esp + 16]             ; SS: the program's data segment
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    ; The program does not get the kernel's values
    xor eax, eax
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor ebp, ebp
    iretd
