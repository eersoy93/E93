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
    VIDEO_TYPE_MONO = 2,     // Monochrome card without VGA, such as MDA (not supported)
    VIDEO_TYPE_UNKNOWN = 3,  // CGA, EGA or unknown display (not supported)
    VIDEO_TYPE_VGA_MONO = 4, // VGA compatible card with a monochrome display
};

// The type is found at the first call and kept: later mode changes (such
// as to a monochrome mode) do not change it
enum video_types get_video_type(void);

// Takes the display for a monochrome one, whatever the BIOS says (the
// kernel command line parameter mono=1). Call it before get_video_type().
void video_force_mono(void);

#endif
