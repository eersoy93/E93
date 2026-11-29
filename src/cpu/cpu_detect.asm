; DESCRIPTION: E93 CPU Detection Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.

; The instructions that the CPU detection needs and C cannot give. CPUID
; and RDTSC are not on every CPU: cpu.c calls them only after it has found
; out that the CPU has them.

bits 32

global cpu_changeable_eflags
global cpu_cpuid
global cpu_read_cr0
global cpu_write_cr0
global cpu_read_tsc
global cpu_fpu_probe
global cpu_division_keeps_flags
global cpu_loop_divide
global cpu_loop_add

section .text

; uint32_t cpu_changeable_eflags(uint32_t mask)
; Tries to flip the EFLAGS bits of the mask, and returns the ones that
; flipped. EFLAGS is put back as it was.
cpu_changeable_eflags:
    pushfd
    pop ecx                 ; ECX: EFLAGS as it was
    mov eax, ecx
    xor eax, [esp + 4]
    push eax
    popfd
    pushfd
    pop eax                 ; EAX: EFLAGS after the try
    push ecx
    popfd
    xor eax, ecx
    and eax, [esp + 4]
    ret

; void cpu_cpuid(uint32_t leaf, uint32_t subleaf, struct cpuid_registers * registers)
cpu_cpuid:
    push ebx
    push edi
    mov eax, [esp + 12]
    mov ecx, [esp + 16]
    mov edi, [esp + 20]
    cpuid
    mov [edi], eax
    mov [edi + 4], ebx
    mov [edi + 8], ecx
    mov [edi + 12], edx
    pop edi
    pop ebx
    ret

; uint32_t cpu_read_cr0(void)
cpu_read_cr0:
    mov eax, cr0
    ret

; void cpu_write_cr0(uint32_t value)
cpu_write_cr0:
    mov eax, [esp + 4]
    mov cr0, eax
    ret

; uint64_t cpu_read_tsc(void)
; The time stamp counter, in EDX:EAX as the C calling convention returns it
cpu_read_tsc:
    rdtsc
    ret

; uint32_t cpu_fpu_probe(void)
; Returns 0 without an FPU, 1 for a 287 and 2 for a 387 or a later FPU.
; CR0.EM and CR0.TS must be clear, or the FPU instructions would fault.
; Only the forms without a WAIT are used, which do not wait for an FPU
; that is not there.
cpu_fpu_probe:
    sub esp, 4

    ; After FNINIT an FPU has a status word of 0. Without an FPU, FNSTSW
    ; stores nothing and the value written before stays.
    fninit
    mov word [esp], 0x5A5A
    fnstsw [esp]
    cmp byte [esp], 0
    jne .no_fpu

    ; FNINIT also sets the control word to 0x037F: all exceptions masked
    fnstcw [esp]
    mov ax, [esp]
    and ax, 0x103F
    cmp ax, 0x003F
    jne .no_fpu

    ; The 287 starts with projective infinity, where -inf equals +inf; the
    ; 387 and later FPUs always tell them apart. 1 / 0 is +inf here,
    ; because the zero divide exception is masked.
    fld1
    fldz
    fdivp st1, st0          ; ST(0) = 1 / 0
    fld st0
    fchs                    ; ST(0) = -inf, ST(1) = +inf
    fcompp
    fnstsw ax
    fninit
    sahf                    ; ZF = C3: set if they are equal
    mov eax, 1
    je .done
    mov eax, 2
    jmp .done

.no_fpu:
    xor eax, eax

.done:
    add esp, 4
    ret

; uint32_t cpu_division_keeps_flags(void)
; Returns 1 if DIV leaves the arithmetic flags as they were. Cyrix CPUs do;
; Intel and AMD CPUs change them. Only for CPUs without CPUID.
cpu_division_keeps_flags:
    push ebx
    xor eax, eax
    sahf                    ; SF, ZF, AF, PF and CF cleared
    mov ax, 5
    mov bl, 2
    div bl
    lahf                    ; AH is 0x02 if none of them changed (bit 1 is always set)
    cmp ah, 0x02
    mov eax, 0
    jne .changed
    mov eax, 1
.changed:
    pop ebx
    ret

; void cpu_loop_divide(uint32_t iterations)
; A timing loop for CPUs without a TSC: 16 DIV r32 in each iteration
cpu_loop_divide:
    push ebx
    mov ecx, [esp + 8]
    test ecx, ecx
    jz .done
    mov eax, 0x12345678
    xor edx, edx
    mov ebx, 3
    align 16
.loop:
    ; EDX keeps the remainder, which is less than EBX, so the quotient
    ; always fits in EAX and DIV does not fault
%rep 16
    div ebx
%endrep
    dec ecx
    jnz .loop
.done:
    pop ebx
    ret

; void cpu_loop_add(uint32_t iterations)
; A timing loop for CPUs without a TSC: 64 dependent ADD r32, r32 in each
; iteration
cpu_loop_add:
    mov ecx, [esp + 4]
    test ecx, ecx
    jz .done
    xor eax, eax
    mov edx, 1
    align 16
.loop:
%rep 64
    add eax, edx
%endrep
    dec ecx
    jnz .loop
.done:
    ret
