/* DESCRIPTION: E93 Sound Blaster Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SB16_DECODE_H
#define SB16_DECODE_H

#include <stdint.h>

#include "../libc/boolean.h"

// The pure part of the Sound Blaster driver (sb16.c): the IRQ and DMA
// settings of the mixer of the Sound Blaster 16, the DSP commands of a
// transfer for each DSP version, the time constant of the older DSPs, the
// Plug and Play IDs of the cards, the sizes and times of the blocks and
// the samples of a test tone. It does not touch the hardware, so the host
// unit tests can check it.

// No IRQ or DMA channel
#define SB16_NONE               0xFF

// The results of the driver
#define SB16_OK                 0
#define SB16_ERROR_NOT_FOUND    1   // No DSP answers its reset
#define SB16_ERROR_NOT_SB16     2   // 16-bit samples, and the DSP is older than 4.00
#define SB16_ERROR_NO_IRQ       3   // No IRQ: the mixer selects none, or none answered
#define SB16_ERROR_NO_DMA       4   // No DMA channel of the width
#define SB16_ERROR_DSP          5   // The DSP does not take a command
#define SB16_ERROR_DMA_BUFFER   6   // ISA DMA cannot reach the buffer
#define SB16_ERROR_NO_INTERRUPT 7   // A block was not ended by an interrupt in time
#define SB16_ERROR_FORMAT       8   // Not 8 or 16 bits, or a rate the DSP does not have

// The output rates (samples a second) of the DSP 4.xx, and the highest
// one of the older DSPs (1.xx to 3.xx) for mono samples in the normal
// mode (not the high-speed one)
#define SB16_RATE_MIN           5000
#define SB16_RATE_MAX           44100
#define SB16_RATE_MAX_OLD       22050

// The DSP versions (major) from which the DSP has the auto-initialize
// 8-bit transfers (2.00) and the mixer, IRQ/DMA settings and 16-bit
// samples of the Sound Blaster 16 (4.00); the Sound Blaster Pro (3.xx)
// has a mixer of its own
#define SB16_DSP_AUTO_INIT      2
#define SB16_DSP_PRO            3
#define SB16_DSP_SB16           4

// The IRQs that the cards before the Sound Blaster 16 can be set to
// (jumpers), in the order in which the driver looks for them, and their
// 8-bit DMA channels
#define SB16_OLD_IRQ_COUNT      5
extern const uint8_t sb16_old_irqs[SB16_OLD_IRQ_COUNT];
#define SB16_OLD_DMA_COUNT      3
extern const uint8_t sb16_old_dmas[SB16_OLD_DMA_COUNT];

// The mixer registers of the IRQ and DMA settings and of the interrupt
// status, and the bits of the latter
#define SB16_MIXER_IRQ          0x80
#define SB16_MIXER_DMA          0x81
#define SB16_MIXER_STATUS       0x82
#define SB16_STATUS_8BIT        0x01
#define SB16_STATUS_16BIT       0x02

// The IRQ that register 80h selects (2, 5, 7 or 10; the lowest of the
// bits that are set), or SB16_NONE
uint8_t sb16_decode_irq(uint8_t bits);

// The 8-bit (0, 1 or 3) and the 16-bit (5, 6 or 7) DMA channel that
// register 81h selects, or SB16_NONE
uint8_t sb16_decode_dma8(uint8_t bits);
uint8_t sb16_decode_dma16(uint8_t bits);

// The IRQ line of the PC that the card's IRQ comes in on: IRQ 2 of the
// ISA bus is IRQ 9 on an AT
uint8_t sb16_irq_line(uint8_t irq);

// The volume of a mixer register in percent; the volume is in the top
// bits (1 to 8) of the value, as in the 5-bit volume registers 30h-3Ah
uint8_t sb16_volume_percent(uint8_t value, uint8_t bits);

// The DSP commands of an output transfer of 8-bit unsigned or 16-bit
// signed mono samples
struct sb16_commands
{
    boolean has_mode;       // DSP 4.xx: the start command has a mode byte
    boolean auto_init;      // The transfer goes on block after block
    uint8_t start;          // DSP 4.xx: Bxh (16-bit) or Cxh (8-bit), with
                            // the FIFO on; older: 1Ch (auto-initialize, after
                            // 48h with the block length) or 14h (one block)
    uint8_t mode;           // The mode byte after it: mono, signed or not
    uint8_t exit_auto;      // Ends the auto-initialize mode after the block
    uint8_t pause;          // Stops the transfer
    uint8_t ack_offset;     // The port that acknowledges its interrupt: base + 0Eh or 0Fh
    uint8_t status_bit;     // Its bit in the interrupt status (mixer 82h)
};

// The commands of the DSP 4.xx. Returns FALSE if the bits are not 8 or 16.
boolean sb16_output_commands(uint8_t bits, boolean auto_init, struct sb16_commands * commands);

// The commands of 8-bit samples on a DSP of the version (major): the
// auto-initialize mode from 2.00 on, block by block before it, the
// commands of the DSP 4.xx from 4.00 on. Returns FALSE if the bits are
// not 8 or 16, or 16 on a DSP before 4.00.
boolean sb16_dsp_commands(uint8_t dsp_major, uint8_t bits, struct sb16_commands * commands);

// Returns TRUE if the bits are 8 or 16 and the DSP of the version (major)
// has them at the rate: 8-bit up to SB16_RATE_MAX_OLD before 4.00
boolean sb16_format_ok(uint8_t dsp_major, uint8_t bits, uint32_t rate);

// The time constant (command 40h) of the DSPs before 4.00 for mono samples
// at the rate (256 - 1000000 / rate, rounded), and the rate that it gives
// (1000000 / (256 - time constant))
uint8_t sb16_time_constant(uint32_t rate);
uint32_t sb16_time_constant_rate(uint8_t time_constant);

// Whether the logical device ID is that of the audio device of a Creative
// Plug and Play Sound Blaster (the Sound Blaster 16 PnP, 32, AWE32 PnP,
// AWE64 and the ViBRA16), such as "CTL0031"
boolean sb16_pnp_audio_id(const char * id);

// The samples of one of the two halves of a DMA buffer of buffer_size
// bytes: the driver plays the buffer in blocks of a half
uint32_t sb16_block_samples(uint32_t buffer_size, uint8_t bits);

// The blocks that the samples take, the last one perhaps in part
uint32_t sb16_block_count(uint32_t samples, uint32_t block_samples);

// The milliseconds that a block of the samples lasts at the rate, rounded up
uint32_t sb16_block_ms(uint32_t block_samples, uint32_t rate);

// The samples that last the milliseconds at the rate, rounded up
uint32_t sb16_samples_for_ms(uint32_t rate, uint32_t ms);

// The sine of the phase (a full turn is 2^32) times 32767, from a table
// of a quarter turn in 64 steps, with linear interpolation between them
int16_t sb16_sine(uint32_t phase);

// A sine wave of a frequency, sample by sample
struct sb16_tone
{
    uint32_t phase;         // A full turn is 2^32
    uint32_t step;          // What phase grows by at each sample
    uint16_t amplitude;     // At most 32767
};

// Starts a tone of the frequency (1 Hz up to half the rate) at the rate
void sb16_tone_start(struct sb16_tone * tone, uint32_t frequency, uint32_t rate, uint16_t amplitude);

// Writes the next samples of the tone to the buffer: 8-bit unsigned
// samples (silence is 80h) or 16-bit signed little-endian ones
void sb16_tone_fill(struct sb16_tone * tone, uint8_t * buffer, uint32_t samples, uint8_t bits);

// Writes silent samples
void sb16_silence_fill(uint8_t * buffer, uint32_t samples, uint8_t bits);

// What went wrong, such as "no interrupt from the Sound Blaster 16"
char * sb16_error_text(uint8_t error);

#endif
