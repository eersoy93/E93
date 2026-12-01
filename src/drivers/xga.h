/* DESCRIPTION: E93 IBM XGA Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef XGA_H
#define XGA_H

#include "video_decode.h"
#include "../libc/boolean.h"

#include <stdint.h>

// The IBM Extended Graphics Array, a Micro Channel adapter. The console is
// drawn through its 64 KB window at 0xA0000 (framebuffer.h). QEMU does not
// emulate it; this driver is not tested on real hardware.

// Looks for an XGA in the Micro Channel slots. Without a Micro Channel bus
// (BIOS function INT 15h, AH=C0h), no port is touched.
boolean xga_detect(struct xga_info * info);

// Sets a mode of xga_build_modes() and clears the video memory it shows
boolean xga_set_mode(const struct video_mode * mode, uint8_t palette_style);

// Gives the display back to the VGA
void xga_leave(void);

// Chooses the 64 KB bank of the video memory that the window shows
void xga_set_bank(uint32_t bank);

#endif
