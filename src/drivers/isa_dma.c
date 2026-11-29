/* DESCRIPTION: E93 ISA DMA Controller Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "isa_dma.h"

#include "../cpu/ports.h"
#include "isa_decode.h"

// The registers of the first 8237 (channels 0-3). Each channel has an
// address and a count register at 2 * channel and 2 * channel + 1, which
// take their low byte and then their high byte, as the flip-flop says.
#define DMA_SINGLE_MASK     0x0A    // Bit 2 sets the mask of the channel in bits 1-0
#define DMA_MODE            0x0B
#define DMA_CLEAR_FLIP_FLOP 0x0C

#define DMA_MASK_ON         0x04
#define DMA_MODE_SINGLE     0x40    // Bits 7-6: single transfer; address increment, no auto-initialization
#define DMA_MODE_TO_MEMORY  0x04    // Bits 3-2: 01 is a write transfer (to the memory)
#define DMA_MODE_TO_DEVICE  0x08    // 10 is a read transfer (from the memory)

// The page registers (address bits 23-16) of channels 0-3
static const uint16_t page_ports[4] = { 0x87, 0x83, 0x81, 0x82 };

// The flip-flop is shared by all the registers, so the setup is done with
// the interrupts off
static uint32_t interrupts_off(void)
{
    uint32_t eflags;

    asm volatile("pushfl\n\tpopl %0\n\tcli" : "=r"(eflags) : : "memory");
    return eflags;
}

static void interrupts_restore(uint32_t eflags)
{
    if (eflags & 0x200)
    {
        asm volatile("sti" : : : "memory");
    }
}

boolean isa_dma_start(uint8_t channel, uint32_t address, uint32_t size, boolean to_memory)
{
    if (channel > 3)
    {
        return FALSE;
    }

    isa_dma_stop(channel);

    if (!isa_dma_buffer_ok(address, size))
    {
        return FALSE;
    }

    uint16_t address_port = (uint16_t) (channel * 2);
    uint16_t count_port = (uint16_t) (channel * 2 + 1);
    uint32_t count = size - 1;
    uint32_t eflags = interrupts_off();

    port_byte_out(DMA_MODE, (uint8_t) (DMA_MODE_SINGLE | (to_memory ? DMA_MODE_TO_MEMORY : DMA_MODE_TO_DEVICE) |
                                       channel));
    port_byte_out(DMA_CLEAR_FLIP_FLOP, 0);
    port_byte_out(address_port, (uint8_t) (address & 0xFF));
    port_byte_out(address_port, (uint8_t) ((address >> 8) & 0xFF));
    port_byte_out(page_ports[channel], (uint8_t) ((address >> 16) & 0xFF));
    port_byte_out(DMA_CLEAR_FLIP_FLOP, 0);
    port_byte_out(count_port, (uint8_t) (count & 0xFF));
    port_byte_out(count_port, (uint8_t) ((count >> 8) & 0xFF));
    port_byte_out(DMA_SINGLE_MASK, channel);    // Unmask
    interrupts_restore(eflags);

    return TRUE;
}

void isa_dma_stop(uint8_t channel)
{
    if (channel <= 3)
    {
        port_byte_out(DMA_SINGLE_MASK, (uint8_t) (DMA_MASK_ON | channel));
    }
}

uint16_t isa_dma_count(uint8_t channel)
{
    if (channel > 3)
    {
        return 0;
    }

    uint32_t eflags = interrupts_off();

    port_byte_out(DMA_CLEAR_FLIP_FLOP, 0);

    uint8_t low = port_byte_in((uint16_t) (channel * 2 + 1));
    uint8_t high = port_byte_in((uint16_t) (channel * 2 + 1));

    interrupts_restore(eflags);
    return (uint16_t) ((high << 8) | low);
}
