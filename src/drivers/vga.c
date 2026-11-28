/* DESCRIPTION: E93 VGA Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "vga.h"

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
#define VGA_PORT_CRTC_INDEX    0x3D4
#define VGA_PORT_CRTC_DATA     0x3D5
#define VGA_PORT_INPUT_STATUS  0x3DA  // Reading it resets the attribute flip-flop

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
    0x0C, 0x08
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
    0x0C, 0x08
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
    0x0C, 0x08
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
    0x0C, 0x00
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
    0x0C, 0x00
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
    0x01, 0x00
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
    0x41, 0x00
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
    0x41, 0x00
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
    0x41, 0x00
};

// The list shown by the VGAMODE command; the index is the mode number
static const struct vga_mode vga_modes[] = {
    {"40x25 text", "mode 01h", VGA_MEMORY_TEXT, 40, 25, 40, 25, 16, &registers_text_40x25},
    {"80x25 text", "mode 03h", VGA_MEMORY_TEXT, 80, 25, 80, 25, 16, &registers_text_80x25},
    {"80x50 text", "", VGA_MEMORY_TEXT, 80, 50, 80, 50, 8, &registers_text_80x50},
    {"90x30 text", "", VGA_MEMORY_TEXT, 90, 30, 90, 30, 16, &registers_text_90x30},
    {"90x60 text", "", VGA_MEMORY_TEXT, 90, 60, 90, 60, 8, &registers_text_90x60},
    {"640x480x4", "mode 12h", VGA_MEMORY_PLANAR_4, 640, 480, 80, 30, 16, &registers_640x480x4},
    {"320x200x8", "mode 13h", VGA_MEMORY_LINEAR_8, 320, 200, 40, 25, 8, &registers_320x200x8},
    {"320x240x8", "Mode X", VGA_MEMORY_UNCHAINED_8, 320, 240, 40, 30, 8, &registers_mode_x},
    {"320x200x8", "Mode Y", VGA_MEMORY_UNCHAINED_8, 320, 200, 40, 25, 8, &registers_mode_y}
};

#define VGA_MODE_COUNT (sizeof(vga_modes) / sizeof(vga_modes[0]))

static const struct vga_mode * current_mode = NULL;

// The BIOS font is copied from plane 2 before the first mode change, as
// graphics modes overwrite it. The 8 line font is made from it by merging
// each pair of scan lines.
static uint8_t font_16[FONT_CHARS * 16];
static uint8_t font_8[FONT_CHARS * 8];
static uint8_t font_saved = 0;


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

static void crtc_write(uint8_t index, uint8_t value)
{
    port_byte_out(VGA_PORT_CRTC_INDEX, index);
    port_byte_out(VGA_PORT_CRTC_DATA, value);
}

static uint8_t crtc_read(uint8_t index)
{
    port_byte_out(VGA_PORT_CRTC_INDEX, index);
    return port_byte_in(VGA_PORT_CRTC_DATA);
}

// The flip-flop must be in the index state, see attribute_reset()
static void attribute_write(uint8_t index, uint8_t value)
{
    port_byte_out(VGA_PORT_ATTRIBUTE, index);
    port_byte_out(VGA_PORT_ATTRIBUTE, value);
}

static void attribute_reset(void)
{
    port_byte_in(VGA_PORT_INPUT_STATUS);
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

static void write_registers(const struct vga_registers * registers)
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

    // Palette registers point to the first 16 DAC colors in every mode
    attribute_reset();

    for (uint8_t i = 0; i < 16; i++)
    {
        attribute_write(i, i);
    }

    attribute_write(0x10, registers->attribute_mode);
    attribute_write(0x11, 0x00);  // Black overscan
    attribute_write(0x12, 0x0F);  // All 4 color planes on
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

static void save_font(void)
{
    volatile uint8_t * plane = VGA_GRAPHICS_MEMORY;

    begin_plane_access(0x00);  // Read only

    for (int c = 0; c < FONT_CHARS; c++)
    {
        for (int line = 0; line < 16; line++)
        {
            font_16[c * 16 + line] = plane[c * FONT_SLOT_SIZE + line];
        }

        for (int line = 0; line < 8; line++)
        {
            font_8[c * 8 + line] = font_16[c * 16 + line * 2] | font_16[c * 16 + line * 2 + 1];
        }
    }

    font_saved = 1;
}

static void load_font(uint8_t char_height)
{
    volatile uint8_t * plane = VGA_GRAPHICS_MEMORY;
    const uint8_t * font = (char_height == 8) ? font_8 : font_16;

    begin_plane_access(0x04);

    for (int c = 0; c < FONT_CHARS; c++)
    {
        for (int line = 0; line < FONT_SLOT_SIZE; line++)
        {
            plane[c * FONT_SLOT_SIZE + line] = (line < char_height) ? font[c * char_height + line] : 0;
        }
    }
}

// Loads the 16 text mode colors into the first 16 DAC entries: bits 0-2
// are blue, green and red, bit 3 makes the color brighter.
static void load_palette(void)
{
    port_byte_out(VGA_PORT_DAC_MASK, 0xFF);
    port_byte_out(VGA_PORT_DAC_WRITE, 0);

    for (uint8_t color = 0; color < 16; color++)
    {
        uint8_t bright = (color & 0x08) ? 0x15 : 0x00;
        uint8_t red = ((color & 0x04) ? 0x2A : 0x00) + bright;
        uint8_t green = ((color & 0x02) ? 0x2A : 0x00) + bright;
        uint8_t blue = ((color & 0x01) ? 0x2A : 0x00) + bright;

        // Dark yellow is shown as brown
        if (color == 0x06)
        {
            green = 0x15;
        }

        port_byte_out(VGA_PORT_DAC_DATA, red);
        port_byte_out(VGA_PORT_DAC_DATA, green);
        port_byte_out(VGA_PORT_DAC_DATA, blue);
    }
}

static void fill_memory(volatile uint8_t * memory, uint8_t value, uint32_t size)
{
    for (uint32_t i = 0; i < size; i++)
    {
        memory[i] = value;
    }
}

static const uint8_t * glyph_of(uint8_t character)
{
    if (current_mode->char_height == 8)
    {
        return &font_8[character * 8];
    }

    return &font_16[character * 16];
}


// Public Kernel API Definitions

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

uint8_t vga_set_mode(uint8_t index)
{
    const struct vga_mode * mode = vga_get_mode(index);

    if (mode == NULL)
    {
        return 0;
    }

    // The first call runs in the text mode left by the BIOS and GRUB
    if (!font_saved)
    {
        save_font();
    }

    display_off();
    write_registers(mode->registers);

    // Clear all 4 planes; text modes also get the font in plane 2
    begin_plane_access(0x0F);
    fill_memory(VGA_GRAPHICS_MEMORY, 0, VGA_WINDOW_SIZE);

    if (mode->memory_model == VGA_MEMORY_TEXT)
    {
        load_font(mode->char_height);
    }

    write_sequencer_and_graphics(mode->registers);
    load_palette();
    display_on();

    current_mode = mode;

    return 1;
}

// Draws a character cell of the text console. The cursor is an underline
// on the last scan line, like the text mode cursor of E93.
void vga_draw_char(int col, int row, uint8_t character, uint8_t attribute, uint8_t with_cursor)
{
    if (current_mode == NULL || current_mode->memory_model == VGA_MEMORY_TEXT)
    {
        return;
    }

    volatile uint8_t * memory = VGA_GRAPHICS_MEMORY;
    const uint8_t * glyph = glyph_of(character);
    uint8_t height = current_mode->char_height;
    uint8_t foreground = attribute & 0x0F;
    uint8_t background = (attribute >> 4) & 0x07;  // Bit 7 blinks in text modes
    uint32_t y = (uint32_t) row * height;

    if (current_mode->memory_model == VGA_MEMORY_PLANAR_4)
    {
        // A byte holds 8 pixels of one plane; write each plane on its own
        uint32_t bytes_per_line = current_mode->width / 8;
        uint32_t address = y * bytes_per_line + (uint32_t) col;

        for (uint8_t plane = 0; plane < 4; plane++)
        {
            uint8_t foreground_bits = ((foreground >> plane) & 1) ? 0xFF : 0x00;
            uint8_t background_bits = ((background >> plane) & 1) ? 0xFF : 0x00;

            seq_write(SEQ_MAP_MASK, (uint8_t) (1 << plane));

            for (uint8_t line = 0; line < height; line++)
            {
                uint8_t bits = (with_cursor && line == height - 1) ? 0xFF : glyph[line];

                memory[address + line * bytes_per_line] =
                    (uint8_t) ((bits & foreground_bits) | (~bits & background_bits));
            }
        }

        seq_write(SEQ_MAP_MASK, 0x0F);
    }
    else if (current_mode->memory_model == VGA_MEMORY_LINEAR_8)
    {
        uint32_t address = y * current_mode->width + (uint32_t) col * 8;

        for (uint8_t line = 0; line < height; line++)
        {
            uint8_t bits = (with_cursor && line == height - 1) ? 0xFF : glyph[line];

            for (uint8_t x = 0; x < 8; x++)
            {
                memory[address + x] = (bits & (0x80 >> x)) ? foreground : background;
            }

            address += current_mode->width;
        }
    }
    else
    {
        // Pixel x is in plane x % 4 at address x / 4, so each plane holds
        // 2 pixels of a cell: columns p and p + 4.
        uint32_t bytes_per_line = current_mode->width / 4;
        uint32_t address = y * bytes_per_line + (uint32_t) col * 2;

        for (uint8_t plane = 0; plane < 4; plane++)
        {
            seq_write(SEQ_MAP_MASK, (uint8_t) (1 << plane));

            for (uint8_t line = 0; line < height; line++)
            {
                uint8_t bits = (with_cursor && line == height - 1) ? 0xFF : glyph[line];
                uint32_t line_address = address + line * bytes_per_line;

                memory[line_address] = (bits & (0x80 >> plane)) ? foreground : background;
                memory[line_address + 1] = (bits & (0x80 >> (plane + 4))) ? foreground : background;
            }
        }

        seq_write(SEQ_MAP_MASK, 0x0F);
    }
}

void vga_fill_screen(uint8_t color)
{
    if (current_mode == NULL || current_mode->memory_model == VGA_MEMORY_TEXT)
    {
        return;
    }

    uint32_t pixels = (uint32_t) current_mode->width * current_mode->height;

    if (current_mode->memory_model == VGA_MEMORY_PLANAR_4)
    {
        for (uint8_t plane = 0; plane < 4; plane++)
        {
            seq_write(SEQ_MAP_MASK, (uint8_t) (1 << plane));
            fill_memory(VGA_GRAPHICS_MEMORY, ((color >> plane) & 1) ? 0xFF : 0x00, pixels / 8);
        }

        seq_write(SEQ_MAP_MASK, 0x0F);
    }
    else if (current_mode->memory_model == VGA_MEMORY_LINEAR_8)
    {
        fill_memory(VGA_GRAPHICS_MEMORY, color, pixels);
    }
    else
    {
        // The map mask is 0x0F, so a write sets 4 pixels
        fill_memory(VGA_GRAPHICS_MEMORY, color, pixels / 4);
    }
}

// Moves the picture up by one text row. The last row keeps its old pixels;
// the console draws it again.
void vga_scroll_up(void)
{
    if (current_mode == NULL || current_mode->memory_model == VGA_MEMORY_TEXT)
    {
        return;
    }

    volatile uint8_t * memory = VGA_GRAPHICS_MEMORY;
    uint32_t bytes_per_line = current_mode->width;

    if (current_mode->memory_model == VGA_MEMORY_PLANAR_4)
    {
        bytes_per_line = current_mode->width / 8;
    }
    else if (current_mode->memory_model == VGA_MEMORY_UNCHAINED_8)
    {
        bytes_per_line = current_mode->width / 4;
    }

    uint32_t row_size = bytes_per_line * current_mode->char_height;
    uint32_t move_size = row_size * (uint32_t) (current_mode->rows - 1);

    if (current_mode->memory_model == VGA_MEMORY_LINEAR_8)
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
        gc_write(GC_MODE, (uint8_t) ((current_mode->registers->graphics[GC_MODE] & 0xFC) | 0x01));

        for (uint32_t i = 0; i < move_size; i++)
        {
            uint8_t latch_load = memory[i + row_size];
            memory[i] = latch_load;
        }

        gc_write(GC_MODE, current_mode->registers->graphics[GC_MODE]);
    }
}
