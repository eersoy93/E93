/* DESCRIPTION: E93 C Library Video Definitions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "video.h"

#include "boolean.h"
#include "../cpu/ports.h"
#include "../drivers/hercules.h"
#include "../drivers/legacy_video.h"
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
    boolean mcga_mono = FALSE;
    struct ega_info ega;

    if (vga && (video_type_bits == 0x30 || forced_mono))
    {
        video_type = VIDEO_TYPE_VGA_MONO;
    }
    else if (vga)
    {
        video_type = VIDEO_TYPE_VGA;
    }
    else if (mcga_detect(&mcga_mono))
    {
        video_type = (mcga_mono || forced_mono) ? VIDEO_TYPE_MCGA_MONO : VIDEO_TYPE_MCGA;
    }
    else if (ega_detect(&ega))
    {
        video_type = ega.mono ? VIDEO_TYPE_EGA_MONO : VIDEO_TYPE_EGA;
    }
    else if (video_type_bits == 0x30 && legacy_crtc_present(LEGACY_CRTC_MONO))
    {
        uint8_t hercules = hercules_detect();

        if (hercules == HERCULES_NONE)
        {
            video_type = VIDEO_TYPE_MDA;
        }
        else
        {
            video_type = (hercules == HERCULES_INCOLOR) ? VIDEO_TYPE_HERCULES_INCOLOR : VIDEO_TYPE_HERCULES;
        }
    }
    else if (video_type_bits != 0x30 && legacy_crtc_present(LEGACY_CRTC_COLOR))
    {
        video_type = olivetti_detect() ? VIDEO_TYPE_OLIVETTI : VIDEO_TYPE_CGA;
    }
    else
    {
        video_type = VIDEO_TYPE_UNKNOWN;
    }

    return video_type;
}

uint8_t video_type_device(enum video_types type)
{
    switch (type)
    {
        case VIDEO_TYPE_VGA:
        case VIDEO_TYPE_VGA_MONO:
            return VIDEO_DEVICE_VGA;
        case VIDEO_TYPE_MCGA:
        case VIDEO_TYPE_MCGA_MONO:
            return VIDEO_DEVICE_MCGA;
        case VIDEO_TYPE_EGA:
        case VIDEO_TYPE_EGA_MONO:
            return VIDEO_DEVICE_EGA;
        case VIDEO_TYPE_CGA:
            return VIDEO_DEVICE_CGA;
        case VIDEO_TYPE_MDA:
            return VIDEO_DEVICE_MDA;
        case VIDEO_TYPE_HERCULES:
        case VIDEO_TYPE_HERCULES_INCOLOR:
            return VIDEO_DEVICE_HERCULES;
        case VIDEO_TYPE_OLIVETTI:
            return VIDEO_DEVICE_OLIVETTI;
        default:
            return VIDEO_DEVICE_COUNT;
    }
}
