/* DESCRIPTION: E93 C Library Video Definitions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "video.h"

#include "../cpu/ports.h"
#include "../drivers/screen.h"

// VGA Miscellaneous Output Register (read port). It is readable only on
// VGA; older adapters (CGA, EGA, MDA) do not answer and read back 0xFF.
#define VGA_MISC_OUTPUT_READ_PORT 0x3CC

// Bit 0 of the Miscellaneous Output Register: CRT controller at 0x3Dx (color)
#define VGA_MISC_OUTPUT_COLOR_IO 0x01

static uint8_t is_vga_present(void)
{
    uint8_t misc_output = port_byte_in(VGA_MISC_OUTPUT_READ_PORT);

    return misc_output != 0xFF && (misc_output & VGA_MISC_OUTPUT_COLOR_IO);
}

// Uses bits 4-5 of the BIOS equipment word:
// 00 = EGA/VGA or later, 01 = 40x25 color, 10 = 80x25 color, 11 = 80x25 monochrome
enum video_types get_video_type(void)
{
    uint8_t video_type_bits = get_video_colored_type();

    if (video_type_bits == 0x30)
    {
        return VIDEO_TYPE_MONO;
    }
    else if ((video_type_bits == 0x00 || video_type_bits == 0x20) && is_vga_present())
    {
        return VIDEO_TYPE_VGA;
    }
    else
    {
        return VIDEO_TYPE_UNKNOWN;
    }
}
