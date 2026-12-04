/* DESCRIPTION: E93 EGA, CGA, MDA, MCGA and Olivetti Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "legacy_video.h"

#include "../cpu/ports.h"
#include "../cpu/realmode.h"

#include <stdint.h>

#define VIDEO_INTERRUPT 0x10

// The current mode in the BIOS data area
#define BDA_VIDEO_MODE 0x449

// The low byte of the cursor address in the CRT controller, which a 6845
// can also read back
#define CRTC_CURSOR_LOW 0x0F

static void clear_registers(struct realmode_registers * registers)
{
    registers->eax = 0;
    registers->ebx = 0;
    registers->ecx = 0;
    registers->edx = 0;
    registers->esi = 0;
    registers->edi = 0;
    registers->ebp = 0;
    registers->ds = 0;
    registers->es = 0;
    registers->flags = 0;
}

boolean ega_detect(struct ega_info * info)
{
    struct realmode_registers registers;

    // AH = 12h, BL = 10h: the EGA information. A BIOS without the function
    // leaves BX as it was.
    clear_registers(&registers);
    registers.eax = 0x1200;
    registers.ebx = 0x0010;
    realmode_interrupt(VIDEO_INTERRUPT, &registers);

    return ega_decode_info((uint16_t) registers.ebx, (uint16_t) registers.ecx, info);
}

boolean mcga_detect(boolean * mono)
{
    struct realmode_registers registers;

    // AX = 1A00h: the display combination code, which the PS/2 BIOS of
    // the MCGA and of the VGA has, the EGA and CGA BIOS not
    clear_registers(&registers);
    registers.eax = 0x1A00;
    realmode_interrupt(VIDEO_INTERRUPT, &registers);

    return mcga_decode_display((uint16_t) registers.eax, (uint16_t) registers.ebx, mono);
}

static uint8_t crtc_read(uint16_t port, uint8_t index)
{
    port_byte_out(port, index);
    return port_byte_in((uint16_t) (port + 1));
}

static void crtc_write(uint16_t port, uint8_t index, uint8_t value)
{
    port_byte_out(port, index);
    port_byte_out((uint16_t) (port + 1), value);
}

boolean legacy_crtc_present(uint16_t port)
{
    uint8_t saved = crtc_read(port, CRTC_CURSOR_LOW);
    boolean present = TRUE;

    // Two values, so that a port that keeps the last byte written to it
    // (or reads FFh) is not taken for a register
    static const uint8_t tests[2] = {0x5A, 0xA5};

    for (uint8_t i = 0; i < 2; i++)
    {
        crtc_write(port, CRTC_CURSOR_LOW, tests[i]);

        if (crtc_read(port, CRTC_CURSOR_LOW) != tests[i])
        {
            present = FALSE;
        }
    }

    crtc_write(port, CRTC_CURSOR_LOW, saved);
    return present;
}

boolean legacy_set_mode(uint8_t bios_mode)
{
    struct realmode_registers registers;

    clear_registers(&registers);
    registers.eax = bios_mode;  // AH = 00h
    realmode_interrupt(VIDEO_INTERRUPT, &registers);

    uint32_t address = BDA_VIDEO_MODE;

    // Hide the fixed BIOS data area address from the optimizer (see
    // get_video_colored_type() of screen.c)
    asm("" : "+r"(address));

    return (*(volatile uint8_t *) address & 0x7F) == bios_mode;
}

// The CGA status register, whose bits 4-7 the Olivetti cards use too
#define CGA_STATUS_PORT 0x3DA

boolean olivetti_detect(void)
{
    for (uint8_t i = 0; i < 4; i++)
    {
        if (!olivetti_decode_status(port_byte_in(CGA_STATUS_PORT)))
        {
            return FALSE;
        }
    }

    return TRUE;
}

void olivetti_set_control(uint8_t value)
{
    port_byte_out(OLIVETTI_CONTROL_PORT, value);
}

void colorplus_set_register(uint8_t value)
{
    port_byte_out(COLORPLUS_MODE_PORT, value);
}

boolean colorplus_detect(void)
{
    uintptr_t address = 0xB8000;

    asm("" : "+r"(address));

    volatile uint8_t * first = (volatile uint8_t *) address;
    volatile uint8_t * second = first + COLORPLUS_PLANE_SIZE;
    boolean found = TRUE;

    // The second plane is used only in the graphics modes
    legacy_set_mode(0x04);
    colorplus_set_register(COLORPLUS_320x200x16);

    static const uint8_t tests[2] = {0x5A, 0xA5};

    for (uint8_t i = 0; i < 2; i++)
    {
        *first = tests[i];
        *second = tests[1 - i];

        if (*first != tests[i] || *second != tests[1 - i])
        {
            found = FALSE;
        }
    }

    *first = 0;
    *second = 0;
    colorplus_set_register(0);
    return found;
}
