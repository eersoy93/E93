/* DESCRIPTION: E93 Sound Blaster 16 Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "sb16.h"

#include "../cpu/isr.h"
#include "../cpu/ports.h"
#include "../cpu/timer.h"
#include "../libc/function.h"
#include "isa.h"
#include "isa_decode.h"
#include "isa_dma.h"

#include <stddef.h>

// The ports of the card, from its base port
#define MIXER_INDEX         0x04
#define MIXER_DATA          0x05
#define DSP_RESET           0x06
#define DSP_READ            0x0A
#define DSP_WRITE           0x0C    // Bit 7 is set while the DSP is busy
#define DSP_READ_STATUS     0x0E    // Bit 7 is set when a byte can be read

// The DSP commands that are not in sb16_output_commands()
#define DSP_SET_OUTPUT_RATE 0x41
#define DSP_SPEAKER_ON      0xD1
#define DSP_SPEAKER_OFF     0xD3
#define DSP_VERSION         0xE1

// The DSP gives this after its reset
#define DSP_READY           0xAA

// The waits for the DSP: tries, each after a short delay
#define WAIT_TRIES          100
#define WAIT_DELAY_US       10

// A block may end this much later than its length says
#define BLOCK_SPARE_MS      500

// Milliseconds in timer ticks, rounded up, and one more for the tick
// that is going on
#define TICKS(ms)           ((((ms) * TIMER_FREQUENCY + 999) / 1000) + 1)

const uint16_t sb16_ports[SB16_PORT_COUNT] = { 0x220, 0x240, 0x260, 0x280 };

static struct sb16_info info;

// The DMA buffer, which ISA DMA reads. It is placed in an area twice as
// large, where a part of it never crosses a 64 KB boundary; the area is
// of 16-bit words, so that the part is at an even address for a 16-bit
// channel, which then never crosses a 128 KB boundary either. The kernel
// is loaded at 1 MB, so the area is below 16 MB.
static uint16_t dma_area[SB16_BUFFER_SIZE];
static uint8_t * buffer = NULL;

static volatile uint32_t interrupts_8bit = 0;
static volatile uint32_t interrupts_16bit = 0;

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

boolean sb16_dsp_read(uint16_t base, uint8_t * value)
{
    for (uint16_t i = 0; i < WAIT_TRIES; i++)
    {
        if (port_byte_in((uint16_t) (base + DSP_READ_STATUS)) & 0x80)
        {
            *value = port_byte_in((uint16_t) (base + DSP_READ));
            return TRUE;
        }

        isa_delay_us(WAIT_DELAY_US);
    }

    return FALSE;
}

boolean sb16_dsp_write(uint16_t base, uint8_t value)
{
    for (uint16_t i = 0; i < WAIT_TRIES; i++)
    {
        if ((port_byte_in((uint16_t) (base + DSP_WRITE)) & 0x80) == 0)
        {
            port_byte_out((uint16_t) (base + DSP_WRITE), value);
            return TRUE;
        }

        isa_delay_us(WAIT_DELAY_US);
    }

    return FALSE;
}

boolean sb16_dsp_reset(uint16_t base)
{
    // Nothing at the ports reads FFh from both status ports
    if (port_byte_in((uint16_t) (base + DSP_WRITE)) == 0xFF &&
        port_byte_in((uint16_t) (base + DSP_READ_STATUS)) == 0xFF)
    {
        return FALSE;
    }

    // A 1 for at least 3 microseconds and then a 0 reset the DSP
    port_byte_out((uint16_t) (base + DSP_RESET), 1);
    isa_delay_us(5);
    port_byte_out((uint16_t) (base + DSP_RESET), 0);

    uint8_t value = 0;

    return sb16_dsp_read(base, &value) && value == DSP_READY;
}

// The index and the data port are used one after the other, so that the
// interrupt handler cannot come between them
uint8_t sb16_mixer_read_at(uint16_t base, uint8_t reg)
{
    uint32_t eflags = interrupts_off();

    port_byte_out((uint16_t) (base + MIXER_INDEX), reg);

    uint8_t value = port_byte_in((uint16_t) (base + MIXER_DATA));

    interrupts_restore(eflags);
    return value;
}

uint8_t sb16_mixer_read(uint8_t reg)
{
    return info.found ? sb16_mixer_read_at(info.base, reg) : 0xFF;
}

// The interrupt of the card: its mixer tells which transfer it is for,
// and a read of that transfer's port acknowledges it
static void sb16_interrupt(registers_struct_type * registers)
{
    UNUSED(registers);

    if (!info.sb16)
    {
        return;
    }

    uint8_t status = sb16_mixer_read_at(info.base, SB16_MIXER_STATUS);

    if (status & SB16_STATUS_8BIT)
    {
        port_byte_in((uint16_t) (info.base + 0x0E));
        interrupts_8bit++;
    }

    if (status & SB16_STATUS_16BIT)
    {
        port_byte_in((uint16_t) (info.base + 0x0F));
        interrupts_16bit++;
    }
}

uint8_t sb16_init(void)
{
    info.found = FALSE;
    info.sb16 = FALSE;
    info.irq = SB16_NONE;
    info.dma8 = SB16_NONE;
    info.dma16 = SB16_NONE;
    info.buffer = 0;

    for (uint8_t i = 0; i < SB16_PORT_COUNT && !info.found; i++)
    {
        if (sb16_dsp_reset(sb16_ports[i]))
        {
            info.found = TRUE;
            info.base = sb16_ports[i];
        }
    }

    if (!info.found)
    {
        return SB16_ERROR_NOT_FOUND;
    }

    if (!sb16_dsp_write(info.base, DSP_VERSION) || !sb16_dsp_read(info.base, &info.dsp_major) ||
        !sb16_dsp_read(info.base, &info.dsp_minor))
    {
        info.dsp_major = 0;
        info.dsp_minor = 0;
    }

    if (info.dsp_major < 4)
    {
        return SB16_ERROR_NOT_SB16;
    }

    info.sb16 = TRUE;
    info.irq = sb16_decode_irq(sb16_mixer_read_at(info.base, SB16_MIXER_IRQ));

    uint8_t dma_bits = sb16_mixer_read_at(info.base, SB16_MIXER_DMA);

    info.dma8 = sb16_decode_dma8(dma_bits);
    info.dma16 = sb16_decode_dma16(dma_bits);

    uint32_t offset = isa_dma_place((uint32_t) dma_area, sizeof(dma_area), SB16_BUFFER_SIZE);

    if (offset != ISA_DMA_NO_PLACE && isa_dma16_buffer_ok((uint32_t) dma_area + offset, SB16_BUFFER_SIZE))
    {
        buffer = (uint8_t *) dma_area + offset;
        info.buffer = (uint32_t) buffer;
    }

    if (info.irq != SB16_NONE)
    {
        register_interrupt_handler((uint8_t) (IRQ0 + sb16_irq_line(info.irq)), sb16_interrupt);
    }

    return SB16_OK;
}

const struct sb16_info * sb16_get_info(void)
{
    return &info;
}

uint32_t sb16_interrupts(uint8_t bits)
{
    return (bits == 16) ? interrupts_16bit : interrupts_8bit;
}

// Waits until the counter is past seen. The test of the counter and the
// HLT are done with the interrupts off up to the HLT, so that an
// interrupt between them is not slept through. Returns FALSE after the
// ticks.
static boolean wait_interrupt(volatile uint32_t * counter, uint32_t seen, uint32_t ticks)
{
    uint32_t start = timer_get_ticks();

    while (1)
    {
        asm volatile("cli" : : : "memory");

        if (*counter != seen)
        {
            asm volatile("sti" : : : "memory");
            return TRUE;
        }

        if ((uint32_t) (timer_get_ticks() - start) >= ticks)
        {
            asm volatile("sti" : : : "memory");
            return FALSE;
        }

        // STI takes effect after the next instruction, so no interrupt
        // comes between it and HLT
        asm volatile("sti\n\thlt" : : : "memory");
    }
}

// What a transfer plays
struct transfer
{
    uint8_t bits;
    uint32_t samples;           // All of them
    uint32_t block_samples;     // In a half of the buffer
    uint32_t blocks;
    sb16_fill_function fill;
    void * context;
};

// Writes the block to its half of the buffer: the even blocks go to the
// first half, the odd ones to the second. The blocks after the last one
// are silent.
static void fill_block(struct transfer * transfer, uint32_t block)
{
    uint8_t * half = buffer + (block % 2) * (SB16_BUFFER_SIZE / 2);
    uint32_t count = 0;

    if (block < transfer->blocks)
    {
        uint32_t first = block * transfer->block_samples;

        count = transfer->samples - first;

        if (count > transfer->block_samples)
        {
            count = transfer->block_samples;
        }

        transfer->fill(transfer->context, half, count);
    }

    if (count < transfer->block_samples)
    {
        sb16_silence_fill(half + count * (transfer->bits / 8u), transfer->block_samples - count, transfer->bits);
    }
}

static boolean dsp_write_all(const uint8_t * bytes, uint8_t count)
{
    for (uint8_t i = 0; i < count; i++)
    {
        if (!sb16_dsp_write(info.base, bytes[i]))
        {
            return FALSE;
        }
    }

    return TRUE;
}

uint8_t sb16_play(uint8_t bits, uint32_t rate, uint32_t samples, sb16_fill_function fill, void * context)
{
    if (!info.sb16)
    {
        return info.found ? SB16_ERROR_NOT_SB16 : SB16_ERROR_NOT_FOUND;
    }

    struct sb16_commands commands;

    if (!sb16_format_ok(bits, rate) || !sb16_output_commands(bits, TRUE, &commands))
    {
        return SB16_ERROR_FORMAT;
    }

    if (info.irq == SB16_NONE)
    {
        return SB16_ERROR_NO_IRQ;
    }

    uint8_t channel = (bits == 16) ? info.dma16 : info.dma8;

    if (channel == SB16_NONE)
    {
        return SB16_ERROR_NO_DMA;
    }

    if (buffer == NULL)
    {
        return SB16_ERROR_DMA_BUFFER;
    }

    if (samples == 0)
    {
        return SB16_OK;
    }

    struct transfer transfer = {
        .bits = bits,
        .samples = samples,
        .block_samples = sb16_block_samples(SB16_BUFFER_SIZE, bits),
        .fill = fill,
        .context = context
    };

    transfer.blocks = sb16_block_count(samples, transfer.block_samples);
    fill_block(&transfer, 0);
    fill_block(&transfer, 1);

    if (!sb16_dsp_reset(info.base))
    {
        return SB16_ERROR_DSP;
    }

    if (!isa_dma_start_auto(channel, (uint32_t) buffer, SB16_BUFFER_SIZE, FALSE))
    {
        return SB16_ERROR_DMA_BUFFER;
    }

    volatile uint32_t * counter = (bits == 16) ? &interrupts_16bit : &interrupts_8bit;
    uint32_t seen = *counter;
    uint32_t ticks = TICKS(sb16_block_ms(transfer.block_samples, rate) + BLOCK_SPARE_MS);
    uint16_t length = (uint16_t) (transfer.block_samples - 1);

    // The rate goes high byte first; the length of a block (in samples,
    // less one) low byte first
    const uint8_t start[8] = {
        DSP_SPEAKER_ON,
        DSP_SET_OUTPUT_RATE, (uint8_t) (rate >> 8), (uint8_t) (rate & 0xFF),
        commands.start, commands.mode, (uint8_t) (length & 0xFF), (uint8_t) (length >> 8)
    };

    uint8_t result = dsp_write_all(start, sizeof(start)) ? SB16_OK : SB16_ERROR_DSP;

    // In the auto-initialize mode the DSP goes on until it is told to stop
    // at the end of the block that it is playing
    if (result == SB16_OK && transfer.blocks == 1 && !sb16_dsp_write(info.base, commands.exit_auto))
    {
        result = SB16_ERROR_DSP;
    }

    // Each interrupt ends a block. Then the DSP plays the other half of
    // the buffer, and the half that was played gets the block after it.
    for (uint32_t played = 0; result == SB16_OK && played < transfer.blocks;)
    {
        if (!wait_interrupt(counter, seen, ticks))
        {
            result = SB16_ERROR_NO_INTERRUPT;
            break;
        }

        seen++;
        played++;

        if (played == transfer.blocks)
        {
            break;
        }

        if (played == transfer.blocks - 1 && !sb16_dsp_write(info.base, commands.exit_auto))
        {
            result = SB16_ERROR_DSP;
            break;
        }

        fill_block(&transfer, played + 1);
    }

    sb16_dsp_write(info.base, commands.pause);
    sb16_dsp_write(info.base, DSP_SPEAKER_OFF);
    isa_dma_stop(channel);

    // A transfer that went wrong may still be going on
    if (result != SB16_OK)
    {
        sb16_dsp_reset(info.base);
    }

    return result;
}
