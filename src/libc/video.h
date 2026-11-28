/* DESCRIPTION: E93 C Library Video Definitions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VIDEO_H
#define VIDEO_H

#include <stdint.h>

enum video_types {
    VIDEO_TYPE_VGA = 1,      // VGA compatible color display (required)
    VIDEO_TYPE_MONO = 2,     // Monochrome display (not supported)
    VIDEO_TYPE_UNKNOWN = 3,  // CGA, EGA or unknown display (not supported)
};

enum video_types get_video_type(void);

#endif
