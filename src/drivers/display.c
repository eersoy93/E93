/* DESCRIPTION: E93 Display Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "display.h"

#include "framebuffer.h"
#include "ibm8514.h"
#include "vbe.h"
#include "vga.h"
#include "xga.h"

#include <stddef.h>
#include <stdint.h>

// The BIOS data area: bits 4-5 of the equipment word are 11b for an
// 80x25 monochrome display
#define BDA_EQUIPMENT_LOW 0x410

static struct video_mode_list modes;
static struct display_device devices[VIDEO_DEVICE_COUNT];
static struct vbe_info vbe;
static struct framebuffer framebuffer;
static boolean mono = FALSE;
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

void display_init(boolean vga_present, boolean mono_display)
{
    mono = mono_display;
    video_list_clear(&modes);

    static char * names[VIDEO_DEVICE_COUNT] = {"VGA", "Super VGA", "8514/A", "XGA"};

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
    return mono ? VGA_MODE_MONO_DEFAULT : VGA_MODE_DEFAULT;
}

const struct video_mode * display_find_mode(int32_t number)
{
    if (number < 0 || number >= modes.count)
    {
        return NULL;
    }

    return &modes.modes[number];
}

static void use_framebuffer(const struct video_mode * mode)
{
    framebuffer.base = (volatile uint8_t *) (uintptr_t) mode->address;
    framebuffer.pitch = mode->pitch;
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

    framebuffer_use(&framebuffer);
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
        else if (old->device == VIDEO_DEVICE_SVGA)
        {
            bios_mode = TRUE;
        }
    }

    if (!set_device_mode(mode, bios_mode))
    {
        // The BIOS may have changed some registers already
        vbe_set_bios_text_mode(mono);
        current = display_default_mode();
        vga_set_mode((uint8_t) current, video_palette_style(display_find_mode(current), mono));
        return FALSE;
    }

    current = number;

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
    return vga_crtc_port();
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

    switch (mode->model)
    {
        case VIDEO_MODEL_PACKED:
            framebuffer_draw_char(col, row, character, attribute, cursor);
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

    switch (mode->model)
    {
        case VIDEO_MODEL_PACKED:
            framebuffer_fill(color);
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
