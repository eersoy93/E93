/* DESCRIPTION: E93 Video Mode Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "video_decode.h"

#include <stddef.h>
#include <stdint.h>

// Little-endian fields of the BIOS blocks
static uint16_t read16(const uint8_t * bytes, uint32_t offset)
{
    return (uint16_t) (bytes[offset] | (bytes[offset + 1] << 8));
}

static uint32_t read32(const uint8_t * bytes, uint32_t offset)
{
    return (uint32_t) read16(bytes, offset) | ((uint32_t) read16(bytes, offset + 2) << 16);
}

// Bounded text helpers for the fixed-size texts
static uint32_t text_put(char * text, uint32_t position, uint32_t size, const char * part)
{
    while (*part != '\0' && position + 1 < size)
    {
        text[position++] = *part++;
    }

    text[position] = '\0';
    return position;
}

static uint32_t text_put_number(char * text, uint32_t position, uint32_t size, uint32_t number)
{
    char digits[12];
    int count = 0;

    do
    {
        digits[count++] = (char) ('0' + number % 10);
        number /= 10;
    } while (number != 0);

    while (count > 0 && position + 1 < size)
    {
        text[position++] = digits[--count];
    }

    text[position] = '\0';
    return position;
}


// The Mode List

void video_list_clear(struct video_mode_list * list)
{
    list->count = 0;
}

boolean video_list_add(struct video_mode_list * list, const struct video_mode * mode)
{
    if (list->count >= VIDEO_MODE_LIMIT)
    {
        return FALSE;
    }

    list->modes[list->count++] = *mode;
    return TRUE;
}

uint16_t video_list_first(const struct video_mode_list * list, uint8_t device)
{
    for (uint16_t i = 0; i < list->count; i++)
    {
        if (list->modes[i].device == device)
        {
            return i;
        }
    }

    return list->count;
}

uint16_t video_list_device_count(const struct video_mode_list * list, uint8_t device)
{
    uint16_t count = 0;

    for (uint16_t i = 0; i < list->count; i++)
    {
        if (list->modes[i].device == device)
        {
            count++;
        }
    }

    return count;
}

void video_set_console_size(struct video_mode * mode)
{
    mode->char_height = (mode->height >= 400) ? 16 : 8;
    mode->cols = (uint8_t) (mode->width / 8);
    mode->rows = (uint8_t) (mode->height / mode->char_height);
}

uint8_t video_line_banks(const struct video_mode * mode)
{
    if (!(mode->flags & VIDEO_FLAG_LINE_BANKS))
    {
        return 1;
    }

    return (mode->height > 200) ? 4 : 2;
}

void video_format_resolution(const struct video_mode * mode, char text[16])
{
    uint32_t position = text_put_number(text, 0, 16, mode->width);

    position = text_put(text, position, 16, "x");
    position = text_put_number(text, position, 16, mode->height);

    if (mode->model == VIDEO_MODEL_TEXT)
    {
        text_put(text, position, 16, " text");
    }
}

void video_format_colors(const struct video_mode * mode, char text[16])
{
    char * count;

    if (mode->flags & VIDEO_FLAG_MONO)
    {
        text_put(text, 0, 16, "monochrome");
        return;
    }

    switch (mode->bpp)
    {
        case 1:
            count = "2";
            break;
        case 2:
            count = "4";
            break;
        case 8:
            count = "256";
            break;
        case 15:
            count = "32K";
            break;
        case 16:
            count = "64K";
            break;
        case 24:
        case 32:
            count = "16M";
            break;
        default:
            count = "16";  // Text modes and 4 bits per pixel
            break;
    }

    uint32_t position = text_put(text, 0, 16, count);

    text_put(text, position, 16, (mode->flags & VIDEO_FLAG_GRAY) ? " grays" : " colors");
}


// Colors

uint32_t video_color_rgb(uint8_t color)
{
    uint32_t bright = (color & 0x08) ? 0x55 : 0x00;
    uint32_t red = ((color & 0x04) ? 0xAA : 0x00) + bright;
    uint32_t green = ((color & 0x02) ? 0xAA : 0x00) + bright;
    uint32_t blue = ((color & 0x01) ? 0xAA : 0x00) + bright;

    // Dark yellow is shown as brown
    if ((color & 0x0F) == 0x06)
    {
        green = 0x55;
    }

    return (red << 16) | (green << 8) | blue;
}

uint8_t video_color_gray(uint8_t color)
{
    uint32_t rgb = video_color_rgb(color);

    if (rgb == 0)
    {
        return 0;
    }

    // The luminance of the color, put into 0x40-0xFF
    uint32_t luminance = (77 * ((rgb >> 16) & 0xFF) + 150 * ((rgb >> 8) & 0xFF) + 29 * (rgb & 0xFF)) >> 8;

    return (uint8_t) (0x40 + luminance * (0xFF - 0x40) / 0xFF);
}

uint8_t video_palette_style(const struct video_mode * mode, boolean mono_display)
{
    if ((mode->flags & VIDEO_FLAG_MONO) && mode->model != VIDEO_MODEL_TEXT)
    {
        return VIDEO_PALETTE_MONO;
    }

    if (mono_display || (mode->flags & (VIDEO_FLAG_GRAY | VIDEO_FLAG_MONO)))
    {
        return VIDEO_PALETTE_GRAY;
    }

    return VIDEO_PALETTE_COLOR;
}

uint32_t video_palette_rgb(uint8_t entry, uint8_t style)
{
    entry &= 0x0F;

    if (style == VIDEO_PALETTE_MONO)
    {
        return (entry != 0) ? 0xFFFFFF : 0x000000;
    }

    if (style == VIDEO_PALETTE_GRAY)
    {
        return (uint32_t) video_color_gray(entry) * 0x010101;
    }

    return video_color_rgb(entry);
}

static uint32_t pack_component(uint32_t value, uint8_t size, uint8_t position)
{
    if (size == 0)
    {
        return 0;
    }

    if (size < 8)
    {
        value >>= 8 - size;
    }

    return value << position;
}

uint32_t video_color_value(uint8_t color, const struct video_mode * mode)
{
    color &= 0x0F;

    if (mode->flags & VIDEO_FLAG_MONO)
    {
        if (color == 0)
        {
            return 0;
        }

        return (mode->model == VIDEO_MODEL_PACKED && mode->bpp == 1) ? 1 : 0x0F;
    }

    if (mode->model == VIDEO_MODEL_PACKED && mode->bpp == 2)
    {
        return video_cga_color(color);
    }

    if (mode->model != VIDEO_MODEL_PACKED || mode->bpp <= 8)
    {
        return color;
    }

    uint32_t rgb = video_color_rgb(color);

    if (mode->flags & VIDEO_FLAG_GRAY)
    {
        rgb = (uint32_t) video_color_gray(color) * 0x010101;
    }

    const struct video_pixel_format * format = &mode->format;

    return pack_component((rgb >> 16) & 0xFF, format->red_size, format->red_position) |
           pack_component((rgb >> 8) & 0xFF, format->green_size, format->green_position) |
           pack_component(rgb & 0xFF, format->blue_size, format->blue_position);
}

uint8_t video_mono_attribute(uint8_t attribute)
{
    if (attribute & 0x70)
    {
        return 0x70;
    }

    return (attribute & 0x0F) ? 0x0F : 0x00;
}

uint8_t video_cga_color(uint8_t color)
{
    // Indexed by the console color: black, blue, green, cyan, red,
    // magenta, brown, light gray, then the bright ones
    static const uint8_t values[16] = {0, 1, 1, 1, 2, 2, 2, 3, 3, 1, 1, 1, 2, 2, 3, 3};

    return values[color & 0x0F];
}

uint8_t video_cga_attribute(uint8_t attribute)
{
    uint8_t foreground = attribute & 0x0F;
    uint8_t background = (attribute >> 4) & 0x07;
    uint8_t background_value = video_cga_color(background);

    if (foreground == background || video_cga_color(foreground) != background_value)
    {
        return attribute;
    }

    return (uint8_t) ((attribute & 0xF0) | ((background_value == 0) ? 0x0F : 0x00));
}

boolean video_clip_rect(int32_t * x, int32_t * y, int32_t * width, int32_t * height, uint16_t screen_width,
                        uint16_t screen_height)
{
    if (*width <= 0 || *height <= 0)
    {
        return FALSE;
    }

    // The right and bottom edges, one past the last pixel, in 64 bits so
    // that large values do not wrap
    int64_t right = (int64_t) *x + *width;
    int64_t bottom = (int64_t) *y + *height;

    if (*x < 0)
    {
        *x = 0;
    }

    if (*y < 0)
    {
        *y = 0;
    }

    if (right > screen_width)
    {
        right = screen_width;
    }

    if (bottom > screen_height)
    {
        bottom = screen_height;
    }

    if (right <= *x || bottom <= *y)
    {
        return FALSE;
    }

    *width = (int32_t) (right - *x);
    *height = (int32_t) (bottom - *y);
    return TRUE;
}

uint8_t video_color_count(const struct video_mode * mode)
{
    if (mode->flags & VIDEO_FLAG_MONO)
    {
        return 2;
    }

    if (mode->model == VIDEO_MODEL_PACKED && mode->bpp == 2)
    {
        return 4;
    }

    return 16;
}


// VESA BIOS Extensions

// The offsets of the controller information block
#define VBE_INFO_SIGNATURE        0
#define VBE_INFO_VERSION          4
#define VBE_INFO_OEM_STRING       6
#define VBE_INFO_CAPABILITIES     10
#define VBE_INFO_MODE_LIST        14
#define VBE_INFO_TOTAL_MEMORY     18   // In 64 KB units
#define VBE_INFO_VENDOR_NAME      22   // VBE 2.0
#define VBE_INFO_PRODUCT_NAME     26
#define VBE_INFO_PRODUCT_REVISION 30

// The offsets of the mode information block
#define VBE_MODE_ATTRIBUTES       0
#define VBE_MODE_WINDOW_A         2
#define VBE_MODE_WINDOW_SIZE      6    // In KB
#define VBE_MODE_WINDOW_A_SEGMENT 8
#define VBE_MODE_PITCH            16
#define VBE_MODE_WIDTH            18
#define VBE_MODE_HEIGHT           20
#define VBE_MODE_CHAR_HEIGHT      23
#define VBE_MODE_PLANES           24
#define VBE_MODE_BPP              25
#define VBE_MODE_MEMORY_MODEL     27
#define VBE_MODE_RED_SIZE         31   // Then the red position, green, blue
#define VBE_MODE_FRAMEBUFFER      40   // VBE 2.0
#define VBE_MODE_LINEAR_PITCH     50   // VBE 3.0
#define VBE_MODE_LINEAR_RED_SIZE  54

// Mode attributes
#define VBE_ATTRIBUTE_SUPPORTED   0x0001
#define VBE_ATTRIBUTE_COLOR       0x0008
#define VBE_ATTRIBUTE_GRAPHICS    0x0010
#define VBE_ATTRIBUTE_NOT_VGA     0x0020
#define VBE_ATTRIBUTE_NO_WINDOW   0x0040
#define VBE_ATTRIBUTE_LINEAR      0x0080

// Window attributes: it exists and can be written
#define VBE_WINDOW_WRITABLE       0x05

// Memory models
#define VBE_MODEL_TEXT    0
#define VBE_MODEL_PLANAR  3
#define VBE_MODEL_PACKED  4
#define VBE_MODEL_DIRECT  6

uint32_t vbe_far_to_linear(uint32_t far_pointer)
{
    return ((far_pointer >> 16) << 4) + (far_pointer & 0xFFFF);
}

boolean vbe_decode_controller(const uint8_t * block, struct vbe_controller * controller)
{
    if (block[0] != 'V' || block[1] != 'E' || block[2] != 'S' || block[3] != 'A')
    {
        return FALSE;
    }

    controller->version = read16(block, VBE_INFO_VERSION);
    controller->oem_string = vbe_far_to_linear(read32(block, VBE_INFO_OEM_STRING));
    controller->capabilities = read32(block, VBE_INFO_CAPABILITIES);
    controller->mode_list = vbe_far_to_linear(read32(block, VBE_INFO_MODE_LIST));
    controller->memory_kb = (uint32_t) read16(block, VBE_INFO_TOTAL_MEMORY) * 64;
    controller->vendor_name = 0;
    controller->product_name = 0;
    controller->product_revision = 0;

    if (controller->version >= 0x0200)
    {
        controller->vendor_name = vbe_far_to_linear(read32(block, VBE_INFO_VENDOR_NAME));
        controller->product_name = vbe_far_to_linear(read32(block, VBE_INFO_PRODUCT_NAME));
        controller->product_revision = vbe_far_to_linear(read32(block, VBE_INFO_PRODUCT_REVISION));
    }

    return TRUE;
}

void vbe_format_version(uint16_t version, char text[8])
{
    // The version is in BCD: 0x0102 is 1.2
    uint32_t major = ((version >> 12) & 0x0F) * 10 + ((version >> 8) & 0x0F);
    uint32_t minor = ((version >> 4) & 0x0F) * 10 + (version & 0x0F);

    if (minor >= 10 && minor % 10 == 0)
    {
        minor /= 10;
    }

    uint32_t position = text_put_number(text, 0, 8, major);

    position = text_put(text, position, 8, ".");
    text_put_number(text, position, 8, minor);
}

void vbe_copy_string(const uint8_t * source, uint32_t available, char * text, uint32_t size)
{
    uint32_t start = 0;
    uint32_t length = 0;

    while (start < available && source[start] == ' ')
    {
        start++;
    }

    for (uint32_t i = start; i < available && source[i] != '\0' && length + 1 < size; i++)
    {
        uint8_t character = source[i];

        text[length++] = (character >= 0x20 && character < 0x7F) ? (char) character : '?';
    }

    while (length > 0 && text[length - 1] == ' ')
    {
        length--;
    }

    text[length] = '\0';
}

static void set_format(struct video_pixel_format * format, const uint8_t * fields)
{
    format->red_size = fields[0];
    format->red_position = fields[1];
    format->green_size = fields[2];
    format->green_position = fields[3];
    format->blue_size = fields[4];
    format->blue_position = fields[5];
}

// The usual layouts, for BIOSes that give no masks
static void default_format(struct video_pixel_format * format, uint8_t bpp)
{
    static const uint8_t format_15[6] = {5, 10, 5, 5, 5, 0};
    static const uint8_t format_16[6] = {5, 11, 6, 5, 5, 0};
    static const uint8_t format_24[6] = {8, 16, 8, 8, 8, 0};

    set_format(format, (bpp == 15) ? format_15 : (bpp == 16) ? format_16 : format_24);
}

static uint8_t decode_text_mode(const uint8_t * info, uint16_t attributes, struct video_mode * mode)
{
    uint16_t segment = read16(info, VBE_MODE_WINDOW_A_SEGMENT);

    if (info[VBE_MODE_MEMORY_MODEL] != VBE_MODEL_TEXT || (attributes & VBE_ATTRIBUTE_NO_WINDOW) ||
        (segment != 0xB800 && segment != 0xB000))
    {
        return VBE_MODE_FORMAT;
    }

    if (mode->width < 40 || mode->height < 25)
    {
        return VBE_MODE_TOO_SMALL;
    }

    if (mode->width > VIDEO_CONSOLE_COLS_LIMIT || mode->height > VIDEO_CONSOLE_ROWS_LIMIT ||
        (uint32_t) mode->width * mode->height * 2 > 0x8000)
    {
        return VBE_MODE_TOO_LARGE;
    }

    mode->model = VIDEO_MODEL_TEXT;
    mode->bpp = 0;
    mode->cols = (uint8_t) mode->width;
    mode->rows = (uint8_t) mode->height;
    mode->char_height = info[VBE_MODE_CHAR_HEIGHT] ? info[VBE_MODE_CHAR_HEIGHT] : 16;
    mode->address = (uint32_t) segment << 4;
    mode->pitch = (uint32_t) mode->width * 2;

    if (!(attributes & VBE_ATTRIBUTE_COLOR) || segment == 0xB000)
    {
        mode->flags |= VIDEO_FLAG_MONO;
    }

    return VBE_MODE_USABLE;
}

uint8_t vbe_decode_mode(const uint8_t * info, uint16_t number, uint16_t version, struct video_mode * mode)
{
    uint16_t attributes = read16(info, VBE_MODE_ATTRIBUTES);
    uint8_t memory_model = info[VBE_MODE_MEMORY_MODEL];
    uint8_t bpp = info[VBE_MODE_BPP];

    mode->device = VIDEO_DEVICE_SVGA;
    mode->flags = 0;
    mode->id = number;
    mode->width = read16(info, VBE_MODE_WIDTH);
    mode->height = read16(info, VBE_MODE_HEIGHT);
    mode->address = 0;
    mode->pitch = read16(info, VBE_MODE_PITCH);
    mode->format = (struct video_pixel_format) {0, 0, 0, 0, 0, 0};

    // The resolution is optional before VBE 1.2 (attribute bit 1)
    if (!(attributes & VBE_ATTRIBUTE_SUPPORTED) || (version < 0x0102 && !(attributes & 0x0002)))
    {
        return VBE_MODE_UNSUPPORTED;
    }

    if (!(attributes & VBE_ATTRIBUTE_GRAPHICS))
    {
        return decode_text_mode(info, attributes, mode);
    }

    if (mode->width < VIDEO_WIDTH_MIN || mode->height < VIDEO_HEIGHT_MIN)
    {
        return VBE_MODE_TOO_SMALL;
    }

    if (mode->width > VIDEO_WIDTH_LIMIT || mode->height > VIDEO_HEIGHT_LIMIT)
    {
        return VBE_MODE_TOO_LARGE;
    }

    uint32_t framebuffer = read32(info, VBE_MODE_FRAMEBUFFER);
    boolean linear = version >= 0x0200 && (attributes & VBE_ATTRIBUTE_LINEAR) && framebuffer != 0;
    boolean direct = (memory_model == VBE_MODEL_DIRECT || memory_model == VBE_MODEL_PACKED) && bpp >= 15;

    if (direct && bpp == 16 && info[VBE_MODE_RED_SIZE + 2] == 5)
    {
        bpp = 15;
    }

    mode->bpp = bpp;

    if (bpp == 1 || !(attributes & VBE_ATTRIBUTE_COLOR))
    {
        mode->flags |= VIDEO_FLAG_MONO;
    }

    if (memory_model == VBE_MODEL_PLANAR && (bpp == 1 || bpp == 4) && info[VBE_MODE_PLANES] == bpp)
    {
        // Drawn with the VGA registers through the window at 0xA0000
        uint32_t plane_size = mode->pitch * (uint32_t) mode->height;

        if ((attributes & (VBE_ATTRIBUTE_NOT_VGA | VBE_ATTRIBUTE_NO_WINDOW)) ||
            (info[VBE_MODE_WINDOW_A] & VBE_WINDOW_WRITABLE) != VBE_WINDOW_WRITABLE ||
            read16(info, VBE_MODE_WINDOW_A_SEGMENT) != 0xA000 || plane_size > 0x10000 ||
            plane_size > (uint32_t) read16(info, VBE_MODE_WINDOW_SIZE) * 1024 || mode->pitch < mode->width / 8)
        {
            return VBE_MODE_NO_ACCESS;
        }

        mode->model = VIDEO_MODEL_PLANAR;
        mode->address = 0xA0000;
        video_set_console_size(mode);
        return VBE_MODE_USABLE;
    }

    boolean packed = memory_model == VBE_MODEL_PACKED && (bpp == 1 || bpp == 4 || bpp == 8);

    if (!packed && !direct)
    {
        return VBE_MODE_FORMAT;
    }

    if (direct && bpp != 15 && bpp != 16 && bpp != 24 && bpp != 32)
    {
        return VBE_MODE_FORMAT;
    }

    if (!linear)
    {
        return VBE_MODE_NO_ACCESS;
    }

    if (version >= 0x0300 && read16(info, VBE_MODE_LINEAR_PITCH) != 0)
    {
        mode->pitch = read16(info, VBE_MODE_LINEAR_PITCH);
    }

    if (mode->pitch < ((uint32_t) mode->width * ((bpp == 15) ? 16 : bpp) + 7) / 8)
    {
        return VBE_MODE_FORMAT;
    }

    if (direct)
    {
        uint32_t fields = (version >= 0x0300 && info[VBE_MODE_LINEAR_RED_SIZE] != 0) ?
                          VBE_MODE_LINEAR_RED_SIZE : VBE_MODE_RED_SIZE;

        set_format(&mode->format, info + fields);

        if (mode->format.red_size == 0 || mode->format.green_size == 0 || mode->format.blue_size == 0)
        {
            default_format(&mode->format, bpp);
        }
    }

    mode->model = VIDEO_MODEL_PACKED;
    mode->flags |= VIDEO_FLAG_LINEAR;
    mode->address = framebuffer;
    video_set_console_size(mode);
    return VBE_MODE_USABLE;
}

// Compares the sort keys of two modes: negative if a comes first
static int32_t compare_modes(const struct video_mode * a, const struct video_mode * b)
{
    int32_t a_text = (a->model == VIDEO_MODEL_TEXT) ? 0 : 1;
    int32_t b_text = (b->model == VIDEO_MODEL_TEXT) ? 0 : 1;

    if (a_text != b_text)
    {
        return a_text - b_text;
    }

    if (a->width != b->width)
    {
        return (int32_t) a->width - (int32_t) b->width;
    }

    if (a->height != b->height)
    {
        return (int32_t) a->height - (int32_t) b->height;
    }

    if (a->bpp != b->bpp)
    {
        return (int32_t) a->bpp - (int32_t) b->bpp;
    }

    return (int32_t) (a->flags & VIDEO_FLAG_MONO) - (int32_t) (b->flags & VIDEO_FLAG_MONO);
}

boolean vbe_insert_mode(struct video_mode * modes, uint16_t * count, uint16_t limit, const struct video_mode * mode)
{
    uint16_t position = 0;

    while (position < *count && compare_modes(&modes[position], mode) < 0)
    {
        position++;
    }

    if (position < *count && compare_modes(&modes[position], mode) == 0)
    {
        return FALSE;
    }

    if (position >= limit)
    {
        return FALSE;
    }

    uint16_t last = (*count < limit) ? *count : (uint16_t) (limit - 1);

    for (uint16_t i = last; i > position; i--)
    {
        modes[i] = modes[i - 1];
    }

    modes[position] = *mode;

    if (*count < limit)
    {
        (*count)++;
    }

    return TRUE;
}


// IBM 8514/A

void ibm8514_decode_status(uint16_t status, struct ibm8514_info * info)
{
    info->monitor_id = (uint8_t) ((status >> 4) & 0x07);
    info->eight_planes = (status & 0x0080) != 0;

    // The IDs of the 640x480 monitors are 5 (8503) and 6 (8512, 8513)
    info->mono = info->monitor_id == 1 || info->monitor_id == 5;
    info->high_resolution = info->monitor_id != 5 && info->monitor_id != 6;
}

char * ibm8514_monitor_name(uint8_t monitor_id)
{
    switch (monitor_id)
    {
        case 1:
            return "IBM 8507, monochrome";
        case 2:
            return "IBM 8514";
        case 3:
            return "IBM 8515";
        case 5:
            return "IBM 8503, monochrome";
        case 6:
            return "IBM 8512 or 8513";
        case 7:
            return "none";
        default:
            return "unknown";
    }
}

uint8_t ibm8514_build_modes(const struct ibm8514_info * info, struct video_mode * modes)
{
    uint8_t count = 0;

    for (uint8_t i = 0; i < 2; i++)
    {
        if (i == IBM8514_MODE_1024x768 && !info->high_resolution)
        {
            continue;
        }

        struct video_mode * mode = &modes[count++];

        mode->device = VIDEO_DEVICE_8514;
        mode->model = VIDEO_MODEL_ENGINE;
        mode->flags = (uint8_t) ((info->mono ? VIDEO_FLAG_GRAY : 0) |
                                 ((i == IBM8514_MODE_1024x768) ? VIDEO_FLAG_INTERLACED : 0));
        mode->bpp = info->eight_planes ? 8 : 4;
        mode->width = (i == IBM8514_MODE_1024x768) ? 1024 : 640;
        mode->height = (i == IBM8514_MODE_1024x768) ? 768 : 480;
        mode->id = i;
        mode->address = 0;
        mode->pitch = 1024;  // The bitmap is 1024 pixels wide
        mode->format = (struct video_pixel_format) {0, 0, 0, 0, 0, 0};
        video_set_console_size(mode);
    }

    return count;
}


// IBM XGA

boolean xga_adapter_id_ok(uint16_t adapter_id)
{
    return adapter_id >= XGA_ADAPTER_ID_FIRST && adapter_id <= XGA_ADAPTER_ID_LAST;
}

boolean xga_decode_pos(uint16_t adapter_id, uint8_t pos2, struct xga_info * info)
{
    if (!xga_adapter_id_ok(adapter_id) || !(pos2 & 0x01))
    {
        return FALSE;
    }

    info->adapter_id = adapter_id;
    info->xga2 = adapter_id == XGA2_ADAPTER_ID;
    info->isa = FALSE;
    info->instance = (uint8_t) ((pos2 >> 1) & 0x07);
    info->io_base = (uint16_t) (0x2100 + 0x10 * info->instance);
    info->monitor_id = 0x0F;
    info->memory_kb = info->xga2 ? 1024 : 512;
    info->mono = FALSE;
    info->high_resolution = TRUE;
    return TRUE;
}

char * xga_adapter_name(const struct xga_info * info)
{
    if (info->isa)
    {
        return info->xga2 ? "INMOS XGA-2" : "INMOS XGA";
    }

    return info->xga2 ? "XGA-2" : "XGA";
}

void xga_decode_display(uint8_t monitor_id, uint8_t memory_config, struct xga_info * info)
{
    info->monitor_id = monitor_id & 0x0F;

    // A 32-bit serializer means two banks of video memory: 1 MB
    info->memory_kb = (info->xga2 || (memory_config & 0x03) == 0x02) ? 1024 : 512;
    info->mono = info->monitor_id == 0x09 || info->monitor_id == 0x0D;
    info->high_resolution = info->monitor_id != 0x0D && info->monitor_id != 0x0E;
}

char * xga_monitor_name(uint8_t monitor_id)
{
    switch (monitor_id)
    {
        case 0x09:
            return "IBM 8507 or 8604, monochrome";
        case 0x0A:
            return "IBM 8514";
        case 0x0B:
            return "IBM 8515";
        case 0x0D:
            return "IBM 8503, monochrome";
        case 0x0E:
            return "IBM 8512 or 8513";
        case 0x0F:
            return "none";
        default:
            return "unknown";
    }
}

uint8_t xga_build_modes(const struct xga_info * info, struct video_mode * modes)
{
    static const uint16_t widths[XGA_MODE_LIMIT] = {640, 640, 1024, 1024};
    static const uint8_t bpps[XGA_MODE_LIMIT] = {4, 8, 4, 8};
    uint8_t count = 0;

    for (uint8_t i = 0; i < XGA_MODE_LIMIT; i++)
    {
        uint16_t width = widths[i];
        uint16_t height = (width == 1024) ? 768 : 480;
        uint32_t size = (uint32_t) width * height * bpps[i] / 8;

        if (size > (uint32_t) info->memory_kb * 1024 || (width == 1024 && !info->high_resolution))
        {
            continue;
        }

        struct video_mode * mode = &modes[count++];

        mode->device = VIDEO_DEVICE_XGA;
        mode->model = VIDEO_MODEL_PACKED;
        mode->flags = VIDEO_FLAG_BANKED;
        mode->bpp = bpps[i];
        mode->width = width;
        mode->height = height;
        mode->id = i;
        mode->address = 0xA0000;
        mode->pitch = (uint32_t) width * bpps[i] / 8;
        mode->format = (struct video_pixel_format) {0, 0, 0, 0, 0, 0};

        if (bpps[i] < 8)
        {
            mode->flags |= VIDEO_FLAG_LSB_FIRST;
        }

        if (info->mono)
        {
            mode->flags |= VIDEO_FLAG_GRAY;
        }

        if (width == 1024)
        {
            mode->flags |= VIDEO_FLAG_INTERLACED;
        }

        video_set_console_size(mode);
    }

    return count;
}


// IBM EGA, CGA and MDA

// The EGA switches with an Enhanced Color Display in its 350 line mode:
// with the EGA as the second adapter (beside an MDA) or as the first one
#define EGA_SWITCHES_HIGH_SECOND  0x03
#define EGA_SWITCHES_HIGH_FIRST   0x09

boolean ega_decode_info(uint16_t bx, uint16_t cx, struct ega_info * info)
{
    uint8_t memory = (uint8_t) (bx & 0xFF);
    uint8_t display = (uint8_t) (bx >> 8);

    // Without an EGA BIOS the registers come back as they were given
    if (memory > 3 || display > 1)
    {
        return FALSE;
    }

    info->memory_kb = (uint16_t) (64 * (memory + 1));
    info->mono = (display == 1);
    info->switches = (uint8_t) (cx & 0x0F);
    info->high_resolution = !info->mono && (info->switches == EGA_SWITCHES_HIGH_SECOND ||
                                            info->switches == EGA_SWITCHES_HIGH_FIRST);
    return TRUE;
}

char * ega_display_name(const struct ega_info * info)
{
    if (info->mono)
    {
        return "Monochrome Display";
    }

    return info->high_resolution ? "Enhanced Color Display" : "Color Display";
}

// A mode of the BIOS: text modes have the size in characters, graphics
// modes in pixels
static void legacy_mode(struct video_mode * mode, uint8_t device, uint8_t bios_mode, uint8_t model, uint8_t bpp,
                        uint16_t width, uint16_t height, uint8_t char_height)
{
    mode->device = device;
    mode->model = model;
    mode->flags = 0;
    mode->bpp = bpp;
    mode->width = width;
    mode->height = height;
    mode->id = bios_mode;
    mode->format = (struct video_pixel_format) {0, 0, 0, 0, 0, 0};

    if (model == VIDEO_MODEL_TEXT)
    {
        mode->cols = (uint8_t) width;
        mode->rows = (uint8_t) height;
        mode->char_height = char_height;
        mode->address = 0xB8000;
        mode->pitch = (uint32_t) width * 2;
        return;
    }

    video_set_console_size(mode);

    if (model == VIDEO_MODEL_PLANAR)
    {
        // 8 pixels of a plane in a byte
        mode->address = 0xA0000;
        mode->pitch = width / 8u;
    }
    else
    {
        // The even scan lines at 0xB8000 and the odd ones at 0xBA000 (or
        // four banks with more than 200 lines)
        mode->flags = VIDEO_FLAG_LINE_BANKS;
        mode->address = 0xB8000;
        mode->pitch = (uint32_t) width * bpp / 8;
    }
}

static void mono_text_mode(struct video_mode * mode, uint8_t device)
{
    legacy_mode(mode, device, 0x07, VIDEO_MODEL_TEXT, 0, 80, 25, 14);
    mode->flags = VIDEO_FLAG_MONO;
    mode->address = 0xB0000;
}

uint8_t ega_build_modes(const struct ega_info * info, struct video_mode * modes)
{
    if (info->mono)
    {
        mono_text_mode(&modes[0], VIDEO_DEVICE_EGA);
        return 1;
    }

    // 350 lines give characters of 14 scan lines, 200 lines 8
    uint8_t char_height = info->high_resolution ? 14 : 8;
    uint8_t count = 0;

    legacy_mode(&modes[count++], VIDEO_DEVICE_EGA, 0x01, VIDEO_MODEL_TEXT, 0, 40, 25, char_height);
    legacy_mode(&modes[count++], VIDEO_DEVICE_EGA, 0x03, VIDEO_MODEL_TEXT, 0, 80, 25, char_height);
    legacy_mode(&modes[count++], VIDEO_DEVICE_EGA, 0x0D, VIDEO_MODEL_PLANAR, 4, 320, 200, 0);
    legacy_mode(&modes[count++], VIDEO_DEVICE_EGA, 0x0E, VIDEO_MODEL_PLANAR, 4, 640, 200, 0);

    // 28000 bytes a plane; with 64 KB the mode has only 4 colors
    if (info->high_resolution && info->memory_kb >= 128)
    {
        legacy_mode(&modes[count++], VIDEO_DEVICE_EGA, 0x10, VIDEO_MODEL_PLANAR, 4, 640, 350, 0);
    }

    return count;
}

uint8_t cga_build_modes(struct video_mode * modes)
{
    legacy_mode(&modes[0], VIDEO_DEVICE_CGA, 0x01, VIDEO_MODEL_TEXT, 0, 40, 25, 8);
    legacy_mode(&modes[1], VIDEO_DEVICE_CGA, 0x03, VIDEO_MODEL_TEXT, 0, 80, 25, 8);
    legacy_mode(&modes[2], VIDEO_DEVICE_CGA, 0x04, VIDEO_MODEL_PACKED, 2, 320, 200, 0);
    legacy_mode(&modes[3], VIDEO_DEVICE_CGA, 0x06, VIDEO_MODEL_PACKED, 1, 640, 200, 0);
    modes[3].flags |= VIDEO_FLAG_MONO;
    return CGA_MODE_LIMIT;
}

uint8_t mda_build_modes(struct video_mode * modes)
{
    mono_text_mode(&modes[0], VIDEO_DEVICE_MDA);
    return 1;
}


// IBM MCGA

boolean mcga_decode_display(uint16_t ax, uint16_t bx, boolean * mono)
{
    uint8_t code = (uint8_t) (bx & 0xFF);

    if ((ax & 0xFF) != 0x1A || (code != MCGA_DISPLAY_MONO && code != MCGA_DISPLAY_COLOR))
    {
        return FALSE;
    }

    *mono = (code == MCGA_DISPLAY_MONO);
    return TRUE;
}

// A graphics mode with one plane at 0xA0000
static void mcga_linear_mode(struct video_mode * mode, uint8_t bios_mode, uint8_t bpp, uint16_t width,
                             uint16_t height)
{
    legacy_mode(mode, VIDEO_DEVICE_MCGA, bios_mode, VIDEO_MODEL_PACKED, bpp, width, height, 0);
    mode->flags = (bpp == 1) ? VIDEO_FLAG_MONO : 0;
    mode->address = 0xA0000;
}

uint8_t mcga_build_modes(struct video_mode * modes)
{
    legacy_mode(&modes[0], VIDEO_DEVICE_MCGA, 0x01, VIDEO_MODEL_TEXT, 0, 40, 25, 16);
    legacy_mode(&modes[1], VIDEO_DEVICE_MCGA, 0x03, VIDEO_MODEL_TEXT, 0, 80, 25, 16);
    legacy_mode(&modes[2], VIDEO_DEVICE_MCGA, 0x04, VIDEO_MODEL_PACKED, 2, 320, 200, 0);
    legacy_mode(&modes[3], VIDEO_DEVICE_MCGA, 0x06, VIDEO_MODEL_PACKED, 1, 640, 200, 0);
    modes[3].flags |= VIDEO_FLAG_MONO;
    mcga_linear_mode(&modes[4], 0x11, 1, 640, 480);
    mcga_linear_mode(&modes[5], 0x13, 8, 320, 200);
    return MCGA_MODE_LIMIT;
}


// Hercules

uint8_t hercules_decode_id(uint8_t status)
{
    switch (status & 0x70)
    {
        case 0x10:
            return HERCULES_PLUS;
        case 0x50:
            return HERCULES_INCOLOR;
        default:
            return HERCULES_GRAPHICS;
    }
}

char * hercules_card_name(uint8_t card)
{
    switch (card)
    {
        case HERCULES_PLUS:
            return "Hercules Graphics Card Plus";
        case HERCULES_INCOLOR:
            return "Hercules InColor Card";
        default:
            return "Hercules Graphics Card";
    }
}

uint8_t hercules_build_modes(uint8_t card, struct video_mode * modes)
{
    boolean incolor = (card == HERCULES_INCOLOR);

    mono_text_mode(&modes[0], VIDEO_DEVICE_HERCULES);

    // 90 bytes a scan line (in each plane of the InColor)
    legacy_mode(&modes[1], VIDEO_DEVICE_HERCULES, 0, VIDEO_MODEL_PACKED, incolor ? 4 : 1, 720, 348, 0);
    modes[1].address = 0xB0000;
    modes[1].pitch = 90;

    if (!incolor)
    {
        modes[1].flags |= VIDEO_FLAG_MONO;
    }

    return HERCULES_MODE_LIMIT;
}


// Olivetti

boolean olivetti_decode_status(uint8_t status)
{
    return (status & 0x30) == 0x20;
}

uint8_t olivetti_build_modes(struct video_mode * modes)
{
    legacy_mode(&modes[0], VIDEO_DEVICE_OLIVETTI, 0x01, VIDEO_MODEL_TEXT, 0, 40, 25, 16);
    legacy_mode(&modes[1], VIDEO_DEVICE_OLIVETTI, 0x03, VIDEO_MODEL_TEXT, 0, 80, 25, 16);
    legacy_mode(&modes[2], VIDEO_DEVICE_OLIVETTI, 0x04, VIDEO_MODEL_PACKED, 2, 320, 200, 0);
    legacy_mode(&modes[3], VIDEO_DEVICE_OLIVETTI, 0x06, VIDEO_MODEL_PACKED, 1, 640, 200, 0);
    legacy_mode(&modes[4], VIDEO_DEVICE_OLIVETTI, OLIVETTI_MODE_400, VIDEO_MODEL_PACKED, 1, 640, 400, 0);
    modes[3].flags |= VIDEO_FLAG_MONO;
    modes[4].flags |= VIDEO_FLAG_MONO;
    return OLIVETTI_MODE_LIMIT;
}


// Plantronics ColorPlus

uint8_t colorplus_build_modes(struct video_mode * modes)
{
    legacy_mode(&modes[0], VIDEO_DEVICE_CGA, 0x04, VIDEO_MODEL_PACKED, 4, 320, 200, 0);
    legacy_mode(&modes[1], VIDEO_DEVICE_CGA, 0x04, VIDEO_MODEL_PACKED, 2, 640, 200, 0);

    // Each plane has 80 bytes a scan line
    for (uint8_t i = 0; i < COLORPLUS_MODE_LIMIT; i++)
    {
        modes[i].flags |= VIDEO_FLAG_TWO_PLANES;
        modes[i].pitch = 80;
    }

    modes[0].id = (uint16_t) ((COLORPLUS_320x200x16 << 8) | 0x04);
    modes[1].id = (uint16_t) ((COLORPLUS_640x200x4 << 8) | 0x04);
    return COLORPLUS_MODE_LIMIT;
}

uint8_t colorplus_plane_bits(uint8_t value, uint8_t bpp, uint8_t plane)
{
    if (bpp == 2)
    {
        return (uint8_t) ((value >> plane) & 0x01);
    }

    // The console colors are IRGB
    uint8_t intensity = (value >> 3) & 1;
    uint8_t red = (value >> 2) & 1;
    uint8_t green = (value >> 1) & 1;
    uint8_t blue = value & 1;

    return (plane == 0) ? (uint8_t) ((red << 1) | green) : (uint8_t) ((blue << 1) | intensity);
}


// IBM Professional Graphics Controller

// Hexadecimal opcodes
#define PGC_OPCODE_CLEARS  0x0F
#define PGC_OPCODE_DISPLA  0xD0
#define PGC_OPCODE_IMAGEW  0xD9
#define PGC_OPCODE_LUT     0xEE

void pgc_build_mode(struct video_mode * mode)
{
    mode->device = VIDEO_DEVICE_PGC;
    mode->model = VIDEO_MODEL_COMMANDS;
    mode->flags = 0;
    mode->bpp = 8;
    mode->width = PGC_WIDTH;
    mode->height = PGC_HEIGHT;
    mode->id = 0;
    mode->address = 0;
    mode->pitch = 0;
    mode->format = (struct video_pixel_format) {0, 0, 0, 0, 0, 0};
    video_set_console_size(mode);
}

uint8_t pgc_encode_display(uint8_t cga, uint8_t * out)
{
    out[0] = PGC_OPCODE_DISPLA;
    out[1] = cga ? 1 : 0;
    return 2;
}

uint8_t pgc_encode_clear(uint8_t color, uint8_t * out)
{
    out[0] = PGC_OPCODE_CLEARS;
    out[1] = color;
    return 2;
}

uint8_t pgc_encode_lut(uint8_t index, uint32_t rgb, uint8_t * out)
{
    out[0] = PGC_OPCODE_LUT;
    out[1] = index;
    out[2] = (uint8_t) ((rgb >> 20) & 0x0F);
    out[3] = (uint8_t) ((rgb >> 12) & 0x0F);
    out[4] = (uint8_t) ((rgb >> 4) & 0x0F);
    return 5;
}

static uint8_t put_word(uint8_t * out, uint8_t length, uint16_t value)
{
    out[length] = (uint8_t) value;
    out[length + 1] = (uint8_t) (value >> 8);
    return (uint8_t) (length + 2);
}

uint8_t pgc_encode_pixels(uint16_t x, uint16_t y, uint8_t bits, uint8_t foreground, uint8_t background,
                          uint8_t * out)
{
    uint8_t length = 1;

    out[0] = PGC_OPCODE_IMAGEW;
    length = put_word(out, length, (uint16_t) (PGC_HEIGHT - 1 - y));
    length = put_word(out, length, x);
    length = put_word(out, length, (uint16_t) (x + 7));

    // The pixels are run-length coded: a byte below 80h repeats the next
    // byte that many times and once more, from 80h up that many less 7Fh
    // bytes follow as they are
    if (bits == 0x00 || bits == 0xFF)
    {
        out[length++] = 7;
        out[length++] = bits ? foreground : background;
        return length;
    }

    out[length++] = 0x80 + 7;

    for (uint8_t i = 0; i < 8; i++)
    {
        out[length++] = (bits & (0x80 >> i)) ? foreground : background;
    }

    return length;
}

uint8_t pgc_encode_run(uint16_t x, uint16_t y, uint16_t count, uint8_t color, uint8_t * out)
{
    uint8_t length = 1;

    out[0] = PGC_OPCODE_IMAGEW;
    length = put_word(out, length, (uint16_t) (PGC_HEIGHT - 1 - y));
    length = put_word(out, length, x);
    length = put_word(out, length, (uint16_t) (x + count - 1));

    // One run: the color, count times
    out[length++] = (uint8_t) (count - 1);
    out[length++] = color;
    return length;
}
