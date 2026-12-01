/* DESCRIPTION: E93 ISA DMA Controller Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "isa_dma.h"

#include "../cpu/ports.h"
#include "isa_decode.h"

// The registers of the two 8237s. Each channel has an address and a count
// register, which take their low byte and then their high byte, as the
// flip-flop says: on the first 8237 (channels 0-3) at 2 * n and 2 * n + 1,
// on the second (channels 4-7, n = channel - 4) at C0h + 4 * n and
// C2h + 4 * n. The registers of the second one are at even ports, as it
// is on the high byte of the 16-bit ISA bus.
#define DMA1_SINGLE_MASK     0x0A    // Bit 2 sets the mask of the channel in bits 1-0
#define DMA1_MODE            0x0B
#define DMA1_CLEAR_FLIP_FLOP 0x0C
#define DMA2_SINGLE_MASK     0xD4
#define DMA2_MODE            0xD6
#define DMA2_CLEAR_FLIP_FLOP 0xD8

#define DMA_MASK_ON         0x04
#define DMA_MODE_SINGLE     0x40    // Bits 7-6: single transfer; address increment
#define DMA_MODE_AUTO_INIT  0x10    // Bit 4: start again at the end
#define DMA_MODE_TO_MEMORY  0x04    // Bits 3-2: 01 is a write transfer (to the memory)
#define DMA_MODE_TO_DEVICE  0x08    // 10 is a read transfer (from the memory)

// The page registers (address bits 23-16) of channels 0-7; channel 4 has none
static const uint16_t page_ports[8] = { 0x87, 0x83, 0x81, 0x82, 0, 0x8B, 0x89, 0x8A };

// The ports of a channel
struct dma_ports
{
    uint16_t address;
    uint16_t count;
    uint16_t page;
    uint16_t mask;
    uint16_t mode;
    uint16_t flip_flop;
    uint8_t number;         // The channel's number on its 8237 (0-3)
};

static boolean channel_ports(uint8_t channel, struct dma_ports * ports)
{
    if (channel > 7 || channel == 4)
    {
        return FALSE;
    }

    ports->number = channel & 0x03;
    ports->page = page_ports[channel];

    if (channel < 4)
    {
        ports->address = (uint16_t) (channel * 2);
        ports->count = (uint16_t) (channel * 2 + 1);
        ports->mask = DMA1_SINGLE_MASK;
        ports->mode = DMA1_MODE;
        ports->flip_flop = DMA1_CLEAR_FLIP_FLOP;
    }
    else
    {
        ports->address = (uint16_t) (0xC0 + ports->number * 4);
        ports->count = (uint16_t) (0xC2 + ports->number * 4);
        ports->mask = DMA2_SINGLE_MASK;
        ports->mode = DMA2_MODE;
        ports->flip_flop = DMA2_CLEAR_FLIP_FLOP;
    }

    return TRUE;
}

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

static boolean start(uint8_t channel, uint32_t address, uint32_t size, uint8_t mode)
{
    struct dma_ports ports;

    if (!channel_ports(channel, &ports))
    {
        return FALSE;
    }

    isa_dma_stop(channel);

    boolean wide = channel > 4;

    if (wide ? !isa_dma16_buffer_ok(address, size) : !isa_dma_buffer_ok(address, size))
    {
        return FALSE;
    }

    // A 16-bit channel counts words from a word address; its page
    // register gives the address bits 23-17, and the word address bits 16-1
    uint32_t first = wide ? (address >> 1) : address;
    uint32_t count = (wide ? size / 2 : size) - 1;
    uint32_t eflags = interrupts_off();

    port_byte_out(ports.mode, (uint8_t) (mode | ports.number));
    port_byte_out(ports.flip_flop, 0);
    port_byte_out(ports.address, (uint8_t) (first & 0xFF));
    port_byte_out(ports.address, (uint8_t) ((first >> 8) & 0xFF));
    port_byte_out(ports.page, (uint8_t) ((address >> 16) & 0xFF));
    port_byte_out(ports.flip_flop, 0);
    port_byte_out(ports.count, (uint8_t) (count & 0xFF));
    port_byte_out(ports.count, (uint8_t) ((count >> 8) & 0xFF));
    port_byte_out(ports.mask, ports.number);    // Unmask
    interrupts_restore(eflags);

    return TRUE;
}

boolean isa_dma_start(uint8_t channel, uint32_t address, uint32_t size, boolean to_memory)
{
    return start(channel, address, size,
                 (uint8_t) (DMA_MODE_SINGLE | (to_memory ? DMA_MODE_TO_MEMORY : DMA_MODE_TO_DEVICE)));
}

boolean isa_dma_start_auto(uint8_t channel, uint32_t address, uint32_t size, boolean to_memory)
{
    return start(channel, address, size,
                 (uint8_t) (DMA_MODE_SINGLE | DMA_MODE_AUTO_INIT |
                            (to_memory ? DMA_MODE_TO_MEMORY : DMA_MODE_TO_DEVICE)));
}

void isa_dma_stop(uint8_t channel)
{
    struct dma_ports ports;

    if (channel_ports(channel, &ports))
    {
        port_byte_out(ports.mask, (uint8_t) (DMA_MASK_ON | ports.number));
    }
}

uint16_t isa_dma_count(uint8_t channel)
{
    struct dma_ports ports;

    if (!channel_ports(channel, &ports))
    {
        return 0;
    }

    uint32_t eflags = interrupts_off();

    port_byte_out(ports.flip_flop, 0);

    uint8_t low = port_byte_in(ports.count);
    uint8_t high = port_byte_in(ports.count);

    interrupts_restore(eflags);
    return (uint16_t) ((high << 8) | low);
}
