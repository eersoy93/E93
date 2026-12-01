/* DESCRIPTION: E93 Real Mode Call Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "realmode.h"

#include "ports.h"

#include <stdint.h>

// The masks of the 8259A interrupt controllers
#define PIC_MASTER_DATA     0x21
#define PIC_SLAVE_DATA      0xA1

// While the BIOS runs: IRQ 0 (timer) and IRQ 2 (cascade) on the master,
// IRQ 8 (real-time clock) on the slave; a set bit masks an IRQ. The other
// IRQs wait in the controllers until E93 gets them afterwards.
#define PIC_BIOS_MASTER_MASK  0xFA
#define PIC_BIOS_SLAVE_MASK   0xFE

// The interrupt vectors of IRQ 0 and IRQ 8: the BIOS's, and E93's (isr.c)
#define BIOS_MASTER_VECTOR  0x08
#define BIOS_SLAVE_VECTOR   0x70
#define E93_MASTER_VECTOR   0x20
#define E93_SLAVE_VECTOR    0x28

// Defined in realmode_call.asm
extern void realmode_call(uint32_t interrupt_number);

// Returns a pointer to low physical memory. The address goes through an
// empty asm statement, so that GCC does not take the first page for a
// null pointer and warn about the accesses.
static uint8_t * low_memory(uint32_t address)
{
    asm("" : "+r"(address));
    return (uint8_t *) address;
}

void realmode_interrupt(uint8_t number, struct realmode_registers * registers)
{
    uint32_t eflags;

    asm volatile("pushfl\n\tpopl %0\n\tcli" : "=r"(eflags) : : "memory");

    uint8_t * data = low_memory(REALMODE_DATA_ADDRESS);
    uint8_t * source = (uint8_t *) registers;

    for (uint32_t i = 0; i < sizeof(struct realmode_registers); i++)
    {
        data[i] = source[i];
    }

    // The PICs keep E93's vectors (20h-2Fh), which the BIOS does not use;
    // while the BIOS runs, these real mode vectors point to its IRQ
    // handlers (08h-0Fh and 70h-77h). Programming the PICs again would
    // lose the IRQs that wait in them, such as one of the keyboard.
    // Before isr_install() the PICs still have the BIOS's vectors, and
    // the copies are not used.
    volatile uint32_t * vectors = (volatile uint32_t *) low_memory(0);
    uint32_t saved_vectors[16];

    for (uint8_t i = 0; i < 8; i++)
    {
        saved_vectors[i] = vectors[E93_MASTER_VECTOR + i];
        saved_vectors[8 + i] = vectors[E93_SLAVE_VECTOR + i];
        vectors[E93_MASTER_VECTOR + i] = vectors[BIOS_MASTER_VECTOR + i];
        vectors[E93_SLAVE_VECTOR + i] = vectors[BIOS_SLAVE_VECTOR + i];
    }

    uint8_t master_mask = port_byte_in(PIC_MASTER_DATA);
    uint8_t slave_mask = port_byte_in(PIC_SLAVE_DATA);

    port_byte_out(PIC_MASTER_DATA, PIC_BIOS_MASTER_MASK);
    port_byte_out(PIC_SLAVE_DATA, PIC_BIOS_SLAVE_MASK);
    realmode_call(number);
    port_byte_out(PIC_MASTER_DATA, master_mask);
    port_byte_out(PIC_SLAVE_DATA, slave_mask);

    for (uint8_t i = 0; i < 8; i++)
    {
        vectors[E93_MASTER_VECTOR + i] = saved_vectors[i];
        vectors[E93_SLAVE_VECTOR + i] = saved_vectors[8 + i];
    }

    for (uint32_t i = 0; i < sizeof(struct realmode_registers); i++)
    {
        source[i] = data[i];
    }

    if (eflags & 0x200)
    {
        asm volatile("sti" : : : "memory");
    }
}

uint8_t * realmode_buffer(void)
{
    return low_memory(REALMODE_BUFFER_ADDRESS);
}

void realmode_read(uint32_t address, uint8_t * destination, uint32_t size)
{
    uint8_t * memory = low_memory(address);

    for (uint32_t i = 0; i < size; i++)
    {
        destination[i] = memory[i];
    }
}
