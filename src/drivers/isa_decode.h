/* DESCRIPTION: E93 ISA Device Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ISA_DECODE_H
#define ISA_DECODE_H

#include <stdint.h>

#include "../libc/boolean.h"

// The pure part of the ISA device detection: it turns what the probes in
// isa.c have read into names and numbers. It does not touch the hardware,
// so the host unit tests can check it.

// A range of I/O ports, first to last
struct isa_port_range
{
    uint16_t first;
    uint16_t last;
};

// Returns TRUE if the two ranges have a port in common
boolean isa_ranges_overlap(uint16_t first_1, uint16_t last_1, uint16_t first_2, uint16_t last_2);

// Returns TRUE if the range has a port in common with one of the ranges
boolean isa_range_in_list(uint16_t first, uint16_t last, const struct isa_port_range * ranges, uint32_t count);

// Writes the value in upper case hex digits, with zeros in front up to
// digits, without "0x". Needs 9 bytes.
void isa_format_hex(uint32_t value, uint8_t digits, char text[9]);

// Writes a port range as the ISADEVS table shows it: "3F8-3FF", or "061"
// for a single port (at least 3 hex digits). Needs 10 bytes.
void isa_format_range(uint16_t first, uint16_t last, char text[10]);

// Returns the name of a floppy drive type of CMOS register 0x10 (one
// nibble), such as "1.44 MB 3.5\"", or NULL for no drive or an unknown type
char * isa_floppy_drive_name(uint8_t type);

// Returns the controller that answers the VERSION command (0x10) with the
// byte, such as "82077AA"; NULL if the byte is not known
char * isa_floppy_controller_name(uint8_t version);

// Returns the Sound Blaster model of a DSP version, such as "Sound
// Blaster 16" for 4.xx
char * isa_sound_blaster_name(uint8_t major, uint8_t minor);

// The BIOS equipment word (0x410 in the BIOS data area)
struct isa_equipment
{
    uint8_t floppy_drives;   // 0 to 4
    boolean fpu;
    boolean ps2_mouse;       // A PS/2 mouse (pointing device) was found
    uint8_t video;           // Bits 5-4: 1 = 40x25 color, 2 = 80x25 color, 3 = monochrome
    uint8_t serial_ports;
    uint8_t parallel_ports;
};

void isa_decode_equipment(uint16_t word, struct isa_equipment * equipment);

// The 8-bit ISA DMA channels (0-3) reach the first 16 MB with a 16-bit
// address and a page register, so a buffer must be below 16 MB and must
// not cross a 64 KB boundary
#define ISA_DMA_LIMIT     0x1000000
#define ISA_DMA_NO_PLACE  0xFFFFFFFF

// Returns TRUE if the 1 to 65536 bytes at the physical address can be
// one transfer of an 8-bit channel
boolean isa_dma_buffer_ok(uint32_t address, uint32_t size);

// The 16-bit channels 5-7 move words: their address and count are in
// words, and the page register gives the address bits 23-17. So a buffer
// must be at an even address, be an even number of bytes (2 to 131072),
// be below 16 MB and not cross a 128 KB boundary. Returns TRUE if it is.
boolean isa_dma16_buffer_ok(uint32_t address, uint32_t size);

// Finds where size bytes can be in the area of area_size bytes at the
// address so that they can be a transfer. Returns their offset in the
// area (the lowest one), or ISA_DMA_NO_PLACE. An area of twice the size
// always has a place, if it is below 16 MB.
uint32_t isa_dma_place(uint32_t address, uint32_t area_size, uint32_t size);

#endif
