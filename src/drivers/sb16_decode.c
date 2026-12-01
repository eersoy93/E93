/* DESCRIPTION: E93 Sound Blaster Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "sb16_decode.h"

// The DSP 4.xx transfer commands: bit 3 is set for input, bit 2 for the
// auto-initialize mode and bit 1 for the FIFO
#define COMMAND_16BIT       0xB0
#define COMMAND_8BIT        0xC0
#define COMMAND_AUTO_INIT   0x04
#define COMMAND_FIFO        0x02

// The mode byte: bit 4 for signed samples, bit 5 for stereo
#define MODE_SIGNED         0x10

// The 8-bit output commands of the DSPs before 4.00, and the ones that
// end the auto-initialize mode and pause an 8-bit transfer
#define COMMAND_OLD_SINGLE  0x14
#define COMMAND_OLD_AUTO    0x1C
#define COMMAND_EXIT_AUTO8  0xDA
#define COMMAND_PAUSE8      0xD0

// The IRQs and DMA channels of the jumpers of the Sound Blaster 1.x, 2.0
// and Pro: IRQ 2, 3, 5 and 7 on the first ones, 2, 5, 7 and 10 on the
// Pro; DMA 1 on all of them, 0 and 3 on the Pro too. IRQ 7 comes last, as
// a PIC may give a spurious IRQ 7.
const uint8_t sb16_old_irqs[SB16_OLD_IRQ_COUNT] = { 5, 2, 10, 3, 7 };
const uint8_t sb16_old_dmas[SB16_OLD_DMA_COUNT] = { 1, 3, 0 };

// The value of the lowest set bit among the first count bits, from the
// table of the values of the bits
static uint8_t lowest_setting(uint8_t bits, const uint8_t * values, uint8_t count)
{
    for (uint8_t i = 0; i < count; i++)
    {
        if ((bits & (1 << i)) && values[i] != SB16_NONE)
        {
            return values[i];
        }
    }

    return SB16_NONE;
}

uint8_t sb16_decode_irq(uint8_t bits)
{
    static const uint8_t irqs[4] = { 2, 5, 7, 10 };

    return lowest_setting(bits, irqs, 4);
}

uint8_t sb16_decode_dma8(uint8_t bits)
{
    static const uint8_t channels[4] = { 0, 1, SB16_NONE, 3 };

    return lowest_setting(bits, channels, 4);
}

uint8_t sb16_decode_dma16(uint8_t bits)
{
    // Bits 5-7; bit 4 is not a channel (4 is the cascade of the 8237s)
    static const uint8_t channels[3] = { 5, 6, 7 };

    return lowest_setting((uint8_t) (bits >> 5), channels, 3);
}

uint8_t sb16_irq_line(uint8_t irq)
{
    return (irq == 2) ? 9 : irq;
}

uint8_t sb16_volume_percent(uint8_t value, uint8_t bits)
{
    if (bits == 0 || bits > 8)
    {
        return 0;
    }

    uint32_t level = (uint32_t) value >> (8 - bits);
    uint32_t top = (1u << bits) - 1;

    return (uint8_t) ((level * 100 + top / 2) / top);
}

boolean sb16_output_commands(uint8_t bits, boolean auto_init, struct sb16_commands * commands)
{
    uint8_t extra = (uint8_t) (COMMAND_FIFO | (auto_init ? COMMAND_AUTO_INIT : 0));

    commands->has_mode = TRUE;
    commands->auto_init = auto_init;

    if (bits == 8)
    {
        commands->start = (uint8_t) (COMMAND_8BIT | extra);
        commands->mode = 0;             // Mono, unsigned
        commands->exit_auto = COMMAND_EXIT_AUTO8;
        commands->pause = COMMAND_PAUSE8;
        commands->ack_offset = 0x0E;
        commands->status_bit = SB16_STATUS_8BIT;
        return TRUE;
    }

    if (bits == 16)
    {
        commands->start = (uint8_t) (COMMAND_16BIT | extra);
        commands->mode = MODE_SIGNED;   // Mono, signed
        commands->exit_auto = 0xD9;
        commands->pause = 0xD5;
        commands->ack_offset = 0x0F;
        commands->status_bit = SB16_STATUS_16BIT;
        return TRUE;
    }

    return FALSE;
}

boolean sb16_dsp_commands(uint8_t dsp_major, uint8_t bits, struct sb16_commands * commands)
{
    if (dsp_major >= SB16_DSP_SB16)
    {
        return sb16_output_commands(bits, TRUE, commands);
    }

    if (bits != 8)
    {
        return FALSE;
    }

    commands->has_mode = FALSE;
    commands->auto_init = dsp_major >= SB16_DSP_AUTO_INIT;
    commands->start = commands->auto_init ? COMMAND_OLD_AUTO : COMMAND_OLD_SINGLE;
    commands->mode = 0;
    commands->exit_auto = COMMAND_EXIT_AUTO8;
    commands->pause = COMMAND_PAUSE8;
    commands->ack_offset = 0x0E;
    commands->status_bit = SB16_STATUS_8BIT;
    return TRUE;
}

boolean sb16_format_ok(uint8_t dsp_major, uint8_t bits, uint32_t rate)
{
    if (rate < SB16_RATE_MIN)
    {
        return FALSE;
    }

    if (dsp_major >= SB16_DSP_SB16)
    {
        return (bits == 8 || bits == 16) && rate <= SB16_RATE_MAX;
    }

    return bits == 8 && rate <= SB16_RATE_MAX_OLD;
}

uint8_t sb16_time_constant(uint32_t rate)
{
    if (rate < 3922)
    {
        return 0;   // The lowest rate: 1000000 / 256
    }

    uint32_t divisor = (1000000 + rate / 2) / rate;

    return (uint8_t) (256 - divisor);
}

uint32_t sb16_time_constant_rate(uint8_t time_constant)
{
    return 1000000 / (256u - time_constant);
}

boolean sb16_pnp_audio_id(const char * id)
{
    static const char * const ids[] = { "CTL0001", "CTL0031", "CTL0041", "CTL0042", "CTL0043", "CTL0044", "CTL0045" };

    for (uint8_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++)
    {
        const char * a = ids[i];
        const char * b = id;

        while (*a != '\0' && *a == *b)
        {
            a++;
            b++;
        }

        if (*a == '\0' && *b == '\0')
        {
            return TRUE;
        }
    }

    return FALSE;
}

uint32_t sb16_block_samples(uint32_t buffer_size, uint8_t bits)
{
    if (bits != 8 && bits != 16)
    {
        return 0;
    }

    return buffer_size / 2 / (bits / 8u);
}

uint32_t sb16_block_count(uint32_t samples, uint32_t block_samples)
{
    if (block_samples == 0)
    {
        return 0;
    }

    return samples / block_samples + ((samples % block_samples) ? 1 : 0);
}

uint32_t sb16_block_ms(uint32_t block_samples, uint32_t rate)
{
    if (rate == 0)
    {
        return 0;
    }

    // In two steps, so that a block of up to 2^32 samples does not overflow
    uint32_t seconds = block_samples / rate;
    uint32_t rest = block_samples % rate;

    return seconds * 1000 + (rest * 1000 + rate - 1) / rate;
}

uint32_t sb16_samples_for_ms(uint32_t rate, uint32_t ms)
{
    uint32_t seconds = ms / 1000;
    uint32_t rest = ms % 1000;

    return seconds * rate + (rest * rate + 999) / 1000;
}

// The sine of the steps 0 to 64 of a quarter turn, times 32767
static const int16_t quarter_sine[65] = {
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403,
    22005, 22594, 23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510,
    28898, 29268, 29621, 29956, 30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285,
    32412, 32521, 32609, 32678, 32728, 32757, 32767
};

// The sine of the step (256 steps a turn)
static int32_t sine_step(uint8_t step)
{
    uint8_t in_quarter = step & 0x3F;
    int32_t value;

    // The second and the fourth quarter go back down the table
    if (step & 0x40)
    {
        value = quarter_sine[64 - in_quarter];
    }
    else
    {
        value = quarter_sine[in_quarter];
    }

    // The second half turn is the first one below zero
    return (step & 0x80) ? -value : value;
}

int16_t sb16_sine(uint32_t phase)
{
    uint8_t step = (uint8_t) (phase >> 24);
    int32_t fraction = (int32_t) ((phase >> 16) & 0xFF);
    int32_t from = sine_step(step);
    int32_t to = sine_step((uint8_t) (step + 1));

    return (int16_t) (from + (to - from) * fraction / 256);
}

void sb16_tone_start(struct sb16_tone * tone, uint32_t frequency, uint32_t rate, uint16_t amplitude)
{
    tone->phase = 0;
    tone->amplitude = (amplitude > 32767) ? 32767 : amplitude;
    tone->step = 0;

    if (rate == 0 || frequency == 0 || frequency >= rate || frequency > 0xFFFF)
    {
        return;
    }

    // step = frequency * 2^32 / rate, as two 16-bit halves of a long
    // division, without 64-bit numbers
    uint32_t scaled = frequency << 16;
    uint32_t high = scaled / rate;
    uint32_t low = ((scaled % rate) << 16) / rate;

    tone->step = (high << 16) + low;
}

void sb16_tone_fill(struct sb16_tone * tone, uint8_t * buffer, uint32_t samples, uint8_t bits)
{
    for (uint32_t i = 0; i < samples; i++)
    {
        int32_t value = (int32_t) sb16_sine(tone->phase) * tone->amplitude / 32767;

        tone->phase += tone->step;

        if (bits == 8)
        {
            buffer[i] = (uint8_t) ((value + 32768) >> 8);
        }
        else
        {
            uint16_t word = (uint16_t) value;

            buffer[2 * i] = (uint8_t) (word & 0xFF);
            buffer[2 * i + 1] = (uint8_t) (word >> 8);
        }
    }
}

void sb16_silence_fill(uint8_t * buffer, uint32_t samples, uint8_t bits)
{
    uint32_t bytes = (bits == 8) ? samples : 2 * samples;
    uint8_t value = (bits == 8) ? 0x80 : 0x00;

    for (uint32_t i = 0; i < bytes; i++)
    {
        buffer[i] = value;
    }
}

char * sb16_error_text(uint8_t error)
{
    switch (error)
    {
        case SB16_OK:
            return "OK";
        case SB16_ERROR_NOT_FOUND:
            return "no Sound Blaster was found";
        case SB16_ERROR_NOT_SB16:
            return "16-bit samples need a DSP of version 4.00 or later (a Sound Blaster 16)";
        case SB16_ERROR_NO_IRQ:
            return "no IRQ of the Sound Blaster is known";
        case SB16_ERROR_NO_DMA:
            return "no DMA channel of the Sound Blaster is known for it";
        case SB16_ERROR_DSP:
            return "the DSP of the Sound Blaster does not answer";
        case SB16_ERROR_DMA_BUFFER:
            return "no DMA buffer that ISA DMA can reach";
        case SB16_ERROR_NO_INTERRUPT:
            return "no interrupt from the Sound Blaster";
        case SB16_ERROR_FORMAT:
            return "the Sound Blaster cannot play that format";
        default:
            return "unknown error";
    }
}
