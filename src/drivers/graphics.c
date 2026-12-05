/* DESCRIPTION: E93 Application Graphics Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "graphics.h"

#include "display.h"
#include "font.h"
#include "mouse.h"
#include "screen.h"
#include "../libc/utf8.h"

#include <stddef.h>

// The width of a character of the console's font
#define CHAR_WIDTH 8

static int32_t program_mode = -1;
static boolean used = FALSE;

// The rectangle that the application keeps its drawing in (E93_SYS_GFX_CLIP)
static boolean clipped = FALSE;
static int32_t clip_left;
static int32_t clip_top;
static int32_t clip_right;
static int32_t clip_bottom;

// The current mode if it is a graphics mode, or NULL
static const struct video_mode * graphics_mode(void)
{
    const struct video_mode * mode = display_find_mode(display_current_mode());

    return (mode != NULL && mode->model != VIDEO_MODEL_TEXT) ? mode : NULL;
}

// The mouse's pointer moves on the screen of the current mode, and starts
// at its center
static void fit_mouse(void)
{
    const struct video_mode * mode = graphics_mode();

    mouse_set_limits((mode != NULL) ? mode->width : 0, (mode != NULL) ? mode->height : 0);
}

void graphics_program_start(void)
{
    program_mode = display_current_mode();
    used = FALSE;
    clipped = FALSE;
    fit_mouse();
}

void graphics_program_end(void)
{
    if (used && program_mode >= 0)
    {
        screen_set_mode((uint16_t) program_mode);
    }

    used = FALSE;
    clipped = FALSE;
    fit_mouse();
}

void graphics_info(struct e93_gfx_info * info)
{
    const struct video_mode * mode = graphics_mode();

    info->mode = display_current_mode();
    info->graphics = (mode != NULL);
    info->width = (mode != NULL) ? mode->width : 0;
    info->height = (mode != NULL) ? mode->height : 0;
    info->colors = display_color_count();
    info->char_width = CHAR_WIDTH;
    info->char_height = (mode != NULL) ? mode->char_height : 0;
}

boolean graphics_active(void)
{
    return graphics_mode() != NULL;
}

int32_t graphics_set_mode(uint32_t number)
{
    int32_t wanted = (number == E93_GFX_DEFAULT_MODE) ? display_default_graphics_mode() : (int32_t) number;

    if (wanted < 0 || display_find_mode(wanted) == NULL)
    {
        return -1;
    }

    used = TRUE;
    clipped = FALSE;

    int32_t result = screen_set_mode((uint16_t) wanted) ? wanted : -1;

    fit_mouse();
    return result;
}

boolean graphics_fill_rect(int32_t x, int32_t y, int32_t width, int32_t height, uint8_t color)
{
    const struct video_mode * mode = graphics_mode();

    if (mode == NULL)
    {
        return FALSE;
    }

    used = TRUE;

    if (clipped)
    {
        // What is left of the rectangle within the application's own
        int32_t right = (x + width < clip_right) ? x + width : clip_right;
        int32_t bottom = (y + height < clip_bottom) ? y + height : clip_bottom;

        x = (x > clip_left) ? x : clip_left;
        y = (y > clip_top) ? y : clip_top;
        width = right - x;
        height = bottom - y;
    }

    if (video_clip_rect(&x, &y, &width, &height, mode->width, mode->height))
    {
        display_fill_rect((uint32_t) x, (uint32_t) y, (uint32_t) width, (uint32_t) height, color);
    }

    return TRUE;
}

boolean graphics_set_clip(int32_t x, int32_t y, int32_t width, int32_t height)
{
    if (graphics_mode() == NULL)
    {
        return FALSE;
    }

    clipped = (width > 0 && height > 0);
    clip_left = x;
    clip_top = y;
    clip_right = x + width;
    clip_bottom = y + height;
    return TRUE;
}

// Draws the set bits of a glyph, a run of them in a line at a time
static void draw_glyph(int32_t x, int32_t y, const uint8_t * glyph, uint8_t height, uint8_t color)
{
    for (uint8_t line = 0; line < height; line++)
    {
        uint8_t bits = glyph[line];
        int32_t start = -1;

        for (int32_t column = 0; column <= CHAR_WIDTH; column++)
        {
            boolean set = column < CHAR_WIDTH && (bits & (0x80 >> column));

            if (set && start < 0)
            {
                start = column;
            }
            else if (!set && start >= 0)
            {
                graphics_fill_rect(x + start, y + line, column - start, 1, color);
                start = -1;
            }
        }
    }
}

boolean graphics_draw_text(int32_t x, int32_t y, const char * text, uint8_t foreground, uint8_t background,
                           boolean transparent)
{
    const struct video_mode * mode = graphics_mode();

    if (mode == NULL)
    {
        return FALSE;
    }

    struct utf8_decoder decoder;
    uint32_t characters[2];

    utf8_decoder_reset(&decoder);

    for (const char * byte = text; *byte != '\0'; byte++)
    {
        uint8_t count = utf8_decode_byte(&decoder, (uint8_t) *byte, characters);

        for (uint8_t i = 0; i < count; i++)
        {
            // Control characters take no room
            if (characters[i] < 0x20)
            {
                continue;
            }

            if (!transparent)
            {
                graphics_fill_rect(x, y, CHAR_WIDTH, mode->char_height, background);
            }

            draw_glyph(x, y, font_unicode_glyph(characters[i], mode->char_height), mode->char_height, foreground);
            x += CHAR_WIDTH;
        }
    }

    return TRUE;
}
