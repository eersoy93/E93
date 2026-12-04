/* DESCRIPTION: E93 Hercules Graphics Card and InColor Card Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef HERCULES_H
#define HERCULES_H

#include "video_decode.h"

#include <stdint.h>

// The Hercules Graphics Card, Graphics Card Plus and InColor Card, in place
// of an MDA. Their text mode is BIOS mode 07h; the 720x348 graphics mode is
// set here, as the BIOS does not know it (video_decode.h).

// Looks for a Hercules card on the monochrome ports: bit 7 of its status
// register (vertical retrace) changes, that of an MDA does not. Returns
// one of HERCULES_ (HERCULES_NONE without a card).
uint8_t hercules_detect(void);

// Sets the 720x348 graphics mode (InColor: write mode 0, all planes
// written and shown), or the text mode through the BIOS. FALSE if the
// BIOS did not set the text mode.
boolean hercules_set_graphics_mode(boolean incolor);
boolean hercules_set_text_mode(void);

// InColor: the colors that the set and the clear bits of a byte written to
// the memory get
void hercules_incolor_set_colors(uint8_t foreground, uint8_t background);

#endif
