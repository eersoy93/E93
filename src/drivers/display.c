/* DESCRIPTION: E93 Display Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "display.h"

#include "framebuffer.h"
#include "hercules.h"
#include "ibm8514.h"
#include "legacy_video.h"
#include "pgc.h"
#include "vbe.h"
#include "vga.h"
#include "xga.h"

#include "../cpu/ports.h"

#include <stddef.h>
#include <stdint.h>

// The BIOS data area: bits 4-5 of the equipment word are 11b for an
// 80x25 monochrome display
#define BDA_EQUIPMENT_LOW 0x410

static struct video_mode_list modes;
static struct display_device devices[VIDEO_DEVICE_COUNT];
static struct vbe_info vbe;
static struct framebuffer framebuffer;
static struct framebuffer colorplus_planes[2];
static boolean colorplus = FALSE;
static uint8_t hercules = HERCULES_NONE;
static boolean mono = FALSE;
static uint8_t primary = VIDEO_DEVICE_COUNT;  // VGA, MCGA, EGA, CGA, MDA, Hercules or Olivetti
static int32_t current = -1;


// Bounded text helpers for the device summaries

static void text_add(char * text, uint32_t size, const char * part)
{
    uint32_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    while (*part != '\0' && length + 1 < size)
    {
        text[length++] = *part++;
    }

    text[length] = '\0';
}

static void text_add_number(char * text, uint32_t size, uint32_t number)
{
    char digits[12];
    int count = 0;
    char part[2] = {0, 0};

    do
    {
        digits[count++] = (char) ('0' + number % 10);
        number /= 10;
    } while (number != 0);

    while (count > 0)
    {
        part[0] = digits[--count];
        text_add(text, size, part);
    }
}

// Adds "512 KB" or "16 MB"
static void text_add_memory(char * text, uint32_t size, uint32_t kilobytes)
{
    if (kilobytes >= 1024 && kilobytes % 1024 == 0)
    {
        text_add_number(text, size, kilobytes / 1024);
        text_add(text, size, " MB");
    }
    else
    {
        text_add_number(text, size, kilobytes);
        text_add(text, size, " KB");
    }
}

static boolean bios_says_mono(void)
{
    uint32_t address = BDA_EQUIPMENT_LOW;

    asm("" : "+r"(address));
    return ((*(volatile uint8_t *) address) & 0x30) == 0x30;
}

static void add_mode(struct video_mode * mode)
{
    // A monochrome display shows the color modes in grays
    if (mono && !(mode->flags & VIDEO_FLAG_MONO))
    {
        mode->flags |= VIDEO_FLAG_GRAY;
    }

    video_list_add(&modes, mode);
}

static void add_vga_modes(void)
{
    for (uint8_t i = 0; i < vga_get_mode_count(); i++)
    {
        const struct vga_mode * vga = vga_get_mode(i);
        struct video_mode mode;

        mode.device = VIDEO_DEVICE_VGA;
        mode.model = vga->model;
        mode.flags = vga->flags;
        mode.bpp = vga->bpp;
        mode.width = vga->width;
        mode.height = vga->height;
        mode.cols = vga->cols;
        mode.rows = vga->rows;
        mode.char_height = vga->char_height;
        mode.id = i;
        mode.address = vga->address;
        mode.pitch = 0;
        mode.format = (struct video_pixel_format) {0, 0, 0, 0, 0, 0};
        add_mode(&mode);
    }
}

// The most modes that one of the cards without a VGA has
#define LEGACY_MODE_LIMIT MCGA_MODE_LIMIT

_Static_assert(EGA_MODE_LIMIT <= LEGACY_MODE_LIMIT && CGA_MODE_LIMIT + COLORPLUS_MODE_LIMIT <= LEGACY_MODE_LIMIT &&
               HERCULES_MODE_LIMIT <= LEGACY_MODE_LIMIT && OLIVETTI_MODE_LIMIT <= LEGACY_MODE_LIMIT,
               "LEGACY_MODE_LIMIT is too small");

// The modes of an MCGA, EGA, CGA, MDA, Hercules or Olivetti card, after
// those of the other devices
static void add_legacy_modes(void)
{
    struct display_device * device = &devices[primary];
    struct video_mode found[LEGACY_MODE_LIMIT];
    uint8_t count;

    device->found = TRUE;

    if (primary == VIDEO_DEVICE_MCGA)
    {
        text_add(device->summary, sizeof(device->summary), "64 KB");
        text_add(device->details, sizeof(device->details), "Display: ");
        text_add(device->details, sizeof(device->details), mono ? "monochrome" : "color");
        count = mcga_build_modes(found);
    }
    else if (primary == VIDEO_DEVICE_EGA)
    {
        struct ega_info ega;

        if (!ega_detect(&ega))
        {
            device->found = FALSE;
            return;
        }

        text_add_memory(device->summary, sizeof(device->summary), ega.memory_kb);
        text_add(device->details, sizeof(device->details), "Display: ");
        text_add(device->details, sizeof(device->details), ega_display_name(&ega));
        count = ega_build_modes(&ega, found);
    }
    else if (primary == VIDEO_DEVICE_HERCULES)
    {
        hercules = hercules_detect();

        if (hercules == HERCULES_NONE)
        {
            device->found = FALSE;
            return;
        }

        text_add(device->summary, sizeof(device->summary), hercules_card_name(hercules));
        text_add(device->summary, sizeof(device->summary), (hercules == HERCULES_INCOLOR) ? ", 256 KB" : ", 64 KB");
        count = hercules_build_modes(hercules, found);
    }
    else if (primary == VIDEO_DEVICE_OLIVETTI)
    {
        text_add(device->summary, sizeof(device->summary), "32 KB");
        count = olivetti_build_modes(found);
    }
    else if (primary == VIDEO_DEVICE_CGA)
    {
        colorplus = colorplus_detect();
        text_add(device->summary, sizeof(device->summary), colorplus ? "Plantronics ColorPlus, 32 KB" : "16 KB");
        count = cga_build_modes(found);

        if (colorplus)
        {
            count = (uint8_t) (count + colorplus_build_modes(&found[count]));
        }
    }
    else
    {
        text_add(device->summary, sizeof(device->summary), "4 KB");
        count = mda_build_modes(found);
    }

    for (uint8_t i = 0; i < count; i++)
    {
        add_mode(&found[i]);
    }

    // The PGC emulates a CGA (or one is beside it) on the same ports
    struct pgc_info pgc;

    if (primary == VIDEO_DEVICE_CGA && pgc_detect(&pgc))
    {
        struct display_device * pgc_device = &devices[VIDEO_DEVICE_PGC];
        struct video_mode mode;

        pgc_device->found = TRUE;
        text_add(pgc_device->summary, sizeof(pgc_device->summary), "Firmware ");
        text_add_number(pgc_device->summary, sizeof(pgc_device->summary), pgc.version_major);
        text_add(pgc_device->summary, sizeof(pgc_device->summary), ".");
        text_add_number(pgc_device->summary, sizeof(pgc_device->summary), pgc.version_minor);
        pgc_build_mode(&mode);
        add_mode(&mode);
    }
}

void display_init(uint8_t primary_device, boolean mono_display)
{
    boolean vga_present = (primary_device == VIDEO_DEVICE_VGA);

    primary = primary_device;
    mono = mono_display;
    video_list_clear(&modes);

    static char * names[VIDEO_DEVICE_COUNT] = {"VGA", "Super VGA", "8514/A", "XGA", "EGA", "CGA", "MDA", "PGC",
                                                "MCGA", "Hercules", "Olivetti"};

    for (uint8_t i = 0; i < VIDEO_DEVICE_COUNT; i++)
    {
        devices[i].found = FALSE;
        devices[i].name = names[i];
        devices[i].summary[0] = '\0';
        devices[i].details[0] = '\0';
    }

    if (vga_present)
    {
        struct display_device * device = &devices[VIDEO_DEVICE_VGA];

        device->found = TRUE;
        text_add(device->summary, sizeof(device->summary), mono ? "monochrome display" : "color display");
        add_vga_modes();
    }

    // The VBE functions are in the video BIOS of a VGA
    if (vga_present && vbe_detect(&vbe))
    {
        struct display_device * device = &devices[VIDEO_DEVICE_SVGA];

        device->found = TRUE;
        text_add(device->summary, sizeof(device->summary), "VBE ");
        text_add(device->summary, sizeof(device->summary), vbe.version);
        text_add(device->summary, sizeof(device->summary), ", ");
        text_add_memory(device->summary, sizeof(device->summary), vbe.controller.memory_kb);
        text_add(device->details, sizeof(device->details), "OEM: ");
        text_add(device->details, sizeof(device->details), vbe.oem[0] ? vbe.oem : "-");

        for (uint16_t i = 0; i < vbe.mode_count; i++)
        {
            add_mode(&vbe.modes[i]);
        }
    }

    // The 8514/A and the XGA work with a VGA; an MCGA, EGA, CGA, MDA,
    // Hercules or Olivetti card is alone
    if (!vga_present)
    {
        if (primary < VIDEO_DEVICE_COUNT)
        {
            add_legacy_modes();
        }

        return;
    }

    struct ibm8514_info ibm8514;
    struct display_device * device_8514 = &devices[VIDEO_DEVICE_8514];

    if (ibm8514_detect(&ibm8514, device_8514->summary, sizeof(device_8514->summary)))
    {
        struct video_mode found[2];
        uint8_t count = ibm8514_build_modes(&ibm8514, found);

        device_8514->found = TRUE;
        text_add_memory(device_8514->summary, sizeof(device_8514->summary), ibm8514.eight_planes ? 1024 : 512);
        text_add(device_8514->details, sizeof(device_8514->details), "Monitor: ");
        text_add(device_8514->details, sizeof(device_8514->details), ibm8514_monitor_name(ibm8514.monitor_id));

        for (uint8_t i = 0; i < count; i++)
        {
            add_mode(&found[i]);
        }
    }

    struct xga_info xga;

    if (xga_detect(&xga))
    {
        struct display_device * device = &devices[VIDEO_DEVICE_XGA];
        struct video_mode found[XGA_MODE_LIMIT];
        uint8_t count = xga_build_modes(&xga, found);

        device->found = TRUE;
        text_add(device->summary, sizeof(device->summary), xga_adapter_name(&xga));
        text_add(device->summary, sizeof(device->summary), xga.isa ? " (ISA), " : ", ");
        text_add_memory(device->summary, sizeof(device->summary), xga.memory_kb);
        text_add(device->summary, sizeof(device->summary), ", instance ");
        text_add_number(device->summary, sizeof(device->summary), xga.instance);
        text_add(device->details, sizeof(device->details), "Monitor: ");
        text_add(device->details, sizeof(device->details), xga_monitor_name(xga.monitor_id));

        for (uint8_t i = 0; i < count; i++)
        {
            add_mode(&found[i]);
        }
    }
}

const struct video_mode_list * display_get_modes(void)
{
    return &modes;
}

const struct display_device * display_get_device(uint8_t device)
{
    return (device < VIDEO_DEVICE_COUNT) ? &devices[device] : NULL;
}

boolean display_mono(void)
{
    return mono;
}

uint16_t display_default_mode(void)
{
    if (primary == VIDEO_DEVICE_VGA)
    {
        return mono ? VGA_MODE_MONO_DEFAULT : VGA_MODE_DEFAULT;
    }

    // The 80x25 text mode of the other cards
    for (uint16_t i = 0; i < modes.count; i++)
    {
        if (modes.modes[i].model == VIDEO_MODEL_TEXT && modes.modes[i].cols == 80)
        {
            return i;
        }
    }

    return 0;
}

const struct video_mode * display_find_mode(int32_t number)
{
    if (number < 0 || number >= modes.count)
    {
        return NULL;
    }

    return &modes.modes[number];
}

// The InColor's graphics mode: the console writes one bit a pixel, which
// the card turns into the foreground or background color of its register
static boolean incolor_mode(const struct video_mode * mode)
{
    return mode->device == VIDEO_DEVICE_HERCULES && mode->bpp == 4;
}

static void use_framebuffer(const struct video_mode * mode)
{
    framebuffer.base = (volatile uint8_t *) (uintptr_t) mode->address;
    framebuffer.pitch = mode->pitch;
    framebuffer.line_banks = video_line_banks(mode);
    framebuffer.width = mode->width;
    framebuffer.height = mode->height;
    framebuffer.bpp = mode->bpp;
    framebuffer.lsb_first = (mode->flags & VIDEO_FLAG_LSB_FIRST) != 0;
    framebuffer.char_height = mode->char_height;
    framebuffer.set_bank = (mode->flags & VIDEO_FLAG_BANKED) ? xga_set_bank : NULL;

    for (uint8_t color = 0; color < 16; color++)
    {
        framebuffer.pixels[color] = video_color_value(color, mode);
    }

    // The set bits get the foreground (attribute 0Fh is drawn)
    if (incolor_mode(mode))
    {
        framebuffer.bpp = 1;
        framebuffer.pixels[0x00] = 0;
        framebuffer.pixels[0x0F] = 1;
    }

    framebuffer_use(&framebuffer);
}

// The two planes of a ColorPlus mode, each with half of the bits of a
// pixel; the console draws into both
static void use_colorplus_planes(const struct video_mode * mode)
{
    for (uint8_t plane = 0; plane < 2; plane++)
    {
        struct framebuffer * surface = &colorplus_planes[plane];

        surface->base = (volatile uint8_t *) (uintptr_t) (mode->address + plane * COLORPLUS_PLANE_SIZE);
        surface->pitch = mode->pitch;
        surface->line_banks = 2;
        surface->width = mode->width;
        surface->height = mode->height;
        surface->bpp = (uint8_t) (mode->bpp / 2);
        surface->lsb_first = 0;
        surface->char_height = mode->char_height;
        surface->set_bank = NULL;

        for (uint8_t color = 0; color < 16; color++)
        {
            surface->pixels[color] = colorplus_plane_bits((uint8_t) video_color_value(color, mode), mode->bpp, plane);
        }
    }
}

// Sets a mode of the device; the old mode has been left
static boolean set_device_mode(const struct video_mode * mode, boolean bios_mode)
{
    uint8_t style = video_palette_style(mode, mono);

    switch (mode->device)
    {
        case VIDEO_DEVICE_VGA:
            // The BIOS sets the registers of its Super VGA chip back
            if (bios_mode)
            {
                vbe_set_bios_text_mode(mono);
            }

            return vga_set_mode((uint8_t) mode->id, style);

        case VIDEO_DEVICE_SVGA:
            if (!vbe_set_mode(mode, vbe.controller.version, style))
            {
                return FALSE;
            }

            if (mode->model == VIDEO_MODEL_PLANAR)
            {
                vga_use_planar_surface(mode->width, mode->height, mode->pitch, mode->char_height, mode->rows);
            }
            else if (mode->model == VIDEO_MODEL_PACKED)
            {
                use_framebuffer(mode);
            }

            return TRUE;

        case VIDEO_DEVICE_MCGA:
        case VIDEO_DEVICE_EGA:
        case VIDEO_DEVICE_CGA:
        case VIDEO_DEVICE_MDA:
            // The BIOS sets every mode of these cards
            if (!legacy_set_mode((uint8_t) mode->id))
            {
                return FALSE;
            }

            // The DAC of the MCGA is that of the VGA: the first 16 entries
            // get the console colors in mode 13h
            if (mode->device == VIDEO_DEVICE_MCGA && mode->bpp == 8)
            {
                vga_load_palette(style);
            }

            // The BIOS does not know the ColorPlus register
            if (colorplus)
            {
                colorplus_set_register((uint8_t) (mode->id >> 8));
            }

            if (mode->flags & VIDEO_FLAG_TWO_PLANES)
            {
                use_colorplus_planes(mode);
            }
            else if (mode->model == VIDEO_MODEL_PLANAR)
            {
                vga_use_ega_surface(mode->width, mode->height, mode->pitch, mode->char_height, mode->rows);
            }
            else if (mode->model == VIDEO_MODEL_PACKED)
            {
                use_framebuffer(mode);
            }

            return TRUE;

        case VIDEO_DEVICE_HERCULES:
            if (mode->model == VIDEO_MODEL_TEXT)
            {
                return hercules_set_text_mode();
            }

            hercules_set_graphics_mode(hercules == HERCULES_INCOLOR);
            use_framebuffer(mode);
            return TRUE;

        case VIDEO_DEVICE_OLIVETTI:
            // The 640x400 mode is the 640x200 one with twice the lines
            olivetti_set_control(0);

            if (!legacy_set_mode((mode->id == OLIVETTI_MODE_400) ? 0x06 : (uint8_t) mode->id))
            {
                return FALSE;
            }

            if (mode->id == OLIVETTI_MODE_400)
            {
                olivetti_set_control(OLIVETTI_CONTROL_400);
            }

            if (mode->model == VIDEO_MODEL_PACKED)
            {
                use_framebuffer(mode);
            }

            return TRUE;

        case VIDEO_DEVICE_PGC:
            return pgc_set_mode(mode);

        case VIDEO_DEVICE_8514:
            if (bios_mode)
            {
                vbe_set_bios_text_mode(mono);
            }

            return ibm8514_set_mode(mode, style);

        default:
            if (bios_mode)
            {
                vbe_set_bios_text_mode(mono);
            }

            if (!xga_set_mode(mode, style))
            {
                return FALSE;
            }

            use_framebuffer(mode);
            return TRUE;
    }
}

boolean display_set_mode(uint16_t number)
{
    const struct video_mode * mode = display_find_mode(number);
    const struct video_mode * old = display_find_mode(current);

    if (mode == NULL)
    {
        return FALSE;
    }

    boolean bios_mode = FALSE;

    if (old != NULL)
    {
        if (old->device == VIDEO_DEVICE_8514)
        {
            ibm8514_leave();
        }
        else if (old->device == VIDEO_DEVICE_XGA)
        {
            xga_leave();
        }
        else if (old->device == VIDEO_DEVICE_PGC)
        {
            pgc_leave();
        }
        else if (old->device == VIDEO_DEVICE_SVGA)
        {
            bios_mode = TRUE;
        }
    }

    if (!set_device_mode(mode, bios_mode))
    {
        current = display_default_mode();

        if (primary != VIDEO_DEVICE_VGA)
        {
            if (mode->device == VIDEO_DEVICE_PGC)
            {
                pgc_leave();
            }

            if (colorplus)
            {
                colorplus_set_register(0);
            }

            if (primary == VIDEO_DEVICE_OLIVETTI)
            {
                olivetti_set_control(0);
            }

            if (primary == VIDEO_DEVICE_HERCULES)
            {
                hercules_set_text_mode();
                return FALSE;
            }

            legacy_set_mode((uint8_t) display_find_mode(current)->id);
            return FALSE;
        }

        // The BIOS may have changed some registers already
        vbe_set_bios_text_mode(mono);
        vga_set_mode((uint8_t) current, video_palette_style(display_find_mode(current), mono));
        return FALSE;
    }

    current = number;

    // The BIOS has cleared the memory of an MCGA, EGA, CGA or MDA mode too, but
    // the console's background is drawn the same way on every device (and
    // the Hercules graphics mode is not set by the BIOS)
    if (mode->device != VIDEO_DEVICE_VGA && mode->model != VIDEO_MODEL_TEXT && mode->model != VIDEO_MODEL_ENGINE)
    {
        display_fill(0);
    }

    return TRUE;
}

int32_t display_current_mode(void)
{
    return current;
}

volatile uint8_t * display_text_memory(void)
{
    const struct video_mode * mode = display_find_mode(current);

    if (mode != NULL && mode->model == VIDEO_MODEL_TEXT)
    {
        return (volatile uint8_t *) (uintptr_t) mode->address;
    }

    return (volatile uint8_t *) (uintptr_t) (bios_says_mono() ? 0xB0000 : 0xB8000);
}

uint16_t display_crtc_port(void)
{
    if (primary == VIDEO_DEVICE_VGA || primary == VIDEO_DEVICE_COUNT)
    {
        return vga_crtc_port();
    }

    // The registers of the older cards cannot be read: the monochrome
    // modes have the monochrome addresses
    const struct video_mode * mode = display_find_mode(current);
    boolean mono_addresses = (mode != NULL) ? (mode->address == 0xB0000) : bios_says_mono();

    return mono_addresses ? LEGACY_CRTC_MONO : LEGACY_CRTC_COLOR;
}

void display_set_cursor_shape(uint8_t start, uint8_t end)
{
    uint16_t port = display_crtc_port();

    if (primary == VIDEO_DEVICE_VGA || primary == VIDEO_DEVICE_COUNT)
    {
        // Keep the other bits of the VGA registers
        port_byte_out(port, 0x0a);
        port_byte_out((uint16_t) (port + 1), (uint8_t) ((port_byte_in((uint16_t) (port + 1)) & 0xc0) | start));
        port_byte_out(port, 0x0b);
        port_byte_out((uint16_t) (port + 1), (uint8_t) ((port_byte_in((uint16_t) (port + 1)) & 0xe0) | end));
        return;
    }

    // The EGA takes the scan line after the last one of the cursor
    if (primary == VIDEO_DEVICE_EGA)
    {
        end = (uint8_t) ((end + 1) & 0x1f);
    }

    port_byte_out(port, 0x0a);
    port_byte_out((uint16_t) (port + 1), start);
    port_byte_out(port, 0x0b);
    port_byte_out((uint16_t) (port + 1), end);
}

void display_draw_char(int col, int row, uint32_t character, uint8_t attribute, uint8_t cursor)
{
    const struct video_mode * mode = display_find_mode(current);

    if (mode == NULL || mode->model == VIDEO_MODEL_TEXT)
    {
        return;
    }

    if (mode->flags & VIDEO_FLAG_MONO)
    {
        attribute = video_mono_attribute(attribute);
    }
    else if (mode->model == VIDEO_MODEL_PACKED && mode->bpp == 2)
    {
        attribute = video_cga_attribute(attribute);
    }

    if (mode->flags & VIDEO_FLAG_TWO_PLANES)
    {
        for (uint8_t plane = 0; plane < 2; plane++)
        {
            framebuffer_use(&colorplus_planes[plane]);
            framebuffer_draw_char(col, row, character, attribute, cursor);
        }

        return;
    }

    if (incolor_mode(mode))
    {
        hercules_incolor_set_colors(attribute & 0x0F, (attribute >> 4) & 0x07);
        framebuffer_draw_char(col, row, character, 0x0F, cursor);
        return;
    }

    switch (mode->model)
    {
        case VIDEO_MODEL_PACKED:
            framebuffer_draw_char(col, row, character, attribute, cursor);
            break;
        case VIDEO_MODEL_COMMANDS:
            pgc_draw_char(col, row, character, attribute, cursor);
            break;
        case VIDEO_MODEL_ENGINE:
            ibm8514_draw_char(col, row, character, attribute, cursor);
            break;
        default:
            vga_draw_char(col, row, character, attribute, cursor);
            break;
    }
}

void display_fill(uint8_t color)
{
    const struct video_mode * mode = display_find_mode(current);

    if (mode == NULL || mode->model == VIDEO_MODEL_TEXT)
    {
        return;
    }

    if (mode->flags & VIDEO_FLAG_TWO_PLANES)
    {
        for (uint8_t plane = 0; plane < 2; plane++)
        {
            framebuffer_use(&colorplus_planes[plane]);
            framebuffer_fill(color);
        }

        return;
    }

    if (incolor_mode(mode))
    {
        hercules_incolor_set_colors(color, color);
        framebuffer_fill(0);
        return;
    }

    switch (mode->model)
    {
        case VIDEO_MODEL_PACKED:
            framebuffer_fill(color);
            break;
        case VIDEO_MODEL_COMMANDS:
            pgc_fill(color);
            break;
        case VIDEO_MODEL_ENGINE:
            ibm8514_fill(color);
            break;
        default:
            vga_fill_screen(color);
            break;
    }
}

boolean display_scroll_up(void)
{
    const struct video_mode * mode = display_find_mode(current);

    if (mode == NULL)
    {
        return FALSE;
    }

    switch (mode->model)
    {
        case VIDEO_MODEL_PLANAR:
        case VIDEO_MODEL_CHAIN4:
        case VIDEO_MODEL_UNCHAINED:
            vga_scroll_up();
            return TRUE;
        case VIDEO_MODEL_ENGINE:
            ibm8514_scroll_up();
            return TRUE;
        default:
            return FALSE;
    }
}

int32_t display_default_graphics_mode(void)
{
    int32_t first = -1;

    for (uint16_t i = 0; i < modes.count; i++)
    {
        const struct video_mode * mode = &modes.modes[i];

        if (mode->model == VIDEO_MODEL_TEXT || mode->device != primary)
        {
            continue;
        }

        // The monochrome modes of a VGA with a monochrome display
        if (primary == VIDEO_DEVICE_VGA && ((mode->flags & VIDEO_FLAG_MONO) != 0) != mono)
        {
            continue;
        }

        if (mode->width == 640 && mode->height == 480)
        {
            return i;
        }

        if (first < 0)
        {
            first = i;
        }
    }

    return first;
}

uint8_t display_color_count(void)
{
    const struct video_mode * mode = display_find_mode(current);

    if (mode == NULL || mode->model == VIDEO_MODEL_TEXT)
    {
        return 0;
    }

    // The InColor is drawn in two colors, as the Graphics Card is
    return incolor_mode(mode) ? 2 : video_color_count(mode);
}

void display_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint8_t color)
{
    const struct video_mode * mode = display_find_mode(current);

    if (mode == NULL || mode->model == VIDEO_MODEL_TEXT || width == 0 || height == 0)
    {
        return;
    }

    color &= 0x0F;

    if (mode->flags & VIDEO_FLAG_TWO_PLANES)
    {
        for (uint8_t plane = 0; plane < 2; plane++)
        {
            framebuffer_use(&colorplus_planes[plane]);
            framebuffer_fill_rect(x, y, width, height, colorplus_planes[plane].pixels[color]);
        }

        return;
    }

    if (incolor_mode(mode))
    {
        // A set bit is drawn in white, a clear one in black
        hercules_incolor_set_colors(0x0F, 0x00);
        framebuffer_use(&framebuffer);
        framebuffer_fill_rect(x, y, width, height, (color != 0) ? 1 : 0);
        return;
    }

    switch (mode->model)
    {
        case VIDEO_MODEL_PACKED:
            framebuffer_use(&framebuffer);
            framebuffer_fill_rect(x, y, width, height, framebuffer.pixels[color]);
            break;
        case VIDEO_MODEL_COMMANDS:
            pgc_fill_rect((uint16_t) x, (uint16_t) y, (uint16_t) width, (uint16_t) height, color);
            break;
        case VIDEO_MODEL_ENGINE:
            ibm8514_fill_rect((uint16_t) x, (uint16_t) y, (uint16_t) width, (uint16_t) height,
                              (uint8_t) video_color_value(color, mode));
            break;
        default:
            vga_fill_rect(x, y, width, height, (uint8_t) video_color_value(color, mode));
            break;
    }
}
