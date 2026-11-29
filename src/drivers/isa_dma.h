/* DESCRIPTION: E93 ISA DMA Controller Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ISA_DMA_H
#define ISA_DMA_H

#include <stdint.h>

#include "../libc/boolean.h"

// The 8-bit channels 0-3 of the first 8237 DMA controller, in single
// transfer mode, for ISA devices such as the floppy disk controller
// (channel 2). The buffer is a physical address (E93 has no paging); see
// isa_dma_buffer_ok() in isa_decode.h for what it must be.

// Sets up the channel for one transfer of size bytes (1 to 65536) and
// unmasks it: to_memory is TRUE when the device writes to the memory (a
// read from a disk). Returns FALSE, and leaves the channel masked, if the
// channel or the buffer cannot be used.
boolean isa_dma_start(uint8_t channel, uint32_t address, uint32_t size, boolean to_memory);

// Masks the channel, so that it transfers nothing more
void isa_dma_stop(uint8_t channel);

// The count register of the channel: the bytes still to transfer less one,
// so 0xFFFF when the whole transfer was done
uint16_t isa_dma_count(uint8_t channel);

#endif
