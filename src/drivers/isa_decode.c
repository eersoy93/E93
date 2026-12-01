/* DESCRIPTION: E93 ISA Device Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "isa_decode.h"

#include <stddef.h>

boolean isa_ranges_overlap(uint16_t first_1, uint16_t last_1, uint16_t first_2, uint16_t last_2)
{
    return first_1 <= last_2 && first_2 <= last_1;
}

boolean isa_range_in_list(uint16_t first, uint16_t last, const struct isa_port_range * ranges, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (isa_ranges_overlap(first, last, ranges[i].first, ranges[i].last))
        {
            return TRUE;
        }
    }

    return FALSE;
}

void isa_format_hex(uint32_t value, uint8_t digits, char text[9])
{
    static const char hex_digits[] = "0123456789ABCDEF";
    uint8_t count = 1;

    // The digits that the value needs, at least the asked ones
    while (count < 8 && (value >> (4 * count)) != 0)
    {
        count++;
    }

    if (digits > 8)
    {
        digits = 8;
    }

    if (count < digits)
    {
        count = digits;
    }

    for (uint8_t i = 0; i < count; i++)
    {
        text[count - 1 - i] = hex_digits[(value >> (4 * i)) & 0x0F];
    }

    text[count] = '\0';
}

void isa_format_range(uint16_t first, uint16_t last, char text[10])
{
    isa_format_hex(first, 3, text);

    if (last == first)
    {
        return;
    }

    uint8_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    text[length] = '-';
    isa_format_hex(last, 3, text + length + 1);
}

char * isa_floppy_drive_name(uint8_t type)
{
    switch (type)
    {
        case 1:
            return "360 KB 5.25\"";
        case 2:
            return "1.2 MB 5.25\"";
        case 3:
            return "720 KB 3.5\"";
        case 4:
            return "1.44 MB 3.5\"";
        case 5:     // Some AMI BIOSes
        case 6:
            return "2.88 MB 3.5\"";
        default:
            return NULL;
    }
}

char * isa_floppy_controller_name(uint8_t version)
{
    switch (version)
    {
        case 0x80:
            return "NEC 765";
        case 0x90:
            return "82077AA";
        default:
            return NULL;
    }
}

char * isa_sound_blaster_name(uint8_t major, uint8_t minor)
{
    switch (major)
    {
        case 1:
            return "Sound Blaster 1.x";
        case 2:
            // The DSP 2.00 is on the later Sound Blaster 1.5 cards
            return (minor == 0) ? "Sound Blaster 1.5" : "Sound Blaster 2.0";
        case 3:
            return (minor == 0) ? "Sound Blaster Pro" : "Sound Blaster Pro 2";
        case 4:
            // 4.04 to 4.11 on the Sound Blaster 16, 4.12 and 4.13 on the
            // AWE32 and the ViBRA16 (and later SB16s), 4.16 on the AWE64
            if (minor >= 16)
            {
                return "Sound Blaster AWE64";
            }

            return (minor >= 12) ? "Sound Blaster 16 or AWE32" : "Sound Blaster 16";
        default:
            return "Sound Blaster compatible";
    }
}

void isa_decode_equipment(uint16_t word, struct isa_equipment * equipment)
{
    // Bit 0 tells whether there are floppy drives, bits 7-6 how many less one
    equipment->floppy_drives = (word & 0x0001) ? (uint8_t) (((word >> 6) & 0x03) + 1) : 0;
    equipment->fpu = (word & 0x0002) != 0;
    equipment->ps2_mouse = (word & 0x0004) != 0;
    equipment->video = (uint8_t) ((word >> 4) & 0x03);
    equipment->serial_ports = (uint8_t) ((word >> 9) & 0x07);
    equipment->parallel_ports = (uint8_t) ((word >> 14) & 0x03);
}

boolean isa_dma_buffer_ok(uint32_t address, uint32_t size)
{
    if (size == 0 || size > 0x10000 || address >= ISA_DMA_LIMIT || size > ISA_DMA_LIMIT - address)
    {
        return FALSE;
    }

    // The first and the last byte in the same 64 KB page
    return (address >> 16) == ((address + size - 1) >> 16);
}

boolean isa_dma16_buffer_ok(uint32_t address, uint32_t size)
{
    if ((address & 1) || (size & 1) || size == 0 || size > 0x20000 || address >= ISA_DMA_LIMIT ||
        size > ISA_DMA_LIMIT - address)
    {
        return FALSE;
    }

    // The first and the last byte in the same 128 KB page
    return (address >> 17) == ((address + size - 1) >> 17);
}

uint32_t isa_dma_place(uint32_t address, uint32_t area_size, uint32_t size)
{
    if (size == 0 || size > area_size)
    {
        return ISA_DMA_NO_PLACE;
    }

    if (isa_dma_buffer_ok(address, size))
    {
        return 0;
    }

    // Otherwise the buffer can start at the next 64 KB boundary
    uint32_t boundary = (address | 0xFFFF) + 1;
    uint32_t offset = boundary - address;

    if (boundary == 0 || offset > area_size - size || !isa_dma_buffer_ok(boundary, size))
    {
        return ISA_DMA_NO_PLACE;
    }

    return offset;
}
