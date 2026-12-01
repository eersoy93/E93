/* DESCRIPTION: E93 Sound Blaster 16 Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SB16_H
#define SB16_H

#include <stdint.h>

#include "../libc/boolean.h"
#include "sb16_decode.h"

// The driver of the Sound Blaster 16 (a DSP of version 4.xx) at 220h,
// 240h, 260h or 280h. It takes the IRQ and the DMA channels from the
// card's mixer (registers 80h and 81h) and plays 8-bit samples on the
// 8-bit DMA channel and 16-bit samples on the 16-bit one, through a DMA
// buffer of SB16_BUFFER_SIZE bytes in the kernel image, in two blocks in
// the auto-initialize mode. Its functions do not print; they return the
// SB16_ results of sb16_decode.h. Every wait for the card has a time limit.

#define SB16_BUFFER_SIZE    8192

// The base ports that sb16_init() tries, in its order
#define SB16_PORT_COUNT     4
extern const uint16_t sb16_ports[SB16_PORT_COUNT];

// What sb16_init() found
struct sb16_info
{
    boolean found;          // A Sound Blaster DSP answered its reset
    boolean sb16;           // It is a DSP 4.xx; the others are not used
    uint16_t base;
    uint8_t dsp_major;
    uint8_t dsp_minor;
    uint8_t irq;            // 2, 5, 7 or 10 (IRQ 9 of the PC for 2), or SB16_NONE
    uint8_t dma8;           // 0, 1 or 3, or SB16_NONE
    uint8_t dma16;          // 5, 6 or 7, or SB16_NONE
    uint32_t buffer;        // The physical address of the DMA buffer, or 0
};

// The DSP of a Sound Blaster at the base port, for the ISA probes too.
// The reset returns TRUE if the DSP gives AAh after it; the reads and the
// writes wait about 1 ms at most.
boolean sb16_dsp_reset(uint16_t base);
boolean sb16_dsp_read(uint16_t base, uint8_t * value);
boolean sb16_dsp_write(uint16_t base, uint8_t value);

// Reads a register of the mixer of a Sound Blaster 16 at the base port
uint8_t sb16_mixer_read_at(uint16_t base, uint8_t reg);

// Finds the card and installs its interrupt handler. Call it after the
// interrupts are on. Returns SB16_OK, SB16_ERROR_NOT_FOUND or
// SB16_ERROR_NOT_SB16 (a Sound Blaster before the 16 was found).
uint8_t sb16_init(void);

// What sb16_init() found
const struct sb16_info * sb16_get_info(void);

// Reads a register of the mixer of the card that sb16_init() found
uint8_t sb16_mixer_read(uint8_t reg);

// The interrupts of the 8-bit and the 16-bit transfers so far
uint32_t sb16_interrupts(uint8_t bits);

// Writes the next samples of a sound to the buffer (as many as asked; the
// driver fills the rest of the block with silence)
typedef void (* sb16_fill_function)(void * context, uint8_t * buffer, uint32_t samples);

// Plays the samples of 8-bit unsigned or 16-bit signed mono sound at the
// rate (SB16_RATE_MIN to SB16_RATE_MAX), which fill writes block by block,
// and returns when they have been played, or at the first error. The
// interrupts must be on.
uint8_t sb16_play(uint8_t bits, uint32_t rate, uint32_t samples, sb16_fill_function fill, void * context);

#endif
