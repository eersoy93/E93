/* DESCRIPTION: E93 VESA BIOS Extensions Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "vbe.h"

#include "vga.h"
#include "../cpu/realmode.h"

#include <stddef.h>
#include <stdint.h>

#define VBE_INTERRUPT        0x10
#define VBE_SUCCESS          0x004F   // AX after a function that worked

#define VBE_GET_CONTROLLER   0x4F00
#define VBE_GET_MODE         0x4F01
#define VBE_SET_MODE         0x4F02
#define VBE_SET_PALETTE      0x4F09

#define VBE_MODE_LINEAR_BIT  0x4000   // Use the linear framebuffer

// The controller information goes to the start of the real mode buffer,
// the mode information after it
#define CONTROLLER_OFFSET    0x000
#define MODE_INFO_OFFSET     0x200

// The mode list of the BIOS is read up to this many entries
#define MODE_NUMBER_LIMIT    256

// The end of the memory that real mode far pointers can reach here
#define REAL_MODE_LIMIT      0x100000

static uint16_t buffer_segment(uint32_t offset)
{
    return (uint16_t) ((REALMODE_BUFFER_ADDRESS + offset) >> 4);
}

static void clear_registers(struct realmode_registers * registers)
{
    uint8_t * bytes = (uint8_t *) registers;

    for (uint32_t i = 0; i < sizeof(struct realmode_registers); i++)
    {
        bytes[i] = 0;
    }
}

static boolean call_vbe(struct realmode_registers * registers)
{
    realmode_interrupt(VBE_INTERRUPT, registers);
    return (registers->eax & 0xFFFF) == VBE_SUCCESS;
}

// Reads a string that the BIOS points to, if it is below 1 MB
static void read_bios_string(uint32_t address, char * text, uint32_t size)
{
    uint8_t bytes[64];
    uint32_t available = sizeof(bytes);

    text[0] = '\0';

    if (address == 0 || address >= REAL_MODE_LIMIT)
    {
        return;
    }

    if (REAL_MODE_LIMIT - address < available)
    {
        available = REAL_MODE_LIMIT - address;
    }

    realmode_read(address, bytes, available);
    vbe_copy_string(bytes, available, text, size);
}

boolean vbe_detect(struct vbe_info * info)
{
    uint8_t * buffer = realmode_buffer();
    uint8_t block[VBE_CONTROLLER_INFO_SIZE];
    struct realmode_registers registers;

    info->mode_count = 0;

    // "VBE2" asks a VBE 2.0 BIOS for the information of VBE 2.0
    for (uint32_t i = 0; i < VBE_CONTROLLER_INFO_SIZE; i++)
    {
        buffer[CONTROLLER_OFFSET + i] = 0;
    }

    buffer[CONTROLLER_OFFSET + 0] = 'V';
    buffer[CONTROLLER_OFFSET + 1] = 'B';
    buffer[CONTROLLER_OFFSET + 2] = 'E';
    buffer[CONTROLLER_OFFSET + 3] = '2';

    clear_registers(&registers);
    registers.eax = VBE_GET_CONTROLLER;
    registers.es = buffer_segment(CONTROLLER_OFFSET);
    registers.edi = 0;

    if (!call_vbe(&registers))
    {
        return FALSE;
    }

    for (uint32_t i = 0; i < VBE_CONTROLLER_INFO_SIZE; i++)
    {
        block[i] = buffer[CONTROLLER_OFFSET + i];
    }

    if (!vbe_decode_controller(block, &info->controller))
    {
        return FALSE;
    }

    vbe_format_version(info->controller.version, info->version);
    read_bios_string(info->controller.oem_string, info->oem, sizeof(info->oem));

    // The mode list may be in the buffer, which the next calls overwrite
    uint16_t numbers[MODE_NUMBER_LIMIT];
    uint32_t number_count = 0;
    uint32_t list = info->controller.mode_list;

    while (number_count < MODE_NUMBER_LIMIT && list != 0 && list + 2 <= REAL_MODE_LIMIT)
    {
        uint8_t word[2];

        realmode_read(list, word, 2);

        uint16_t number = (uint16_t) (word[0] | (word[1] << 8));

        if (number == 0xFFFF)
        {
            break;
        }

        numbers[number_count++] = number;
        list += 2;
    }

    for (uint32_t i = 0; i < number_count; i++)
    {
        // The standard VGA BIOS modes are the VGA driver's
        if (numbers[i] < 0x14)
        {
            continue;
        }

        for (uint32_t j = 0; j < VBE_MODE_INFO_SIZE; j++)
        {
            buffer[MODE_INFO_OFFSET + j] = 0;
        }

        clear_registers(&registers);
        registers.eax = VBE_GET_MODE;
        registers.ecx = numbers[i];
        registers.es = buffer_segment(MODE_INFO_OFFSET);
        registers.edi = 0;

        if (!call_vbe(&registers))
        {
            continue;
        }

        struct video_mode mode;

        if (vbe_decode_mode(buffer + MODE_INFO_OFFSET, numbers[i], info->controller.version, &mode) ==
            VBE_MODE_USABLE)
        {
            vbe_insert_mode(info->modes, &info->mode_count, VIDEO_VBE_MODE_LIMIT, &mode);
        }
    }

    return TRUE;
}

// Loads the first 16 palette entries with function 4F09h, 6 bits each
static void set_palette_with_bios(uint8_t style)
{
    uint8_t * buffer = realmode_buffer();
    struct realmode_registers registers;

    for (uint8_t color = 0; color < 16; color++)
    {
        uint32_t rgb = video_palette_rgb(color, style);

        buffer[color * 4 + 0] = (uint8_t) ((rgb >> 2) & 0x3F);   // Blue
        buffer[color * 4 + 1] = (uint8_t) ((rgb >> 10) & 0x3F);  // Green
        buffer[color * 4 + 2] = (uint8_t) ((rgb >> 18) & 0x3F);  // Red
        buffer[color * 4 + 3] = 0;
    }

    clear_registers(&registers);
    registers.eax = VBE_SET_PALETTE;
    registers.ebx = 0;      // Set the palette
    registers.ecx = 16;
    registers.edx = 0;      // From entry 0
    registers.es = buffer_segment(0);
    registers.edi = 0;
    call_vbe(&registers);
}

boolean vbe_set_mode(const struct video_mode * mode, uint16_t version, uint8_t palette_style)
{
    struct realmode_registers registers;

    clear_registers(&registers);
    registers.eax = VBE_SET_MODE;
    registers.ebx = mode->id;

    if (mode->flags & VIDEO_FLAG_LINEAR)
    {
        registers.ebx |= VBE_MODE_LINEAR_BIT;
    }

    if (!call_vbe(&registers))
    {
        return FALSE;
    }

    if (mode->model == VIDEO_MODEL_PLANAR || (mode->model == VIDEO_MODEL_PACKED && mode->bpp <= 8))
    {
        // The palette registers of 4 bit modes point to the first 16 DAC
        // entries, as in VGA modes; 8 bit modes use the DAC directly.
        // The DAC is set through the VGA ports and, with VBE 2.0, by the
        // BIOS too, for DACs that are not VGA compatible.
        if (mode->bpp < 8)
        {
            vga_set_identity_palette();
        }

        vga_load_palette(palette_style);

        if (version >= 0x0200 && mode->bpp == 8)
        {
            set_palette_with_bios(palette_style);
        }
    }

    return TRUE;
}

void vbe_set_bios_text_mode(uint8_t mono)
{
    struct realmode_registers registers;

    clear_registers(&registers);
    registers.eax = mono ? 0x0007 : 0x0003;   // AH = 00h: set the video mode
    realmode_interrupt(VBE_INTERRUPT, &registers);
}
