/* DESCRIPTION: E93 Framebuffer Console Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "framebuffer.h"

#include "font.h"
#include "vga.h"

#include <stddef.h>
#include <stdint.h>

#define BANK_SIZE 0x10000

// The distance of the banks of scan lines
#define LINE_BANK_SIZE 0x2000

static struct framebuffer * current = NULL;
static uint32_t current_bank = 0xFFFFFFFF;

// Bytes for a number of pixels; 15 bits per pixel take 2 bytes
static uint32_t pixel_bytes(uint32_t pixels)
{
    uint8_t bpp = (current->bpp == 15) ? 16 : current->bpp;

    return pixels * bpp / 8;
}

// The offset of a scan line
static uint32_t line_offset(uint32_t y)
{
    if (current->line_banks > 1)
    {
        return (y % current->line_banks) * LINE_BANK_SIZE + (y / current->line_banks) * current->pitch;
    }

    return y * current->pitch;
}

// Writes bytes at an offset of the framebuffer, through the banks of a
// window if it has them
static void write_bytes(uint32_t offset, const uint8_t * bytes, uint32_t count)
{
    if (current->set_bank == NULL)
    {
        volatile uint8_t * memory = current->base + offset;

        for (uint32_t i = 0; i < count; i++)
        {
            memory[i] = bytes[i];
        }

        return;
    }

    while (count > 0)
    {
        uint32_t bank = offset / BANK_SIZE;
        uint32_t in_bank = offset % BANK_SIZE;
        uint32_t part = BANK_SIZE - in_bank;

        if (part > count)
        {
            part = count;
        }

        if (bank != current_bank)
        {
            current->set_bank(bank);
            current_bank = bank;
        }

        for (uint32_t i = 0; i < part; i++)
        {
            current->base[in_bank + i] = bytes[i];
        }

        offset += part;
        bytes += part;
        count -= part;
    }
}

// Makes the bytes of 8 pixels, a bit of bits for each: set bits get the
// foreground value, the others the background value
static uint32_t make_pixels(uint8_t bits, uint32_t foreground, uint32_t background, uint8_t bytes[32])
{
    uint32_t count = pixel_bytes(8);

    for (uint32_t i = 0; i < count; i++)
    {
        bytes[i] = 0;
    }

    for (uint8_t x = 0; x < 8; x++)
    {
        uint32_t value = (bits & (0x80 >> x)) ? foreground : background;

        switch (current->bpp)
        {
            case 1:
                if (value & 1)
                {
                    bytes[0] |= current->lsb_first ? (uint8_t) (1 << x) : (uint8_t) (0x80 >> x);
                }
                break;
            case 2:
                // Four pixels in a byte, the first in the high bits
                bytes[x / 4] |= (uint8_t) ((value & 0x03) << (6 - 2 * (x % 4)));
                break;
            case 4:
            {
                // Two pixels in a byte; the first is in the high nibble,
                // or in the low one when lsb_first is set
                uint8_t high = (uint8_t) (((x & 1) == 0) != (current->lsb_first != 0));

                bytes[x / 2] |= (uint8_t) ((value & 0x0F) << (high ? 4 : 0));
                break;
            }
            case 8:
                bytes[x] = (uint8_t) value;
                break;
            case 15:
            case 16:
                bytes[x * 2] = (uint8_t) value;
                bytes[x * 2 + 1] = (uint8_t) (value >> 8);
                break;
            case 24:
                bytes[x * 3] = (uint8_t) value;
                bytes[x * 3 + 1] = (uint8_t) (value >> 8);
                bytes[x * 3 + 2] = (uint8_t) (value >> 16);
                break;
            default:
                bytes[x * 4] = (uint8_t) value;
                bytes[x * 4 + 1] = (uint8_t) (value >> 8);
                bytes[x * 4 + 2] = (uint8_t) (value >> 16);
                bytes[x * 4 + 3] = (uint8_t) (value >> 24);
                break;
        }
    }

    return count;
}

void framebuffer_use(struct framebuffer * framebuffer)
{
    current = framebuffer;
    current_bank = 0xFFFFFFFF;
}

void framebuffer_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor)
{
    if (current == NULL)
    {
        return;
    }

    uint8_t height = current->char_height;
    const uint8_t * glyph = font_unicode_glyph(character, height);
    uint32_t foreground = current->pixels[attribute & 0x0F];
    uint32_t background = current->pixels[(attribute >> 4) & 0x07];  // Bit 7 blinks in text modes
    uint32_t first_line = (uint32_t) row * height;
    uint32_t column_offset = pixel_bytes((uint32_t) col * 8);
    uint8_t bytes[32];

    for (uint8_t line = 0; line < height; line++)
    {
        uint32_t count = make_pixels(vga_cell_line_bits(glyph, line, height, cursor), foreground, background, bytes);

        write_bytes(line_offset(first_line + line) + column_offset, bytes, count);
    }
}

void framebuffer_fill(uint8_t color)
{
    if (current == NULL)
    {
        return;
    }

    // A line of the color, written 8 pixels at a time
    uint8_t bytes[32];
    uint32_t count = make_pixels(0, 0, current->pixels[color & 0x0F], bytes);
    uint32_t line_bytes = pixel_bytes(current->width);

    for (uint32_t y = 0; y < current->height; y++)
    {
        uint32_t offset = line_offset(y);

        if (current->set_bank == NULL && current->bpp != 24 && count >= 4 &&
            ((uintptr_t) current->base + offset) % 4 == 0)
        {
            // Whole 32-bit words: 4, 8, 15, 16 and 32 bits per pixel
            volatile uint32_t * words = (volatile uint32_t *) (current->base + offset);
            uint32_t word = (uint32_t) bytes[0] | ((uint32_t) bytes[1] << 8) | ((uint32_t) bytes[2] << 16) |
                            ((uint32_t) bytes[3] << 24);

            for (uint32_t i = 0; i < line_bytes / 4; i++)
            {
                words[i] = word;
            }

            for (uint32_t i = line_bytes & ~3u; i < line_bytes; i++)
            {
                current->base[offset + i] = bytes[i % 4];
            }

            continue;
        }

        for (uint32_t x = 0; x < line_bytes; x += count)
        {
            write_bytes(offset + x, bytes, (line_bytes - x < count) ? line_bytes - x : count);
        }
    }
}
