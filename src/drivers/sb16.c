/* DESCRIPTION: E93 Sound Blaster Driver Source File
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
#include "isapnp.h"

#include <stddef.h>

// The ports of the card, from its base port
#define MIXER_INDEX         0x04
#define MIXER_DATA          0x05
#define DSP_RESET           0x06
#define DSP_READ            0x0A
#define DSP_WRITE           0x0C    // Bit 7 is set while the DSP is busy
#define DSP_READ_STATUS     0x0E    // Bit 7 is set when a byte can be read

// The DSP commands that are not in sb16_dsp_commands()
#define DSP_SET_TIME_CONSTANT 0x40  // Before 4.00
#define DSP_SET_OUTPUT_RATE 0x41    // 4.00 and later
#define DSP_SET_BLOCK_SIZE  0x48    // 2.00 and later, for the auto-initialize mode
#define DSP_OUTPUT_8BIT     0x14    // One block of 8-bit samples, on every DSP
#define DSP_SPEAKER_ON      0xD1
#define DSP_SPEAKER_OFF     0xD3
#define DSP_VERSION         0xE1
#define DSP_IRQ_REQUEST     0xF2    // Raises the IRQ as at the end of an 8-bit block

// The DSP gives this after its reset
#define DSP_READY           0xAA

// The waits for the DSP: tries, each after a short delay
#define WAIT_TRIES          100
#define WAIT_DELAY_US       10

// A block may end this much later than its length says
#define BLOCK_SPARE_MS      500

// The search for the IRQ and the DMA channel of the cards before the
// Sound Blaster 16: how long the IRQ of command F2h and the interrupt of
// a short transfer are waited for, and the samples of that transfer
#define PROBE_IRQ_MS        20
#define PROBE_DMA_MS        50
#define PROBE_SAMPLES       16
#define PROBE_RATE          22050

// What a Plug and Play card is given when it has no setting of its own
#define PNP_BASE            0x220
#define PNP_MPU_BASE        0x330
#define PNP_FM_BASE         0x388
#define PNP_IRQ             5
#define PNP_DMA8            1
#define PNP_DMA16           5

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

    // Before the Sound Blaster 16 every interrupt is of an 8-bit transfer
    if (!info.sb16)
    {
        port_byte_in((uint16_t) (info.base + 0x0E));
        interrupts_8bit++;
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

// The interrupt vector that the search for the IRQ saw first, or 0
static volatile uint32_t probed_vector = 0;

// It acknowledges the interrupt of the DSP at once: the BIOS of a PCI
// machine may have set the line to level-triggered (ELCR), and then it
// would come again and again while the DSP holds it
static void probe_interrupt(registers_struct_type * registers)
{
    port_byte_in((uint16_t) (info.base + DSP_READ_STATUS));

    if (probed_vector == 0)
    {
        probed_vector = registers->interrupt_no;
    }
}

// Waits up to the milliseconds for the probe handler, with the
// interrupts on
static boolean wait_probe(uint32_t ms)
{
    for (uint32_t i = 0; i < ms * 10 && probed_vector == 0; i++)
    {
        isa_delay_us(100);
    }

    return probed_vector != 0;
}

// The IRQ of a card before the Sound Blaster 16: the probe handler goes on
// each IRQ line that it can have and that has no handler, and command F2h
// makes the card raise its IRQ. Returns SB16_NONE if no line answers.
static uint8_t find_old_irq(void)
{
    uint8_t irq = SB16_NONE;
    boolean probed[SB16_OLD_IRQ_COUNT];

    probed_vector = 0;

    for (uint8_t i = 0; i < SB16_OLD_IRQ_COUNT; i++)
    {
        uint8_t vector = (uint8_t) (IRQ0 + sb16_irq_line(sb16_old_irqs[i]));

        probed[i] = get_interrupt_handler(vector) == 0;

        if (probed[i])
        {
            register_interrupt_handler(vector, probe_interrupt);
        }
    }

    if (sb16_dsp_write(info.base, DSP_IRQ_REQUEST))
    {
        wait_probe(PROBE_IRQ_MS);
    }

    // A read of the status port acknowledges the interrupt of the DSP
    port_byte_in((uint16_t) (info.base + DSP_READ_STATUS));

    for (uint8_t i = 0; i < SB16_OLD_IRQ_COUNT; i++)
    {
        uint8_t vector = (uint8_t) (IRQ0 + sb16_irq_line(sb16_old_irqs[i]));

        if (probed[i])
        {
            register_interrupt_handler(vector, 0);

            if (probed_vector == vector)
            {
                irq = sb16_old_irqs[i];
            }
        }
    }

    return irq;
}

// The 8-bit DMA channel of a card before the Sound Blaster 16, with its
// interrupt handler installed: a short transfer of silence on the right
// channel ends with an interrupt, and on a wrong one the DSP waits for
// the DMA until it is reset. Returns SB16_NONE if no channel works.
static uint8_t find_old_dma(void)
{
    uint8_t found = SB16_NONE;

    sb16_silence_fill(buffer, PROBE_SAMPLES, 8);

    for (uint8_t i = 0; i < SB16_OLD_DMA_COUNT && found == SB16_NONE; i++)
    {
        uint8_t channel = sb16_old_dmas[i];

        if (!sb16_dsp_reset(info.base) || !isa_dma_start(channel, (uint32_t) buffer, PROBE_SAMPLES, FALSE))
        {
            continue;
        }

        uint32_t seen = interrupts_8bit;
        const uint8_t start[5] = {
            DSP_SET_TIME_CONSTANT, sb16_time_constant(PROBE_RATE),
            DSP_OUTPUT_8BIT, (uint8_t) (PROBE_SAMPLES - 1), 0x00
        };

        boolean started = TRUE;

        for (uint8_t j = 0; j < sizeof(start) && started; j++)
        {
            started = sb16_dsp_write(info.base, start[j]);
        }

        for (uint32_t k = 0; started && k < PROBE_DMA_MS * 10 && interrupts_8bit == seen; k++)
        {
            isa_delay_us(100);
        }

        if (interrupts_8bit != seen)
        {
            found = channel;
        }

        isa_dma_stop(channel);
    }

    // A transfer that did not end is still waiting
    sb16_dsp_reset(info.base);
    return found;
}

// Activates the audio device of a Creative Plug and Play card that ISA
// Plug and Play found inactive. Returns its base port, or 0.
static uint16_t activate_pnp_card(void)
{
    struct isa_scan_result * scan = isa_scan();

    for (uint8_t i = 0; i < scan->pnp.card_count; i++)
    {
        struct isapnp_card * card = &scan->pnp.cards[i];

        for (uint8_t number = 0; number < card->device_count && number < ISAPNP_MAX_DEVICES; number++)
        {
            struct isapnp_device * device = &card->devices[number];

            if (!sb16_pnp_audio_id(device->id) || device->active)
            {
                continue;
            }

            struct isapnp_device settings = *device;

            settings.io[0] = (settings.io[0] != 0) ? settings.io[0] : PNP_BASE;
            settings.io[1] = (settings.io[1] != 0) ? settings.io[1] : PNP_MPU_BASE;
            settings.io[2] = (settings.io[2] != 0) ? settings.io[2] : PNP_FM_BASE;
            settings.irq[0] = (settings.irq[0] != 0) ? settings.irq[0] : PNP_IRQ;
            settings.dma[0] = (settings.dma[0] != ISAPNP_NO_DMA) ? settings.dma[0] : PNP_DMA8;
            settings.dma[1] = (settings.dma[1] != ISAPNP_NO_DMA) ? settings.dma[1] : PNP_DMA16;

            isa_pnp_activate(card, number, &settings);
            info.pnp_csn = card->csn;
            return settings.io[0];
        }
    }

    return 0;
}

uint8_t sb16_init(void)
{
    info.found = FALSE;
    info.sb16 = FALSE;
    info.mixer = FALSE;
    info.irq_probed = FALSE;
    info.pnp_csn = 0;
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
        uint16_t base = activate_pnp_card();

        // The card may need a moment after its activation
        for (uint8_t i = 0; base != 0 && i < 10 && !info.found; i++)
        {
            info.found = sb16_dsp_reset(base);
            info.base = base;

            if (!info.found)
            {
                isa_delay_us(1000);
            }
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

    info.sb16 = info.dsp_major >= SB16_DSP_SB16;
    info.mixer = info.dsp_major >= SB16_DSP_PRO;

    if (info.sb16)
    {
        info.irq = sb16_decode_irq(sb16_mixer_read_at(info.base, SB16_MIXER_IRQ));

        uint8_t dma_bits = sb16_mixer_read_at(info.base, SB16_MIXER_DMA);

        info.dma8 = sb16_decode_dma8(dma_bits);
        info.dma16 = sb16_decode_dma16(dma_bits);
    }

    uint32_t offset = isa_dma_place((uint32_t) dma_area, sizeof(dma_area), SB16_BUFFER_SIZE);

    if (offset != ISA_DMA_NO_PLACE && isa_dma16_buffer_ok((uint32_t) dma_area + offset, SB16_BUFFER_SIZE))
    {
        buffer = (uint8_t *) dma_area + offset;
        info.buffer = (uint32_t) buffer;
    }

    if (!info.sb16)
    {
        info.irq_probed = TRUE;
        info.irq = find_old_irq();
    }

    if (info.irq != SB16_NONE)
    {
        register_interrupt_handler((uint8_t) (IRQ0 + sb16_irq_line(info.irq)), sb16_interrupt);
    }

    if (!info.sb16 && info.irq != SB16_NONE && buffer != NULL)
    {
        info.dma8 = find_old_dma();
    }

    interrupts_8bit = 0;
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
    if (!info.found)
    {
        return SB16_ERROR_NOT_FOUND;
    }

    if (bits == 16 && !info.sb16)
    {
        return SB16_ERROR_NOT_SB16;
    }

    struct sb16_commands commands;

    if (!sb16_format_ok(info.dsp_major, bits, rate) || !sb16_dsp_commands(info.dsp_major, bits, &commands))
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

    // DSP 4.xx: the rate goes high byte first; the length of a block (in
    // samples, less one) low byte first. Before it: the time constant, and
    // in the auto-initialize mode the block length with its own command.
    // The speaker goes on first: on a DSP 1.xx command D1h stops a transfer.
    uint8_t start[9];
    uint8_t count = 0;

    start[count++] = DSP_SPEAKER_ON;

    if (info.sb16)
    {
        start[count++] = DSP_SET_OUTPUT_RATE;
        start[count++] = (uint8_t) (rate >> 8);
        start[count++] = (uint8_t) (rate & 0xFF);
        start[count++] = commands.start;
        start[count++] = commands.mode;
    }
    else
    {
        start[count++] = DSP_SET_TIME_CONSTANT;
        start[count++] = sb16_time_constant(rate);
        start[count++] = commands.auto_init ? DSP_SET_BLOCK_SIZE : commands.start;
    }

    start[count++] = (uint8_t) (length & 0xFF);
    start[count++] = (uint8_t) (length >> 8);

    if (!info.sb16 && commands.auto_init)
    {
        start[count++] = commands.start;
    }

    uint8_t result = dsp_write_all(start, count) ? SB16_OK : SB16_ERROR_DSP;

    // In the auto-initialize mode the DSP goes on until it is told to stop
    // at the end of the block that it is playing
    if (result == SB16_OK && commands.auto_init && transfer.blocks == 1 &&
        !sb16_dsp_write(info.base, commands.exit_auto))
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

        if (commands.auto_init && played == transfer.blocks - 1 && !sb16_dsp_write(info.base, commands.exit_auto))
        {
            result = SB16_ERROR_DSP;
            break;
        }

        // Block by block, the next one starts now; the DMA channel goes on
        // to the other half of the buffer by itself
        const uint8_t next[3] = { commands.start, (uint8_t) (length & 0xFF), (uint8_t) (length >> 8) };

        if (!commands.auto_init && !dsp_write_all(next, sizeof(next)))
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
