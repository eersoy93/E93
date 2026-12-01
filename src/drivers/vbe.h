/* DESCRIPTION: E93 VESA BIOS Extensions Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VBE_H
#define VBE_H

#include "video_decode.h"
#include "../libc/boolean.h"

#include <stdint.h>

// Super VGA modes through the VESA BIOS Extensions of the video BIOS,
// which is called in real mode (cpu/realmode.h)

struct vbe_info
{
    struct vbe_controller controller;
    char version[8];         // Such as "3.0"
    char oem[48];            // The OEM string
    uint16_t mode_count;     // The usable modes, sorted (vbe_insert_mode())
    struct video_mode modes[VIDEO_VBE_MODE_LIMIT];
};

// Asks the BIOS for the controller and mode information (functions 4F00h
// and 4F01h). Returns FALSE if the BIOS has no VBE.
boolean vbe_detect(struct vbe_info * info);

// Sets a mode with function 4F02h, with its linear framebuffer if it has
// one, and loads the palette of 1, 4 and 8 bit modes in the style
// (VIDEO_PALETTE_). Returns FALSE if the BIOS failed.
boolean vbe_set_mode(const struct video_mode * mode, uint16_t version, uint8_t palette_style);

// Sets the BIOS text mode (03h, or 07h for a monochrome display) to leave
// a Super VGA mode; the VGA registers are standard again afterwards
void vbe_set_bios_text_mode(uint8_t mono);

#endif
