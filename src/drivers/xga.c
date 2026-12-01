/* DESCRIPTION: E93 IBM XGA and INMOS XGA Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "xga.h"

#include "../cpu/ports.h"
#include "../cpu/realmode.h"

#include <stddef.h>
#include <stdint.h>

// Micro Channel setup: port 96h selects a slot (bits 0-2) for setup
// (bit 3); its POS registers are then at 100h-107h
#define MCA_ADAPTER_SETUP  0x96
#define MCA_SETUP_ENABLE   0x08
#define MCA_POS_ID_LOW     0x100
#define MCA_POS_ID_HIGH    0x101
#define MCA_POS_2          0x102
#define MCA_SLOTS          8

// The INMOS XGA, an ISA card, has the same POS registers at the same
// ports. Port 96h selects an instance (bits 0-2) for setup (bit 3); the
// card answers at 100h-101h with its adapter ID only for its instance. If
// it is not enabled yet, E93 enables it as instance 1 (I/O ports
// 2110h-211Fh, as instance 0 is not for the AT bus), with its ROM at
// C0000h, where its VGA BIOS is: POS register 2 gets the ROM address in
// bits 6-7, the instance in bits 1-3 and the enable bit 0.
#define ISA_XGA_INSTANCES  8
#define ISA_XGA_INSTANCE   1
#define POS2_ENABLE        0x01
#define POS2_ROM_MASK      0xC0

// The registers of an XGA, from its I/O base
#define XGA_OPERATING_MODE   0x0
#define XGA_APERTURE_CONTROL 0x1
#define XGA_INTERRUPT_ENABLE 0x4
#define XGA_INTERRUPT_STATUS 0x5
#define XGA_APERTURE_INDEX   0x8
#define XGA_MEMORY_ACCESS    0x9
#define XGA_INDEX            0xA
#define XGA_DATA             0xB

// Operating modes, in Intel order (the first pixel in the low bits)
#define XGA_MODE_VGA         0x01
#define XGA_MODE_EXTENDED    0x04
#define XGA_APERTURE_A0000   0x01

// Index registers
#define XGA_MEMORY_CONFIG    0x00
#define XGA_SPRITE_CONTROL   0x36
#define XGA_START_ADDRESS    0x40   // 3 bytes
#define XGA_PIXEL_MAP_WIDTH  0x43   // 2 bytes, in 8 byte units
#define XGA_DISPLAY_CONTROL1 0x50
#define XGA_DISPLAY_CONTROL2 0x51
#define XGA_MONITOR_ID       0x52
#define XGA_CLOCK_SELECT     0x54
#define XGA_BORDER_COLOR     0x55
#define XGA_PALETTE_INDEX    0x60   // 2 bytes
#define XGA_PALETTE_MASK     0x64
#define XGA_PALETTE_DATA     0x65
#define XGA_PALETTE_SEQUENCE 0x66
#define XGA_CLOCK_SELECT2    0x70

// Display control 1: bits 0-1 3 (on), 1 (prepare for reset) or 0 (reset,
// blank); bit 2 must be written as 1, bit 5 is kept; bit 3 interlaced;
// bits 6-7 the sync polarities (both negative for 480 lines)
#define DISPLAY_ON_640       0xC7
#define DISPLAY_ON_1024      0x0F
#define DISPLAY_PREPARE      0x05
#define DISPLAY_RESET        0x04
#define DISPLAY_KEEP_BITS    0x20

// Clock select: bits 2-3 0 for 25.175 MHz, 3 for 44.9 MHz
#define CLOCK_640            0x00
#define CLOCK_1024           0x0C

// The timing registers 10h-2Ch: 16-bit values (low byte first) and the
// 8-bit ones at 1Ch, 1Eh and 2Ah. The horizontal values are in
// characters of 8 pixels, less one; the vertical ones in lines, less one.
struct timing_register
{
    uint8_t index;
    uint8_t size;
    uint16_t value_640;
    uint16_t value_1024;
};

static const struct timing_register timing_registers[] = {
    {0x10, 2, 0x063, 0x09D},  // Horizontal total
    {0x12, 2, 0x04F, 0x07F},  // Horizontal display end
    {0x14, 2, 0x04F, 0x07F},  // Horizontal blanking start
    {0x16, 2, 0x063, 0x09D},  // Horizontal blanking end
    {0x18, 2, 0x051, 0x081},  // Horizontal sync start
    {0x1A, 2, 0x05D, 0x097},  // Horizontal sync end
    {0x1C, 1, 0x000, 0x000},  // Horizontal sync position 1
    {0x1E, 1, 0x000, 0x000},  // Horizontal sync position 2
    {0x20, 2, 0x20C, 0x330},  // Vertical total
    {0x22, 2, 0x1DF, 0x2FF},  // Vertical display end
    {0x24, 2, 0x1DF, 0x2FF},  // Vertical blanking start
    {0x26, 2, 0x20C, 0x330},  // Vertical blanking end
    {0x28, 2, 0x1E9, 0x300},  // Vertical sync start
    {0x2A, 1, 0x0EB, 0x008},  // Vertical sync end (low 8 bits)
    {0x2C, 2, 0x7FF, 0x7FF}   // Vertical line compare: none
};

#define TIMING_REGISTER_COUNT (sizeof(timing_registers) / sizeof(timing_registers[0]))

static uint16_t io_base = 0;

static void index_write(uint8_t index, uint8_t value)
{
    port_byte_out((uint16_t) (io_base + XGA_INDEX), index);
    port_byte_out((uint16_t) (io_base + XGA_DATA), value);
}

static uint8_t index_read(uint8_t index)
{
    port_byte_out((uint16_t) (io_base + XGA_INDEX), index);
    return port_byte_in((uint16_t) (io_base + XGA_DATA));
}

static uint32_t interrupts_off(void)
{
    uint32_t eflags;

    asm volatile("pushfl\n\tpopl %0\n\tcli" : "=r"(eflags) : : "memory");
    return eflags;
}

static void interrupts_restore(uint32_t eflags)
{
    if (eflags & 0x200)
    {
        asm volatile("sti" : : : "memory");
    }
}

// Whether the system board has a Micro Channel bus: bit 1 of the first
// feature byte of the BIOS system configuration table
static boolean micro_channel_present(void)
{
    struct realmode_registers registers = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

    registers.eax = 0xC000;
    realmode_interrupt(0x15, &registers);

    if ((registers.flags & REALMODE_FLAG_CARRY) || (registers.eax & 0xFF00) != 0)
    {
        return FALSE;
    }

    uint32_t table = ((uint32_t) registers.es << 4) + (registers.ebx & 0xFFFF);
    uint8_t feature = 0;

    if (table + 6 > 0x100000)
    {
        return FALSE;
    }

    realmode_read(table + 5, &feature, 1);
    return (feature & 0x02) != 0;
}

// Looks for an INMOS XGA on the ISA bus. Nothing else is written to
// unless an XGA adapter ID was read for an instance.
static boolean isa_xga_detect(struct xga_info * info)
{
    boolean found = FALSE;

    for (uint8_t instance = 0; instance < ISA_XGA_INSTANCES && !found; instance++)
    {
        uint32_t eflags = interrupts_off();

        port_byte_out(MCA_ADAPTER_SETUP, (uint8_t) (MCA_SETUP_ENABLE | instance));
        uint16_t adapter_id = (uint16_t) (port_byte_in(MCA_POS_ID_LOW) | (port_byte_in(MCA_POS_ID_HIGH) << 8));

        if (xga_adapter_id_ok(adapter_id))
        {
            uint8_t pos2 = port_byte_in(MCA_POS_2);

            if (!(pos2 & POS2_ENABLE))
            {
                port_byte_out(MCA_POS_2, (uint8_t) ((pos2 & POS2_ROM_MASK) | (ISA_XGA_INSTANCE << 1) | POS2_ENABLE));
                pos2 = port_byte_in(MCA_POS_2);
            }

            found = xga_decode_pos(adapter_id, pos2, info);
        }

        port_byte_out(MCA_ADAPTER_SETUP, 0x00);
        interrupts_restore(eflags);
    }

    info->isa = found;
    return found;
}

// Looks for an XGA or an XGA-2 in the Micro Channel slots
static boolean mca_xga_detect(struct xga_info * info)
{
    boolean found = FALSE;

    for (uint8_t slot = 0; slot < MCA_SLOTS && !found; slot++)
    {
        uint32_t eflags = interrupts_off();

        port_byte_out(MCA_ADAPTER_SETUP, (uint8_t) (MCA_SETUP_ENABLE | slot));
        uint16_t adapter_id = (uint16_t) (port_byte_in(MCA_POS_ID_LOW) | (port_byte_in(MCA_POS_ID_HIGH) << 8));
        uint8_t pos2 = port_byte_in(MCA_POS_2);
        port_byte_out(MCA_ADAPTER_SETUP, 0x00);

        interrupts_restore(eflags);

        found = xga_decode_pos(adapter_id, pos2, info);
    }

    return found;
}

boolean xga_detect(struct xga_info * info)
{
    boolean found = micro_channel_present() ? mca_xga_detect(info) : isa_xga_detect(info);

    if (!found)
    {
        return FALSE;
    }

    io_base = info->io_base;
    xga_decode_display(index_read(XGA_MONITOR_ID), index_read(XGA_MEMORY_CONFIG), info);
    return TRUE;
}

void xga_set_bank(uint32_t bank)
{
    port_byte_out((uint16_t) (io_base + XGA_APERTURE_INDEX), (uint8_t) (bank & 0x3F));
}

// The pixel size of display control 2 and the memory access mode: 2 for
// 4 bits, 3 for 8 bits
static uint8_t pixel_size_code(uint8_t bpp)
{
    return (bpp == 4) ? 2 : 3;
}

static void set_display_control(uint8_t value)
{
    uint8_t kept = index_read(XGA_DISPLAY_CONTROL1) & DISPLAY_KEEP_BITS;

    index_write(XGA_DISPLAY_CONTROL1, (uint8_t) (value | kept));
}

boolean xga_set_mode(const struct video_mode * mode, uint8_t palette_style)
{
    boolean high = mode->width == 1024;
    uint8_t size_code = pixel_size_code(mode->bpp);
    uint16_t map_width = (uint16_t) (mode->pitch / 8);

    port_byte_out((uint16_t) (io_base + XGA_INTERRUPT_ENABLE), 0x00);
    port_byte_out((uint16_t) (io_base + XGA_INTERRUPT_STATUS), 0xFF);

    // Blank the palette and reset the display controller while it changes
    index_write(XGA_PALETTE_MASK, 0x00);
    set_display_control(DISPLAY_PREPARE);
    set_display_control(DISPLAY_RESET);

    port_byte_out((uint16_t) (io_base + XGA_OPERATING_MODE), XGA_MODE_EXTENDED);
    port_byte_out((uint16_t) (io_base + XGA_APERTURE_CONTROL), XGA_APERTURE_A0000);
    port_byte_out((uint16_t) (io_base + XGA_APERTURE_INDEX), 0);
    port_byte_out((uint16_t) (io_base + XGA_MEMORY_ACCESS), size_code);

    for (uint32_t i = 0; i < TIMING_REGISTER_COUNT; i++)
    {
        const struct timing_register * timing = &timing_registers[i];
        uint16_t value = high ? timing->value_1024 : timing->value_640;

        index_write(timing->index, (uint8_t) value);

        if (timing->size == 2)
        {
            index_write((uint8_t) (timing->index + 1), (uint8_t) (value >> 8));
        }
    }

    index_write(XGA_SPRITE_CONTROL, 0x00);
    index_write(XGA_START_ADDRESS, 0x00);
    index_write(XGA_START_ADDRESS + 1, 0x00);
    index_write(XGA_START_ADDRESS + 2, 0x00);
    index_write(XGA_PIXEL_MAP_WIDTH, (uint8_t) map_width);
    index_write(XGA_PIXEL_MAP_WIDTH + 1, (uint8_t) (map_width >> 8));
    index_write(XGA_DISPLAY_CONTROL2, size_code);
    index_write(XGA_CLOCK_SELECT, high ? CLOCK_1024 : CLOCK_640);
    index_write(XGA_CLOCK_SELECT2, 0x00);
    index_write(XGA_BORDER_COLOR, 0x00);

    // The palette has 8 bits for each color, in red, green, blue order
    index_write(XGA_PALETTE_SEQUENCE, 0x00);
    index_write(XGA_PALETTE_INDEX, 0x00);
    index_write(XGA_PALETTE_INDEX + 1, 0x00);

    for (uint8_t color = 0; color < 16; color++)
    {
        uint32_t rgb = video_palette_rgb(color, palette_style);

        index_write(XGA_PALETTE_DATA, (uint8_t) (rgb >> 16));
        index_write(XGA_PALETTE_DATA, (uint8_t) (rgb >> 8));
        index_write(XGA_PALETTE_DATA, (uint8_t) rgb);
    }

    index_write(XGA_PALETTE_MASK, 0xFF);
    set_display_control(high ? DISPLAY_ON_1024 : DISPLAY_ON_640);
    return TRUE;
}

void xga_leave(void)
{
    set_display_control(DISPLAY_PREPARE);
    set_display_control(DISPLAY_RESET);
    port_byte_out((uint16_t) (io_base + XGA_APERTURE_CONTROL), 0x00);
    port_byte_out((uint16_t) (io_base + XGA_OPERATING_MODE), XGA_MODE_VGA);
}
