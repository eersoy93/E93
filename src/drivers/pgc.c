/* DESCRIPTION: E93 IBM Professional Graphics Controller Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "pgc.h"

#include "font.h"
#include "isa.h"
#include "vga.h"

#include <stdint.h>

// The shared memory: the FIFO of the commands (256 bytes) and its
// pointers, which are offsets in it. The host moves the write pointer, the
// PGC the read pointer; the FIFO is full when the write pointer is one
// before the read pointer.
#define PGC_SHARED_MEMORY   0xC6000
#define PGC_COMMAND_FIFO    0x000
#define PGC_COMMAND_WRITE   0x300
#define PGC_COMMAND_READ    0x301
#define PGC_WARM_RESTART    0x307  // The firmware clears it when it has restarted
#define PGC_ERROR_ENABLE    0x308  // 0: errors are not reported
#define PGC_VERSION         0x3F8  // Two bytes

// How long the PGC may take to restart, or to make room in the FIFO
#define PGC_RESTART_TIMEOUT_MS  500
#define PGC_FIFO_TIMEOUT_MS     200

static volatile uint8_t * shared(void)
{
    uintptr_t address = PGC_SHARED_MEMORY;

    // Hide the fixed address from the optimizer (see get_video_colored_type()
    // of screen.c)
    asm("" : "+r"(address));
    return (volatile uint8_t *) address;
}

// TRUE while the PGC takes the commands; a PGC that stops is not waited
// for again
static boolean answering = FALSE;
static uint8_t char_height = 16;

static void send(const uint8_t * bytes, uint8_t count)
{
    volatile uint8_t * memory = shared();

    for (uint8_t i = 0; i < count && answering; i++)
    {
        uint8_t write = memory[PGC_COMMAND_WRITE];
        uint32_t waited_ms = 0;

        while ((uint8_t) (write + 1) == memory[PGC_COMMAND_READ])
        {
            if (waited_ms++ >= PGC_FIFO_TIMEOUT_MS)
            {
                answering = FALSE;
                return;
            }

            isa_delay_us(1000);
        }

        memory[PGC_COMMAND_FIFO + write] = bytes[i];
        memory[PGC_COMMAND_WRITE] = (uint8_t) (write + 1);
    }
}

boolean pgc_detect(struct pgc_info * info)
{
    volatile uint8_t * memory = shared();

    // Without a PGC there is no memory there, or it keeps the flag
    memory[PGC_WARM_RESTART] = 1;

    if (memory[PGC_WARM_RESTART] > 1)
    {
        return FALSE;
    }

    for (uint32_t waited_ms = 0; memory[PGC_WARM_RESTART] != 0; waited_ms++)
    {
        if (waited_ms >= PGC_RESTART_TIMEOUT_MS)
        {
            return FALSE;
        }

        isa_delay_us(1000);
    }

    info->version_major = memory[PGC_VERSION];
    info->version_minor = memory[PGC_VERSION + 1];
    memory[PGC_ERROR_ENABLE] = 0;
    answering = TRUE;
    return TRUE;
}

boolean pgc_set_mode(const struct video_mode * mode)
{
    uint8_t command[PGC_COMMAND_LIMIT];

    if (!answering)
    {
        return FALSE;
    }

    char_height = mode->char_height;
    send((const uint8_t *) PGC_HEX_MODE_COMMAND, sizeof(PGC_HEX_MODE_COMMAND) - 1);
    send(command, pgc_encode_display(0, command));

    for (uint8_t color = 0; color < 16; color++)
    {
        send(command, pgc_encode_lut(color, video_color_rgb(color), command));
    }

    send(command, pgc_encode_clear(0, command));
    return answering;
}

void pgc_leave(void)
{
    uint8_t command[PGC_COMMAND_LIMIT];

    send(command, pgc_encode_display(1, command));
}

void pgc_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor)
{
    const uint8_t * glyph = font_unicode_glyph(character, char_height);
    uint8_t foreground = attribute & 0x0F;
    uint8_t background = (attribute >> 4) & 0x07;  // Bit 7 blinks in text modes
    uint8_t command[PGC_COMMAND_LIMIT];

    for (uint8_t line = 0; line < char_height; line++)
    {
        uint8_t bits = vga_cell_line_bits(glyph, line, char_height, cursor);
        uint16_t y = (uint16_t) (row * char_height + line);

        send(command, pgc_encode_pixels((uint16_t) (col * 8), y, bits, foreground, background, command));
    }
}

void pgc_fill(uint8_t color)
{
    uint8_t command[PGC_COMMAND_LIMIT];

    send(command, pgc_encode_clear(color & 0x0F, command));
}

void pgc_fill_rect(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint8_t color)
{
    uint8_t command[PGC_COMMAND_LIMIT];

    // A run of pixels at a time on each scan line
    for (uint16_t line = y; line < y + height; line++)
    {
        for (uint16_t done = 0; done < width; done += PGC_RUN_LIMIT)
        {
            uint16_t count = (uint16_t) ((width - done < PGC_RUN_LIMIT) ? width - done : PGC_RUN_LIMIT);

            send(command, pgc_encode_run((uint16_t) (x + done), line, count, (uint8_t) (color & 0x0F), command));
        }
    }
}
