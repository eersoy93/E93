/* DESCRIPTION: E93 Hercules Graphics Card and InColor Card Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "hercules.h"

#include "legacy_video.h"

#include "../cpu/ports.h"

#include <stdint.h>

#define HERCULES_CRTC_INDEX     LEGACY_CRTC_MONO
#define HERCULES_CRTC_DATA      (LEGACY_CRTC_MONO + 1)
#define HERCULES_MODE_CONTROL   0x3B8
#define HERCULES_STATUS         0x3BA
#define HERCULES_CONFIGURATION  0x3BF

// The mode control register
#define MODE_GRAPHICS       0x02
#define MODE_VIDEO_ENABLE   0x08

// The configuration register: graphics allowed, page 0 only (0xB0000)
#define CONFIGURATION_GRAPHICS  0x01

// The vertical retrace bit of the status register
#define STATUS_RETRACE  0x80

// Reads of the status register to wait for a change of the retrace bit:
// more than a frame of a 50 Hz display, at about a microsecond each
#define DETECT_READS 0x10000

// The extended registers of the InColor's CRT controller
#define INCOLOR_PLANE_MASK  0x18  // High nibble: planes not written; low: planes shown
#define INCOLOR_RW_CONTROL  0x19  // Bits 4-5: the write mode
#define INCOLOR_RW_COLOR    0x1A  // Low nibble: the foreground; high: the background

// The 6845 registers 00h-0Bh of the 720x348 mode: 45 characters of 16
// pixels a line, 87 rows of 4 scan lines
static const uint8_t graphics_crtc[12] = {0x35, 0x2D, 0x2E, 0x07, 0x5B, 0x02, 0x57, 0x57, 0x02, 0x03, 0x00, 0x00};

static void crtc_write(uint8_t index, uint8_t value)
{
    port_byte_out(HERCULES_CRTC_INDEX, index);
    port_byte_out(HERCULES_CRTC_DATA, value);
}

uint8_t hercules_detect(void)
{
    uint8_t first = port_byte_in(HERCULES_STATUS) & STATUS_RETRACE;

    for (uint32_t i = 0; i < DETECT_READS; i++)
    {
        uint8_t status = port_byte_in(HERCULES_STATUS);

        if ((status & STATUS_RETRACE) != first)
        {
            return hercules_decode_id(status);
        }
    }

    return HERCULES_NONE;
}

boolean hercules_set_graphics_mode(boolean incolor)
{
    // Graphics must be allowed before the mode control register takes
    // them; the display is off while the CRT controller is set
    port_byte_out(HERCULES_CONFIGURATION, CONFIGURATION_GRAPHICS);
    port_byte_out(HERCULES_MODE_CONTROL, MODE_GRAPHICS);

    for (uint8_t i = 0; i < sizeof(graphics_crtc); i++)
    {
        crtc_write(i, graphics_crtc[i]);
    }

    if (incolor)
    {
        crtc_write(INCOLOR_PLANE_MASK, 0x0F);
        crtc_write(INCOLOR_RW_CONTROL, 0x00);
        hercules_incolor_set_colors(0x0F, 0x00);
    }

    port_byte_out(HERCULES_MODE_CONTROL, MODE_GRAPHICS | MODE_VIDEO_ENABLE);
    return TRUE;
}

boolean hercules_set_text_mode(void)
{
    // The BIOS sets the CRT controller and the mode control register of
    // mode 07h; graphics are not allowed again after it
    boolean set = legacy_set_mode(0x07);

    port_byte_out(HERCULES_CONFIGURATION, 0x00);
    return set;
}

void hercules_incolor_set_colors(uint8_t foreground, uint8_t background)
{
    crtc_write(INCOLOR_RW_COLOR, (uint8_t) (((background & 0x0F) << 4) | (foreground & 0x0F)));
}
