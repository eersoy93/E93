/* DESCRIPTION: E93 C Library Video Definitions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VIDEO_H
#define VIDEO_H

#include <stdint.h>

enum video_types {
    VIDEO_TYPE_VGA = 1,      // VGA compatible card with a color display
    VIDEO_TYPE_MDA = 2,      // MDA, or another monochrome card without VGA and EGA
    VIDEO_TYPE_UNKNOWN = 3,  // No card that E93 supports
    VIDEO_TYPE_VGA_MONO = 4, // VGA compatible card with a monochrome display
    VIDEO_TYPE_EGA = 5,      // EGA with a color display
    VIDEO_TYPE_EGA_MONO = 6, // EGA with a monochrome display
    VIDEO_TYPE_CGA = 7,
    VIDEO_TYPE_MCGA = 8,     // MCGA with a color display
    VIDEO_TYPE_MCGA_MONO = 9, // MCGA with a monochrome display
    VIDEO_TYPE_HERCULES = 10, // Hercules Graphics Card or Graphics Card Plus
    VIDEO_TYPE_HERCULES_INCOLOR = 11, // Hercules InColor Card
    VIDEO_TYPE_OLIVETTI = 12, // Olivetti M24 or AT&T 6300 video, or an Olivetti OGC
};

// The type is found at the first call and kept: later mode changes (such
// as to a monochrome mode) do not change it. Without a VGA, the first call
// asks the video BIOS for an MCGA and an EGA, so the Multiboot information must have
// been read before. An MDA is checked for a Hercules card, a CGA for an
// Olivetti one.
enum video_types get_video_type(void);

// The display device of the type (VIDEO_DEVICE_VGA, _MCGA, _EGA, _CGA, _MDA,
// _HERCULES or _OLIVETTI of drivers/video_decode.h), or VIDEO_DEVICE_COUNT
// for VIDEO_TYPE_UNKNOWN
uint8_t video_type_device(enum video_types type);

// Takes the display for a monochrome one, whatever the BIOS says (the
// kernel command line parameter mono=1). Call it before get_video_type().
void video_force_mono(void);

#endif
