/* DESCRIPTION: E93 Real Mode Call Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef REALMODE_H
#define REALMODE_H

#include <stdint.h>

// BIOS calls from protected mode: the CPU goes to real mode, makes the
// software interrupt and comes back (realmode_call.asm).
//
// The call uses conventional memory from 0x600 up to 0x2000, which E93
// does not use otherwise: below it are the interrupt vector table and the
// BIOS data area (up to 0x500, and 0x500-0x5FF is left alone too), above
// it is the memory that the boot loader may have put the Multiboot
// information and the command line in. They are read before the first
// call anyway (shell_main() reads them before display_init()).
#define REALMODE_CODE_ADDRESS    0x0600  // The 16-bit code, at most 512 bytes
#define REALMODE_DATA_ADDRESS    0x0800  // The registers and the kernel's GDTR
#define REALMODE_BUFFER_ADDRESS  0x0A00  // Data given to or by the BIOS (ES:DI)
#define REALMODE_BUFFER_SIZE     0x0400
#define REALMODE_STACK_TOP       0x2000  // The stack, down to 0x0E00 (4.5 KB)

// The registers given to the BIOS, and what it gives back. The flags are
// only given back (bit 0 is the carry flag).
struct realmode_registers
{
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
    uint32_t esi;
    uint32_t edi;
    uint32_t ebp;
    uint16_t ds;
    uint16_t es;
    uint16_t flags;
} __attribute__((packed));

#define REALMODE_FLAG_CARRY 0x0001

// Makes the software interrupt in real mode with the registers and writes
// the registers that the BIOS gave back to them. While the BIOS runs, only
// the timer, the cascade and the real-time clock IRQs are on, which BIOS
// delays may use; they go to the BIOS's handlers through the real mode
// vectors of E93's IRQ numbers (20h-2Fh), which point there meanwhile.
// The other IRQs wait in the PICs until the masks are set back.
void realmode_interrupt(uint8_t number, struct realmode_registers * registers);

// The buffer at REALMODE_BUFFER_ADDRESS
uint8_t * realmode_buffer(void);

// Reads bytes of physical memory below 1 MB, such as a string that a BIOS
// far pointer points to
void realmode_read(uint32_t address, uint8_t * destination, uint32_t size);

#endif
