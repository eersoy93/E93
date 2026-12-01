/* DESCRIPTION: E93 C Library Video Definitions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "video.h"

#include "boolean.h"
#include "../cpu/ports.h"
#include "../drivers/screen.h"

// VGA Miscellaneous Output Register (read port). It is readable only on
// VGA; older adapters (CGA, EGA, MDA) do not answer and read back 0xFF.
#define VGA_MISC_OUTPUT_READ_PORT 0x3CC

static boolean forced_mono = FALSE;
static enum video_types video_type = 0;

static uint8_t is_vga_present(void)
{
    return port_byte_in(VGA_MISC_OUTPUT_READ_PORT) != 0xFF;
}

void video_force_mono(void)
{
    forced_mono = TRUE;
}

// Uses bits 4-5 of the BIOS equipment word:
// 00 = EGA/VGA or later, 01 = 40x25 color, 10 = 80x25 color, 11 = 80x25 monochrome
enum video_types get_video_type(void)
{
    if (video_type != 0)
    {
        return video_type;
    }

    uint8_t video_type_bits = get_video_colored_type();
    boolean vga = is_vga_present();

    if (vga && (video_type_bits == 0x30 || forced_mono))
    {
        video_type = VIDEO_TYPE_VGA_MONO;
    }
    else if (video_type_bits == 0x30)
    {
        video_type = VIDEO_TYPE_MONO;
    }
    else if ((video_type_bits == 0x00 || video_type_bits == 0x20) && vga)
    {
        video_type = VIDEO_TYPE_VGA;
    }
    else
    {
        video_type = VIDEO_TYPE_UNKNOWN;
    }

    return video_type;
}
