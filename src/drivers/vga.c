/* DESCRIPTION: E93 VGA Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "vga.h"

#include "font.h"
#include "../cpu/ports.h"

#include <stddef.h>
#include <stdint.h>

// VGA I/O Ports

#define VGA_PORT_ATTRIBUTE     0x3C0  // Index and data, chosen by a flip-flop
#define VGA_PORT_MISC_WRITE    0x3C2
#define VGA_PORT_SEQ_INDEX     0x3C4
#define VGA_PORT_SEQ_DATA      0x3C5
#define VGA_PORT_DAC_MASK      0x3C6
#define VGA_PORT_DAC_WRITE     0x3C8
#define VGA_PORT_DAC_DATA      0x3C9
#define VGA_PORT_GC_INDEX      0x3CE
#define VGA_PORT_GC_DATA       0x3CF
#define VGA_PORT_MISC_READ     0x3CC
#define VGA_PORT_CRTC_COLOR    0x3D4  // Index; the data port is the next one
#define VGA_PORT_CRTC_MONO     0x3B4
#define VGA_INPUT_STATUS_OFFSET 6     // 3DAh or 3BAh; reading it resets the attribute flip-flop

// Register numbers used directly by the driver

#define SEQ_RESET          0x00
#define SEQ_MAP_MASK       0x02
#define SEQ_MEMORY_MODE    0x04
#define GC_SET_RESET_ENABLE 0x01
#define GC_DATA_ROTATE     0x03
#define GC_READ_MAP        0x04
#define GC_MODE            0x05
#define GC_MISC            0x06
#define GC_BIT_MASK        0x08
#define CRTC_HBLANK_END    0x03
#define CRTC_VRETRACE_END  0x11

#define ATTRIBUTE_VIDEO_ENABLE 0x20   // Palette address source bit

// Video memory windows

#define VGA_GRAPHICS_MEMORY ((volatile uint8_t *) 0xA0000)
#define VGA_WINDOW_SIZE     0x10000   // 64 KB, one bit plane

// The font in plane 2 has a 32 byte slot for each of the 256 characters
#define FONT_CHARS      256
#define FONT_SLOT_SIZE  32


// Register values of the modes. The values are the documented VGA timings
// (IBM VGA BIOS modes, Mode X and Mode Y); the 80x50 and 90 column modes
// change the character height and the horizontal timing of them.

// 40x25 text, 9x16 characters with a halved dot clock (BIOS mode 01h)
static const struct vga_registers registers_text_40x25 = {
    0x67,
    {0x03, 0x08, 0x03, 0x00, 0x02},
    {0x2D, 0x27, 0x28, 0x90, 0x2B, 0xA0, 0xBF, 0x1F,
     0x00, 0x4F, 0x0D, 0x0E, 0x00, 0x00, 0x00, 0x00,
     0x9C, 0x8E, 0x8F, 0x14, 0x1F, 0x96, 0xB9, 0xA3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0xFF},
    0x0C, 0x0F, 0x08
};

// 80x25 text, 9x16 characters (BIOS mode 03h)
static const struct vga_registers registers_text_80x25 = {
    0x67,
    {0x03, 0x00, 0x03, 0x00, 0x02},
    {0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F,
     0x00, 0x4F, 0x0D, 0x0E, 0x00, 0x00, 0x00, 0x00,
     0x9C, 0x8E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0xFF},
    0x0C, 0x0F, 0x08
};

// 80x50 text: mode 03h with 9x8 characters
static const struct vga_registers registers_text_80x50 = {
    0x67,
    {0x03, 0x00, 0x03, 0x00, 0x02},
    {0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F,
     0x00, 0x47, 0x06, 0x07, 0x00, 0x00, 0x00, 0x00,
     0x9C, 0x8E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0xFF},
    0x0C, 0x0F, 0x08
};

// 90x30 text: 8x16 characters on 720x480. The 28 MHz dot clock of mode 03h
// gives 90 characters of 8 pixels; the vertical timing is the one of
// mode 12h.
static const struct vga_registers registers_text_90x30 = {
    0xE7,
    {0x03, 0x01, 0x03, 0x00, 0x02},
    {0x6B, 0x59, 0x5A, 0x8E, 0x60, 0x8D, 0x0B, 0x3E,
     0x00, 0x4F, 0x0D, 0x0E, 0x00, 0x00, 0x00, 0x00,
     0xEA, 0x8C, 0xDF, 0x2D, 0x1F, 0xE7, 0x04, 0xA3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0xFF},
    0x0C, 0x0F, 0x00
};

// 90x60 text: the 90x30 mode with 8x8 characters
static const struct vga_registers registers_text_90x60 = {
    0xE7,
    {0x03, 0x01, 0x03, 0x00, 0x02},
    {0x6B, 0x59, 0x5A, 0x8E, 0x60, 0x8D, 0x0B, 0x3E,
     0x00, 0x47, 0x06, 0x07, 0x00, 0x00, 0x00, 0x00,
     0xEA, 0x8C, 0xDF, 0x2D, 0x1F, 0xE7, 0x04, 0xA3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0xFF},
    0x0C, 0x0F, 0x00
};

// 640x480, 16 colors in 4 bit planes (BIOS mode 12h)
static const struct vga_registers registers_640x480x4 = {
    0xE3,
    {0x03, 0x01, 0x0F, 0x00, 0x06},
    {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E,
     0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
     0xEA, 0x8C, 0xDF, 0x28, 0x00, 0xE7, 0x04, 0xE3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
    0x01, 0x0F, 0x00
};

// 320x200, 256 colors, one byte per pixel with chain 4 (BIOS mode 13h)
static const struct vga_registers registers_320x200x8 = {
    0x63,
    {0x03, 0x01, 0x0F, 0x00, 0x0E},
    {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F,
     0x00, 0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
     0x9C, 0x8E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF},
    0x41, 0x0F, 0x00
};

// 320x240, 256 colors, unchained planes and square pixels (Mode X)
static const struct vga_registers registers_mode_x = {
    0xE3,
    {0x03, 0x01, 0x0F, 0x00, 0x06},
    {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0D, 0x3E,
     0x00, 0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
     0xEA, 0xAC, 0xDF, 0x28, 0x00, 0xE7, 0x06, 0xE3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF},
    0x41, 0x0F, 0x00
};

// 320x200, 256 colors, unchained planes: mode 13h without chain 4 (Mode Y)
static const struct vga_registers registers_mode_y = {
    0x63,
    {0x03, 0x01, 0x0F, 0x00, 0x06},
    {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F,
     0x00, 0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
     0x9C, 0x8E, 0x8F, 0x28, 0x00, 0x96, 0xB9, 0xE3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF},
    0x41, 0x0F, 0x00
};

// 80x25 monochrome text, 9x16 characters at 0xB0000 (BIOS mode 07h): the
// timing of mode 03h with the monochrome I/O addresses. The underline
// location of the BIOS (0Dh) is turned off, so that no console color is
// underlined.
static const struct vga_registers registers_mono_text = {
    0x66,
    {0x03, 0x00, 0x03, 0x00, 0x02},
    {0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F,
     0x00, 0x4F, 0x0D, 0x0E, 0x00, 0x00, 0x00, 0x00,
     0x9C, 0x8E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0A, 0x00, 0xFF},
    0x0C, 0x0F, 0x08
};

// 640x350 monochrome graphics (BIOS mode 0Fh): planes 0 and 2 are shown,
// with the monochrome I/O addresses
static const struct vga_registers registers_640x350_mono = {
    0xA2,
    {0x03, 0x01, 0x0F, 0x00, 0x06},
    {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F,
     0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
     0x83, 0x85, 0x5D, 0x28, 0x0F, 0x63, 0xBA, 0xE3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x05, 0xFF},
    0x01, 0x05, 0x00
};

// 640x480, 2 colors (BIOS mode 11h): the timing of mode 12h with only
// plane 0 shown
static const struct vga_registers registers_640x480_mono = {
    0xE3,
    {0x03, 0x01, 0x0F, 0x00, 0x06},
    {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E,
     0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
     0xEA, 0x8C, 0xDF, 0x28, 0x00, 0xE7, 0x04, 0xC3,
     0xFF},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x01, 0xFF},
    0x01, 0x01, 0x00
};

#define TEXT VIDEO_MODEL_TEXT
#define PLANAR VIDEO_MODEL_PLANAR
#define MONO VIDEO_FLAG_MONO

// The VGA modes of the VIDMODE command; the index is the mode number.
// Modes 0-8 keep their numbers, which GRUB menus use (vga_mode=N).
static const struct vga_mode vga_modes[] = {
    {"mode 01h", TEXT, 0, 0, 40, 25, 40, 25, 16, 0xB8000, &registers_text_40x25},
    {"mode 03h", TEXT, 0, 0, 80, 25, 80, 25, 16, 0xB8000, &registers_text_80x25},
    {"", TEXT, 0, 0, 80, 50, 80, 50, 8, 0xB8000, &registers_text_80x50},
    {"", TEXT, 0, 0, 90, 30, 90, 30, 16, 0xB8000, &registers_text_90x30},
    {"", TEXT, 0, 0, 90, 60, 90, 60, 8, 0xB8000, &registers_text_90x60},
    {"mode 12h", PLANAR, 0, 4, 640, 480, 80, 30, 16, 0xA0000, &registers_640x480x4},
    {"mode 13h", VIDEO_MODEL_CHAIN4, 0, 8, 320, 200, 40, 25, 8, 0xA0000, &registers_320x200x8},
    {"Mode X", VIDEO_MODEL_UNCHAINED, 0, 8, 320, 240, 40, 30, 8, 0xA0000, &registers_mode_x},
    {"Mode Y", VIDEO_MODEL_UNCHAINED, 0, 8, 320, 200, 40, 25, 8, 0xA0000, &registers_mode_y},
    {"mode 07h", TEXT, MONO, 0, 80, 25, 80, 25, 16, 0xB0000, &registers_mono_text},
    {"mode 0Fh", PLANAR, MONO, 2, 640, 350, 80, 21, 16, 0xA0000, &registers_640x350_mono},
    {"mode 11h", PLANAR, MONO, 1, 640, 480, 80, 30, 16, 0xA0000, &registers_640x480_mono}
};

#undef TEXT
#undef PLANAR
#undef MONO

#define VGA_MODE_COUNT (sizeof(vga_modes) / sizeof(vga_modes[0]))

// What the console draws on in graphics modes: a VGA mode, or a planar
// Super VGA mode
static struct
{
    uint8_t model;           // VIDEO_MODEL_TEXT when nothing is drawn
    uint16_t width;
    uint16_t height;
    uint32_t pitch;          // Bytes per scan line (of a plane)
    uint8_t char_height;
    uint8_t rows;
    uint8_t graphics_mode;   // Graphics controller register 5 of the mode
} surface = {VIDEO_MODEL_TEXT, 0, 0, 0, 16, 0, 0};


// Register Access

static void seq_write(uint8_t index, uint8_t value)
{
    port_byte_out(VGA_PORT_SEQ_INDEX, index);
    port_byte_out(VGA_PORT_SEQ_DATA, value);
}

static void gc_write(uint8_t index, uint8_t value)
{
    port_byte_out(VGA_PORT_GC_INDEX, index);
    port_byte_out(VGA_PORT_GC_DATA, value);
}

static uint8_t gc_read(uint8_t index)
{
    port_byte_out(VGA_PORT_GC_INDEX, index);
    return port_byte_in(VGA_PORT_GC_DATA);
}

static void crtc_write(uint8_t index, uint8_t value)
{
    uint16_t port = vga_crtc_port();

    port_byte_out(port, index);
    port_byte_out((uint16_t) (port + 1), value);
}

static uint8_t crtc_read(uint8_t index)
{
    uint16_t port = vga_crtc_port();

    port_byte_out(port, index);
    return port_byte_in((uint16_t) (port + 1));
}

// The flip-flop must be in the index state, see attribute_reset()
static void attribute_write(uint8_t index, uint8_t value)
{
    port_byte_out(VGA_PORT_ATTRIBUTE, index);
    port_byte_out(VGA_PORT_ATTRIBUTE, value);
}

static void attribute_reset(void)
{
    port_byte_in((uint16_t) (vga_crtc_port() + VGA_INPUT_STATUS_OFFSET));
}

static void write_sequencer_and_graphics(const struct vga_registers * registers)
{
    for (uint8_t i = 1; i < 5; i++)
    {
        seq_write(i, registers->sequencer[i]);
    }

    for (uint8_t i = 0; i < 9; i++)
    {
        gc_write(i, registers->graphics[i]);
    }
}

static void write_registers(const struct vga_registers * registers, uint8_t mono)
{
    // Hold the sequencer in reset while the clock changes
    seq_write(SEQ_RESET, 0x01);
    port_byte_out(VGA_PORT_MISC_WRITE, registers->misc_output);
    seq_write(SEQ_RESET, 0x03);

    // Remove the write protection of CRTC registers 0-7 and keep it off
    crtc_write(CRTC_VRETRACE_END, crtc_read(CRTC_VRETRACE_END) & 0x7F);

    for (uint8_t i = 0; i < 25; i++)
    {
        uint8_t value = registers->crtc[i];

        if (i == CRTC_HBLANK_END)
        {
            value |= 0x80;
        }
        else if (i == CRTC_VRETRACE_END)
        {
            value &= 0x7F;
        }

        crtc_write(i, value);
    }

    write_sequencer_and_graphics(registers);

    // Palette registers point to the first 16 DAC colors in every mode;
    // in monochrome graphics modes, every pixel that is on is white
    attribute_reset();

    for (uint8_t i = 0; i < 16; i++)
    {
        uint8_t entry = i;

        if (mono && (registers->attribute_mode & 0x01))
        {
            entry = (i != 0) ? 0x0F : 0x00;
        }

        attribute_write(i, entry);
    }

    attribute_write(0x10, registers->attribute_mode);
    attribute_write(0x11, 0x00);  // Black overscan
    attribute_write(0x12, registers->plane_enable);
    attribute_write(0x13, registers->attribute_panning);
    attribute_write(0x14, 0x00);
}

// Turns off the display while the registers are changed
static void display_off(void)
{
    attribute_reset();
    port_byte_out(VGA_PORT_ATTRIBUTE, 0x00);
}

static void display_on(void)
{
    attribute_reset();
    port_byte_out(VGA_PORT_ATTRIBUTE, ATTRIBUTE_VIDEO_ENABLE);
}

// Maps the bit planes chosen by plane_mask to 0xA0000 for writes, one byte
// per address, and plane 2 for reads. The mode registers are written again
// afterwards with write_sequencer_and_graphics().
static void begin_plane_access(uint8_t plane_mask)
{
    seq_write(SEQ_MAP_MASK, plane_mask);
    seq_write(SEQ_MEMORY_MODE, 0x06);       // No chain 4, no odd/even
    gc_write(GC_SET_RESET_ENABLE, 0x00);
    gc_write(GC_DATA_ROTATE, 0x00);
    gc_write(GC_READ_MAP, 0x02);
    gc_write(GC_MODE, 0x00);                // Write mode 0, no odd/even
    gc_write(GC_MISC, 0x04);                // 64 KB window at 0xA0000
    gc_write(GC_BIT_MASK, 0xFF);
}

// Loads the text mode font (code page 437) into plane 2, the memory of the
// character generator
static void load_font(uint8_t char_height)
{
    volatile uint8_t * plane = VGA_GRAPHICS_MEMORY;
    const uint8_t * font = (char_height == 8) ? font_text_8 : font_text_16;

    begin_plane_access(0x04);

    for (int c = 0; c < FONT_CHARS; c++)
    {
        for (int line = 0; line < FONT_SLOT_SIZE; line++)
        {
            plane[c * FONT_SLOT_SIZE + line] = (line < char_height) ? font[c * char_height + line] : 0;
        }
    }
}

static void fill_memory(volatile uint8_t * memory, uint8_t value, uint32_t size)
{
    for (uint32_t i = 0; i < size; i++)
    {
        memory[i] = value;
    }
}


// Public Kernel API Definitions

uint16_t vga_crtc_port(void)
{
    return (port_byte_in(VGA_PORT_MISC_READ) & 0x01) ? VGA_PORT_CRTC_COLOR : VGA_PORT_CRTC_MONO;
}

// Loads the first 16 DAC entries, which have 6 bits for each color
void vga_load_palette(uint8_t style)
{
    port_byte_out(VGA_PORT_DAC_MASK, 0xFF);
    port_byte_out(VGA_PORT_DAC_WRITE, 0);

    for (uint8_t color = 0; color < 16; color++)
    {
        uint32_t rgb = video_palette_rgb(color, style);

        port_byte_out(VGA_PORT_DAC_DATA, (uint8_t) ((rgb >> 18) & 0x3F));
        port_byte_out(VGA_PORT_DAC_DATA, (uint8_t) ((rgb >> 10) & 0x3F));
        port_byte_out(VGA_PORT_DAC_DATA, (uint8_t) ((rgb >> 2) & 0x3F));
    }
}

void vga_set_identity_palette(void)
{
    attribute_reset();

    for (uint8_t i = 0; i < 16; i++)
    {
        attribute_write(i, i);
    }

    // Writing the index register without bit 5 turned the display off
    display_on();
}

uint8_t vga_get_mode_count(void)
{
    return VGA_MODE_COUNT;
}

const struct vga_mode * vga_get_mode(uint8_t index)
{
    if (index >= VGA_MODE_COUNT)
    {
        return NULL;
    }

    return &vga_modes[index];
}

uint8_t vga_set_mode(uint8_t index, uint8_t palette_style)
{
    const struct vga_mode * mode = vga_get_mode(index);

    if (mode == NULL)
    {
        return 0;
    }

    uint8_t mono = (mode->flags & VIDEO_FLAG_MONO) != 0;

    display_off();
    write_registers(mode->registers, mono);

    // Clear all 4 planes; text modes also get the font in plane 2
    begin_plane_access(0x0F);
    fill_memory(VGA_GRAPHICS_MEMORY, 0, VGA_WINDOW_SIZE);

    if (mode->model == VIDEO_MODEL_TEXT)
    {
        load_font(mode->char_height);
    }

    write_sequencer_and_graphics(mode->registers);
    vga_load_palette(palette_style);
    display_on();

    surface.model = mode->model;
    surface.width = mode->width;
    surface.height = mode->height;
    surface.char_height = mode->char_height;
    surface.rows = mode->rows;
    surface.graphics_mode = mode->registers->graphics[GC_MODE];

    if (mode->model == VIDEO_MODEL_PLANAR)
    {
        surface.pitch = mode->width / 8;
    }
    else if (mode->model == VIDEO_MODEL_UNCHAINED)
    {
        surface.pitch = mode->width / 4;
    }
    else
    {
        surface.pitch = mode->width;
    }

    return 1;
}

static void use_planar_surface(uint16_t width, uint16_t height, uint32_t pitch, uint8_t char_height, uint8_t rows,
                               uint8_t graphics_mode)
{
    surface.model = VIDEO_MODEL_PLANAR;
    surface.width = width;
    surface.height = height;
    surface.pitch = pitch;
    surface.char_height = char_height;
    surface.rows = rows;
    surface.graphics_mode = graphics_mode;

    // Write mode 0 with all planes and bits, whatever the BIOS left
    seq_write(SEQ_MAP_MASK, 0x0F);
    gc_write(GC_SET_RESET_ENABLE, 0x00);
    gc_write(GC_DATA_ROTATE, 0x00);
    gc_write(GC_BIT_MASK, 0xFF);
}

void vga_use_planar_surface(uint16_t width, uint16_t height, uint32_t pitch, uint8_t char_height, uint8_t rows)
{
    use_planar_surface(width, height, pitch, char_height, rows, gc_read(GC_MODE));
}

void vga_use_ega_surface(uint16_t width, uint16_t height, uint32_t pitch, uint8_t char_height, uint8_t rows)
{
    // The EGA registers cannot be read; its BIOS sets the graphics mode
    // register of the 16 color modes to 0 (write mode 0, read mode 0)
    use_planar_surface(width, height, pitch, char_height, rows, 0x00);
}

// A scan line of a character cell with the cursor: the underline fills the
// last scan line, the block shows the character in reverse
uint8_t vga_cell_line_bits(const uint8_t * glyph, uint8_t line, uint8_t height, uint8_t cursor)
{
    if (cursor == VGA_CURSOR_BLOCK)
    {
        return (uint8_t) ~glyph[line];
    }

    if (cursor == VGA_CURSOR_UNDERLINE && line == height - 1)
    {
        return 0xFF;
    }

    return glyph[line];
}

// Draws a character cell of the text console with the Unicode font. The
// cursor is like the text mode cursor of E93.
void vga_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor)
{
    if (surface.model == VIDEO_MODEL_TEXT)
    {
        return;
    }

    volatile uint8_t * memory = VGA_GRAPHICS_MEMORY;
    uint8_t height = surface.char_height;
    const uint8_t * glyph = font_unicode_glyph(character, height);
    uint8_t foreground = attribute & 0x0F;
    uint8_t background = (attribute >> 4) & 0x07;  // Bit 7 blinks in text modes
    uint32_t y = (uint32_t) row * height;
    uint32_t pitch = surface.pitch;

    if (surface.model == VIDEO_MODEL_PLANAR)
    {
        // A byte holds 8 pixels of one plane; write each plane on its own
        uint32_t address = y * pitch + (uint32_t) col;

        for (uint8_t plane = 0; plane < 4; plane++)
        {
            uint8_t foreground_bits = ((foreground >> plane) & 1) ? 0xFF : 0x00;
            uint8_t background_bits = ((background >> plane) & 1) ? 0xFF : 0x00;

            seq_write(SEQ_MAP_MASK, (uint8_t) (1 << plane));

            for (uint8_t line = 0; line < height; line++)
            {
                uint8_t bits = vga_cell_line_bits(glyph, line, height, cursor);

                memory[address + line * pitch] =
                    (uint8_t) ((bits & foreground_bits) | (~bits & background_bits));
            }
        }

        seq_write(SEQ_MAP_MASK, 0x0F);
    }
    else if (surface.model == VIDEO_MODEL_CHAIN4)
    {
        uint32_t address = y * pitch + (uint32_t) col * 8;

        for (uint8_t line = 0; line < height; line++)
        {
            uint8_t bits = vga_cell_line_bits(glyph, line, height, cursor);

            for (uint8_t x = 0; x < 8; x++)
            {
                memory[address + x] = (bits & (0x80 >> x)) ? foreground : background;
            }

            address += pitch;
        }
    }
    else
    {
        // Pixel x is in plane x % 4 at address x / 4, so each plane holds
        // 2 pixels of a cell: columns p and p + 4.
        uint32_t address = y * pitch + (uint32_t) col * 2;

        for (uint8_t plane = 0; plane < 4; plane++)
        {
            seq_write(SEQ_MAP_MASK, (uint8_t) (1 << plane));

            for (uint8_t line = 0; line < height; line++)
            {
                uint8_t bits = vga_cell_line_bits(glyph, line, height, cursor);
                uint32_t line_address = address + line * pitch;

                memory[line_address] = (bits & (0x80 >> plane)) ? foreground : background;
                memory[line_address + 1] = (bits & (0x80 >> (plane + 4))) ? foreground : background;
            }
        }

        seq_write(SEQ_MAP_MASK, 0x0F);
    }
}

void vga_fill_screen(uint8_t color)
{
    if (surface.model == VIDEO_MODEL_TEXT)
    {
        return;
    }

    uint32_t size = surface.pitch * surface.height;

    if (surface.model == VIDEO_MODEL_PLANAR)
    {
        for (uint8_t plane = 0; plane < 4; plane++)
        {
            seq_write(SEQ_MAP_MASK, (uint8_t) (1 << plane));
            fill_memory(VGA_GRAPHICS_MEMORY, ((color >> plane) & 1) ? 0xFF : 0x00, size);
        }

        seq_write(SEQ_MAP_MASK, 0x0F);
    }
    else
    {
        // In Mode X and Y, the map mask is 0x0F, so a write sets 4 pixels
        fill_memory(VGA_GRAPHICS_MEMORY, color, size);
    }
}

void vga_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint8_t color)
{
    volatile uint8_t * memory = VGA_GRAPHICS_MEMORY;
    uint32_t pitch = surface.pitch;

    if (surface.model == VIDEO_MODEL_PLANAR)
    {
        // Write mode 2: the written byte is the color of all four planes,
        // and the bit mask chooses the pixels; the others come from the
        // latches, which a read of the address fills
        gc_write(GC_MODE, (uint8_t) ((surface.graphics_mode & 0xFC) | 0x02));

        uint32_t first = x / 8;
        uint32_t last = (x + width - 1) / 8;
        uint8_t first_mask = (uint8_t) (0xFF >> (x % 8));
        uint8_t last_mask = (uint8_t) (0xFF << (7 - (x + width - 1) % 8));

        for (uint32_t column = first; column <= last; column++)
        {
            uint8_t mask = 0xFF;

            if (column == first)
            {
                mask &= first_mask;
            }

            if (column == last)
            {
                mask &= last_mask;
            }

            gc_write(GC_BIT_MASK, mask);

            for (uint32_t line = y; line < y + height; line++)
            {
                volatile uint8_t * address = memory + line * pitch + column;

                (void) *address;
                *address = color;
            }
        }

        gc_write(GC_BIT_MASK, 0xFF);
        gc_write(GC_MODE, surface.graphics_mode);
    }
    else if (surface.model == VIDEO_MODEL_CHAIN4)
    {
        for (uint32_t line = y; line < y + height; line++)
        {
            fill_memory(memory + line * pitch + x, color, width);
        }
    }
    else if (surface.model == VIDEO_MODEL_UNCHAINED)
    {
        // Pixel x is in plane x % 4 at address x / 4
        for (uint8_t plane = 0; plane < 4; plane++)
        {
            uint32_t column = x + (uint32_t) ((plane - x % 4 + 4) % 4);

            if (column >= x + width)
            {
                continue;
            }

            seq_write(SEQ_MAP_MASK, (uint8_t) (1 << plane));

            for (uint32_t line = y; line < y + height; line++)
            {
                for (uint32_t pixel = column; pixel < x + width; pixel += 4)
                {
                    memory[line * pitch + pixel / 4] = color;
                }
            }
        }

        seq_write(SEQ_MAP_MASK, 0x0F);
    }
}

// Moves the picture up by one text row. The last row keeps its old pixels;
// the console draws it again.
void vga_scroll_up(void)
{
    if (surface.model == VIDEO_MODEL_TEXT)
    {
        return;
    }

    volatile uint8_t * memory = VGA_GRAPHICS_MEMORY;
    uint32_t row_size = surface.pitch * surface.char_height;
    uint32_t move_size = row_size * (uint32_t) (surface.rows - 1);

    if (surface.model == VIDEO_MODEL_CHAIN4)
    {
        for (uint32_t i = 0; i < move_size; i++)
        {
            memory[i] = memory[i + row_size];
        }
    }
    else
    {
        // Write mode 1 copies the 4 planes of an address through the
        // latches, which a read of the source address fills.
        gc_write(GC_MODE, (uint8_t) ((surface.graphics_mode & 0xFC) | 0x01));

        for (uint32_t i = 0; i < move_size; i++)
        {
            uint8_t latch_load = memory[i + row_size];
            memory[i] = latch_load;
        }

        gc_write(GC_MODE, surface.graphics_mode);
    }
}
