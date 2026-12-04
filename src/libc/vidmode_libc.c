/* DESCRIPTION: E93 C Library Video Mode Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "vidmode_libc.h"

#include "../drivers/display.h"
#include "../drivers/screen.h"
#include "../drivers/vga.h"
#include "boolean.h"
#include "io.h"
#include "pager.h"
#include "string.h"

#include <stddef.h>
#include <stdint.h>

// The names that VIDMODE takes for the devices, in VIDEO_DEVICE_ order
static char * device_arguments[VIDEO_DEVICE_COUNT] = {"VGA", "SVGA", "8514", "XGA", "EGA", "CGA", "MDA", "PGC",
                                                         "MCGA", "HERCULES", "OLIVETTI"};

int parse_video_mode_number(char * str)
{
    int number = 0;
    int digits = 0;

    while (*str >= '0' && *str <= '9')
    {
        number = number * 10 + (*str - '0');
        str++;
        digits++;

        // No mode has a number this long
        if (digits > 3)
        {
            return -1;
        }
    }

    if (digits == 0 || (*str != '\0' && *str != ' '))
    {
        return -1;
    }

    return number;
}

// Writes the note of a mode, such as "mode 12h", "VBE 101h" or
// "interlaced", or an empty text
static void format_note(const struct video_mode * mode, char text[16])
{
    static const char hex_digits[] = "0123456789ABCDEF";

    text[0] = '\0';

    if (mode->device == VIDEO_DEVICE_VGA)
    {
        strcat(text, vga_get_mode(mode->id)->note);
    }
    else if (mode->device == VIDEO_DEVICE_SVGA)
    {
        char number[6] = {0};
        uint8_t length = 0;

        for (int shift = 12; shift >= 0; shift -= 4)
        {
            uint8_t digit = (uint8_t) ((mode->id >> shift) & 0x0F);

            if (digit != 0 || length > 0 || shift < 12)
            {
                number[length++] = hex_digits[digit];
            }
        }

        number[length++] = 'h';
        strcat(text, "VBE ");
        strcat(text, number);

        // 24 and 32 bits per pixel both have 16M colors
        if (mode->bpp == 24 || mode->bpp == 32)
        {
            strcat(text, (mode->bpp == 24) ? ", 24-bit" : ", 32-bit");
        }
    }
    else if (mode->flags & VIDEO_FLAG_TWO_PLANES)
    {
        strcat(text, "ColorPlus");
    }
    else if (mode->device == VIDEO_DEVICE_EGA || mode->device == VIDEO_DEVICE_CGA ||
             mode->device == VIDEO_DEVICE_MDA || mode->device == VIDEO_DEVICE_MCGA ||
             mode->device == VIDEO_DEVICE_OLIVETTI ||
             (mode->device == VIDEO_DEVICE_HERCULES && mode->model == VIDEO_MODEL_TEXT))
    {
        // The BIOS mode number, such as "mode 0Dh"
        char number[4] = {hex_digits[(mode->id >> 4) & 0x0F], hex_digits[mode->id & 0x0F], 'h', '\0'};

        strcat(text, "mode ");
        strcat(text, number);
    }
    else if (mode->flags & VIDEO_FLAG_INTERLACED)
    {
        strcat(text, "interlaced");
    }
}

// Writes "5: VGA 640x480, 16 colors (mode 12h)", without the device name
// when it is not wanted. Needs 64 bytes.
static void format_mode(uint16_t number, const struct video_mode * mode, boolean with_device, char text[64])
{
    char part[16] = "";

    text[0] = '\0';
    int_to_ascii(number, part);
    strcat(text, part);
    strcat(text, ": ");

    if (with_device)
    {
        strcat(text, display_get_device(mode->device)->name);
        strcat(text, " ");
    }

    video_format_resolution(mode, part);
    strcat(text, part);
    strcat(text, ", ");
    video_format_colors(mode, part);
    strcat(text, part);
    format_note(mode, part);

    if (part[0] != '\0')
    {
        strcat(text, " (");
        strcat(text, part);
        strcat(text, ")");
    }
}

// Lists the modes of a device after a line about it; FALSE once Q stops
// the pager
static boolean list_device(uint8_t device_number)
{
    const struct display_device * device = display_get_device(device_number);
    const struct video_mode_list * modes = display_get_modes();

    pager_print(device->name, INPUT_COLOR);
    pager_print(": ", INPUT_COLOR);

    if (!device->found)
    {
        return pager_println(device->summary[0] != '\0' ? (char *) device->summary : "not found", WARNING_COLOR);
    }

    if (!pager_println((char *) device->summary, OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (device->details[0] != '\0')
    {
        pager_print("  ", OUTPUT_COLOR);

        if (!pager_println((char *) device->details, OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    for (uint16_t i = 0; i < modes->count; i++)
    {
        if (modes->modes[i].device != device_number)
        {
            continue;
        }

        char text[64];

        format_mode(i, &modes->modes[i], FALSE, text);
        pager_print((i < 10) ? "   " : "  ", OUTPUT_COLOR);
        pager_print(text, OUTPUT_COLOR);

        if (i == screen_get_mode())
        {
            pager_print(" (current)", VARIABLE_COLOR);
        }

        if (!pager_print_char('\n', OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static void print_usage_error(char * message, char * argument)
{
    print(message, ERROR_COLOR);
    println(argument, INPUT_COLOR);
    println("Usage: VIDMODE [number | device], VIDMODE lists the modes.", ERROR_COLOR);
}

void video_mode_command(char * arguments)
{
    if (screen_get_mode() < 0)
    {
        println("The video mode cannot be changed without a supported video card.", ERROR_COLOR);
        return;
    }

    // The argument without the spaces after it
    uint16_t length = strlen(arguments);

    while (length > 0 && arguments[length - 1] == ' ')
    {
        length--;
        arguments[length] = '\0';
    }

    if (*arguments == '\0')
    {
        pager_start();

        // Only the devices that were found; VIDMODE with a device name
        // says that one was not found
        for (uint8_t device = 0; device < VIDEO_DEVICE_COUNT; device++)
        {
            if (!display_get_device(device)->found)
            {
                continue;
            }

            if (!list_device(device))
            {
                return;
            }
        }

        return;
    }

    // A device name, in any case; errors show the argument as typed
    char name[12] = "";

    if (length < sizeof(name))
    {
        strcat(name, arguments);
        str_to_upper(name);
    }

    for (uint8_t device = 0; device < VIDEO_DEVICE_COUNT; device++)
    {
        if (strcmp(name, device_arguments[device]) == 0 ||
            (device == VIDEO_DEVICE_8514 && strcmp(name, "8514/A") == 0))
        {
            pager_start();
            list_device(device);
            return;
        }
    }

    int number = parse_video_mode_number(arguments);
    const struct video_mode * mode = display_find_mode(number);

    if (mode == NULL)
    {
        print_usage_error("Unknown video mode: ", arguments);
        return;
    }

    char text[64];

    if (!screen_set_mode((uint16_t) number))
    {
        format_mode((uint16_t) screen_get_mode(), display_find_mode(screen_get_mode()), TRUE, text);
        print("The BIOS could not set video mode ", ERROR_COLOR);
        print(arguments, INPUT_COLOR);
        println(".", ERROR_COLOR);
        print("Video mode set: ", OUTPUT_COLOR);
        println(text, VARIABLE_COLOR);
        return;
    }

    format_mode((uint16_t) number, mode, TRUE, text);
    print("Video mode set: ", OUTPUT_COLOR);
    println(text, VARIABLE_COLOR);
}
