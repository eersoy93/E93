/* DESCRIPTION: E93 EGA, CGA, MDA, MCGA and Olivetti Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef LEGACY_VIDEO_H
#define LEGACY_VIDEO_H

#include "video_decode.h"
#include "../libc/boolean.h"

#include <stdint.h>

// The video cards before the VGA, and the MCGA. Their registers cannot be read, so their
// modes are set by the video BIOS; the console draws into their memory
// (display.c). The BIOS is called through realmode.c, so the Multiboot
// information must have been read before.

#define LEGACY_CRTC_COLOR  0x3D4  // The 6845 of a CGA, or an EGA on a color display
#define LEGACY_CRTC_MONO   0x3B4  // The 6845 of an MDA, or an EGA on a monochrome display

// Asks the EGA BIOS for its configuration; FALSE without an EGA
boolean ega_detect(struct ega_info * info);

// Asks the BIOS for the display combination (INT 10h, AX = 1A00h); FALSE
// unless the card is an MCGA. mono tells whether its display is
// monochrome.
boolean mcga_detect(boolean * mono);

// Whether a 6845 (or the CRT controller of an EGA) answers at the index
// port: its cursor address register keeps a value written to it
boolean legacy_crtc_present(uint16_t port);

// Sets the BIOS mode (INT 10h, AH = 00h); FALSE if the BIOS did not take
// it (the mode of the BIOS data area is another one)
boolean legacy_set_mode(uint8_t bios_mode);

// Whether the CGA is a Plantronics ColorPlus: in its 320x200 mode with 16
// colors its second plane (0xBC000) is memory of its own, which a CGA
// shows again at 0xB8000. Leaves BIOS mode 04h set.
boolean colorplus_detect(void);

// Writes the ColorPlus mode register (COLORPLUS_ of video_decode.h, or 0
// for the modes of the CGA)
void colorplus_set_register(uint8_t value);

// Whether the CGA is the video of an Olivetti M24 or AT&T 6300, or an
// Olivetti Graphics Card, with a color display: its status register says so
// (olivetti_decode_status()) each time it is read
boolean olivetti_detect(void);

// Writes the Olivetti control register (OLIVETTI_CONTROL_400, or 0 for the
// modes of the CGA)
void olivetti_set_control(uint8_t value);

#endif
