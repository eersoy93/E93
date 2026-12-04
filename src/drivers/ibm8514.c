/* DESCRIPTION: E93 IBM 8514/A Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "ibm8514.h"

#include "font.h"
#include "isa.h"
#include "pci.h"
#include "pci_decode.h"
#include "serial.h"
#include "vga.h"
#include "../cpu/ports.h"

#include <stddef.h>
#include <stdint.h>

// The display registers
#define PORT_H_TOTAL       0x02E8
#define PORT_DAC_MASK      0x02EA
#define PORT_DAC_W_INDEX   0x02EC
#define PORT_DAC_DATA      0x02ED
#define PORT_H_DISP        0x06E8
#define PORT_H_SYNC_STRT   0x0AE8
#define PORT_H_SYNC_WID    0x0EE8
#define PORT_V_TOTAL       0x12E8
#define PORT_V_DISP        0x16E8
#define PORT_V_SYNC_STRT   0x1AE8
#define PORT_V_SYNC_WID    0x1EE8
#define PORT_DISP_CNTL     0x22E8
#define PORT_SUBSYS        0x42E8   // Control (write) and status (read)
#define PORT_ADVFUNC_CNTL  0x4AE8

// The drawing engine
#define PORT_CUR_Y         0x82E8
#define PORT_CUR_X         0x86E8
#define PORT_DESTY_AXSTP   0x8AE8
#define PORT_DESTX_DIASTP  0x8EE8
#define PORT_ERR_TERM      0x92E8
#define PORT_MAJ_AXIS_PCNT 0x96E8
#define PORT_GP_STAT_CMD   0x9AE8   // Status (read) and command (write)
#define PORT_FRGD_COLOR    0xA6E8
#define PORT_WRT_MASK      0xAAE8
#define PORT_RD_MASK       0xAEE8
#define PORT_FRGD_MIX      0xBAE8
#define PORT_MULTIFUNC     0xBEE8
#define PORT_PIX_TRANS     0xE2E8

// The registers behind PORT_MULTIFUNC: the index is in bits 12-15
#define MULTI_MIN_AXIS_PCNT 0x0000
#define MULTI_SCISSORS_T    0x1000
#define MULTI_SCISSORS_L    0x2000
#define MULTI_SCISSORS_B    0x3000
#define MULTI_SCISSORS_R    0x4000
#define MULTI_PIX_CNTL      0xA000  // Bits 6-7 0: the foreground mix always

// Graphics engine status
#define GP_STAT_BUSY        0x0200

// Commands: the command in bits 13-15 and its options
#define CMD_RECT            0x4000
#define CMD_BITBLT          0xC000
#define CMD_BYTE_LOW_FIRST  0x1000
#define CMD_16BIT           0x0200
#define CMD_PIXEL_DATA      0x0100  // Wait for the pixels at PIX_TRANS
#define CMD_INC_Y           0x0080
#define CMD_INC_X           0x0020
#define CMD_DRAW            0x0010
#define CMD_WRITE           0x0001

// Foreground mixes: the source in bits 5-6, the function in bits 0-4
#define MIX_SOURCE          0x07
#define MIX_FROM_COLOR      0x20
#define MIX_FROM_PIX_TRANS  0x40
#define MIX_FROM_BITMAP     0x60

// Advanced function control: bit 1 is always set, bit 0 shows the
// 8514/A instead of the VGA, bit 2 selects the 44.9 MHz clock
#define ADVFUNC_VGA         0x0002
#define ADVFUNC_640         0x0003
#define ADVFUNC_1024        0x0007

// Display control: bit 0 interleaved banks, bits 1-2 memory configuration,
// bit 4 interlaced, bits 5-6 1 (on) or 2 (off)
#define DISP_CNTL_OFF       0x0043

// The waits for the engine end after this many status reads, so that a
// missing or stuck adapter cannot hang E93
#define WAIT_LIMIT          1000000

// The timings of the modes (IBM 8514/A): the horizontal values are in
// characters of 8 pixels, the vertical ones in the format of the adapter
struct timing
{
    uint16_t h_total;
    uint16_t h_disp;
    uint16_t h_sync_strt;
    uint16_t h_sync_wid;
    uint16_t v_total;
    uint16_t v_disp;
    uint16_t v_sync_strt;
    uint16_t v_sync_wid;
    uint16_t disp_cntl;
    uint16_t advfunc;
};

static const struct timing timings[2] = {
    // 640x480, 60 Hz, 25.175 MHz
    {0x63, 0x4F, 0x52, 0x2C, 0x418, 0x3BF, 0x3D2, 0x22, 0x23, ADVFUNC_640},
    // 1024x768, 43.5 Hz interlaced, 44.9 MHz
    {0x9D, 0x7F, 0x81, 0x16, 0x660, 0x5FB, 0x600, 0x08, 0x33, ADVFUNC_1024}
};

static struct
{
    uint16_t width;
    uint16_t height;
    uint8_t rows;
    uint8_t char_height;
} screen = {640, 480, 30, 16};

static void word_out(uint16_t port, uint16_t value)
{
    asm volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

static uint16_t word_in(uint16_t port)
{
    uint16_t value;

    asm volatile("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

// Reads a word of the BIOS data area
static uint16_t bios_data_word(uint32_t address)
{
    asm("" : "+r"(address));
    return *(volatile uint16_t *) address;
}

// Waits until the command queue has room for count words (1-8)
static void wait_queue(uint8_t count)
{
    uint16_t full_bit = (uint16_t) (1 << (8 - count));

    for (uint32_t i = 0; i < WAIT_LIMIT && (word_in(PORT_GP_STAT_CMD) & full_bit); i++)
    {
    }
}

static void wait_idle(void)
{
    for (uint32_t i = 0; i < WAIT_LIMIT && (word_in(PORT_GP_STAT_CMD) & GP_STAT_BUSY); i++)
    {
    }
}

static void text_copy(char * text, uint32_t size, const char * source)
{
    uint32_t i = 0;

    while (source[i] != '\0' && i + 1 < size)
    {
        text[i] = source[i];
        i++;
    }

    text[i] = '\0';
}

// Whether a PCI device has I/O ports in the 256 byte block of the port.
// I/O BARs are at most 256 bytes and aligned to their size, so a BAR in
// another block cannot have the port.
static boolean pci_ports_in_block(uint16_t port)
{
    if (!isa_pci_present())
    {
        return FALSE;
    }

    for (uint32_t bus = 0; bus < 256; bus++)
    {
        for (uint8_t slot = 0; slot < 32; slot++)
        {
            if (pci_config_read_word((uint8_t) bus, slot, 0, 0) == 0xFFFF)
            {
                continue;
            }

            uint8_t functions = (pci_config_read_word((uint8_t) bus, slot, 0, 0x0E) & 0x80) ? 8 : 1;

            for (uint8_t function = 0; function < functions; function++)
            {
                if (pci_config_read_word((uint8_t) bus, slot, function, 0) == 0xFFFF)
                {
                    continue;
                }

                uint8_t header_type = (uint8_t) (pci_config_read_word((uint8_t) bus, slot, function, 0x0E) & 0x7F);
                uint8_t bars = pci_bar_count(header_type);

                for (uint8_t bar = 0; bar < bars; bar++)
                {
                    uint32_t value = pci_config_read_dword((uint8_t) bus, slot, function, (uint8_t) (0x10 + 4 * bar));

                    if ((value & 0x01) && (value & 0xFF00) == (port & 0xFF00) && (value >> 16) == 0)
                    {
                        return TRUE;
                    }
                }
            }
        }
    }

    return FALSE;
}

// Whether ERR_TERM keeps the values written to it (bits 0-12)
static boolean error_term_works(void)
{
    static const uint16_t patterns[2] = {0x1555, 0x0AAA};
    uint16_t saved = word_in(PORT_ERR_TERM);
    boolean works = TRUE;

    for (uint8_t i = 0; i < 2; i++)
    {
        word_out(PORT_ERR_TERM, patterns[i]);

        if ((word_in(PORT_ERR_TERM) & 0x1FFF) != patterns[i])
        {
            works = FALSE;
        }
    }

    word_out(PORT_ERR_TERM, saved);
    return works;
}

boolean ibm8514_detect(struct ibm8514_info * info, char * reason, uint32_t reason_size)
{
    reason[0] = '\0';

    for (uint8_t i = 0; i < 4; i++)
    {
        if (bios_data_word(BDA_COM_PORTS + 2 * i) == 0x2E8)
        {
            text_copy(reason, reason_size, "not probed: a serial port is at 2E8h");
            return FALSE;
        }
    }

    if (pci_ports_in_block(PORT_ERR_TERM) || pci_ports_in_block(PORT_SUBSYS))
    {
        text_copy(reason, reason_size, "not probed: PCI ports at its ports");
        return FALSE;
    }

    if (!error_term_works())
    {
        return FALSE;
    }

    ibm8514_decode_status(word_in(PORT_SUBSYS), info);
    return TRUE;
}

static void multifunction(uint16_t index, uint16_t value)
{
    word_out(PORT_MULTIFUNC, (uint16_t) (index | (value & 0x0FFF)));
}

// A rectangle of the foreground color
static void fill_rectangle(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint8_t color)
{
    wait_queue(8);
    word_out(PORT_FRGD_COLOR, color);
    word_out(PORT_FRGD_MIX, MIX_FROM_COLOR | MIX_SOURCE);
    multifunction(MULTI_PIX_CNTL, 0);
    word_out(PORT_CUR_X, x);
    word_out(PORT_CUR_Y, y);
    word_out(PORT_MAJ_AXIS_PCNT, (uint16_t) (width - 1));
    multifunction(MULTI_MIN_AXIS_PCNT, (uint16_t) (height - 1));
    word_out(PORT_GP_STAT_CMD, CMD_RECT | CMD_INC_Y | CMD_INC_X | CMD_DRAW | CMD_WRITE);
    wait_idle();
}

boolean ibm8514_set_mode(const struct video_mode * mode, uint8_t palette_style)
{
    const struct timing * timing = &timings[(mode->id == IBM8514_MODE_1024x768) ? 1 : 0];

    // Reset the drawing engine, then let it run with its flags cleared
    word_out(PORT_SUBSYS, 0x8000);
    word_out(PORT_SUBSYS, 0x400F);

    word_out(PORT_DISP_CNTL, DISP_CNTL_OFF);
    word_out(PORT_ADVFUNC_CNTL, timing->advfunc);
    word_out(PORT_H_TOTAL, timing->h_total);
    word_out(PORT_H_DISP, timing->h_disp);
    word_out(PORT_H_SYNC_STRT, timing->h_sync_strt);
    word_out(PORT_H_SYNC_WID, timing->h_sync_wid);
    word_out(PORT_V_TOTAL, timing->v_total);
    word_out(PORT_V_DISP, timing->v_disp);
    word_out(PORT_V_SYNC_STRT, timing->v_sync_strt);
    word_out(PORT_V_SYNC_WID, timing->v_sync_wid);
    word_out(PORT_DISP_CNTL, timing->disp_cntl);

    // All planes are written and read; the scissors are the whole bitmap
    wait_queue(8);
    word_out(PORT_WRT_MASK, 0xFFFF);
    word_out(PORT_RD_MASK, 0x0000);
    multifunction(MULTI_SCISSORS_T, 0);
    multifunction(MULTI_SCISSORS_L, 0);
    multifunction(MULTI_SCISSORS_B, 1023);
    multifunction(MULTI_SCISSORS_R, 1023);

    port_byte_out(PORT_DAC_MASK, 0xFF);
    port_byte_out(PORT_DAC_W_INDEX, 0);

    for (uint8_t color = 0; color < 16; color++)
    {
        uint32_t rgb = video_palette_rgb(color, palette_style);

        port_byte_out(PORT_DAC_DATA, (uint8_t) ((rgb >> 18) & 0x3F));
        port_byte_out(PORT_DAC_DATA, (uint8_t) ((rgb >> 10) & 0x3F));
        port_byte_out(PORT_DAC_DATA, (uint8_t) ((rgb >> 2) & 0x3F));
    }

    screen.width = mode->width;
    screen.height = mode->height;
    screen.rows = mode->rows;
    screen.char_height = mode->char_height;
    ibm8514_fill(0);
    return TRUE;
}

void ibm8514_leave(void)
{
    wait_idle();
    word_out(PORT_ADVFUNC_CNTL, ADVFUNC_VGA);
}

void ibm8514_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor)
{
    uint8_t height = screen.char_height;
    const uint8_t * glyph = font_unicode_glyph(character, height);
    uint8_t foreground = attribute & 0x0F;
    uint8_t background = (attribute >> 4) & 0x07;

    // A rectangle whose pixels come from PIX_TRANS, a byte for each
    // pixel, two in a word with the first in the low byte
    wait_queue(8);
    word_out(PORT_FRGD_MIX, MIX_FROM_PIX_TRANS | MIX_SOURCE);
    multifunction(MULTI_PIX_CNTL, 0);
    word_out(PORT_CUR_X, (uint16_t) (col * 8));
    word_out(PORT_CUR_Y, (uint16_t) (row * height));
    word_out(PORT_MAJ_AXIS_PCNT, 7);
    multifunction(MULTI_MIN_AXIS_PCNT, (uint16_t) (height - 1));
    word_out(PORT_GP_STAT_CMD, CMD_RECT | CMD_BYTE_LOW_FIRST | CMD_16BIT | CMD_PIXEL_DATA | CMD_INC_Y |
                               CMD_INC_X | CMD_DRAW | CMD_WRITE);

    for (uint8_t line = 0; line < height; line++)
    {
        uint8_t bits = vga_cell_line_bits(glyph, line, height, cursor);

        wait_queue(4);

        for (uint8_t x = 0; x < 8; x += 2)
        {
            uint8_t first = (bits & (0x80 >> x)) ? foreground : background;
            uint8_t second = (bits & (0x40 >> x)) ? foreground : background;

            word_out(PORT_PIX_TRANS, (uint16_t) (first | (second << 8)));
        }
    }
}

void ibm8514_fill(uint8_t color)
{
    fill_rectangle(0, 0, screen.width, screen.height, color);
}

void ibm8514_scroll_up(void)
{
    uint16_t row_height = screen.char_height;

    wait_queue(8);
    word_out(PORT_FRGD_MIX, MIX_FROM_BITMAP | MIX_SOURCE);
    multifunction(MULTI_PIX_CNTL, 0);
    word_out(PORT_CUR_X, 0);
    word_out(PORT_CUR_Y, row_height);
    word_out(PORT_DESTX_DIASTP, 0);
    word_out(PORT_DESTY_AXSTP, 0);
    word_out(PORT_MAJ_AXIS_PCNT, (uint16_t) (screen.width - 1));
    multifunction(MULTI_MIN_AXIS_PCNT, (uint16_t) ((screen.rows - 1) * row_height - 1));
    wait_queue(1);
    word_out(PORT_GP_STAT_CMD, CMD_BITBLT | CMD_INC_Y | CMD_INC_X | CMD_DRAW | CMD_WRITE);
    wait_idle();
}

void ibm8514_fill_rect(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint8_t color)
{
    fill_rectangle(x, y, width, height, color);
}
