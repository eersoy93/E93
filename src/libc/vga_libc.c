/* DESCRIPTION: E93 C Library VGA Mode Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "vga_libc.h"

#include "../drivers/screen.h"
#include "../drivers/vga.h"
#include "io.h"
#include "string.h"

#include <stddef.h>
#include <stdint.h>

int parse_vga_mode_number(char * str)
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

    if (number >= vga_get_mode_count())
    {
        return -1;
    }

    return number;
}

// Prints a mode as "VGA 5: 640x480x4 (mode 12h)"
static void print_vga_mode(uint8_t index, char attribute)
{
    const struct vga_mode * mode = vga_get_mode(index);
    char index_str[12] = "";

    int_to_ascii(index, index_str);

    print("VGA ", attribute);
    print(index_str, attribute);
    print(": ", attribute);
    print(mode->name, attribute);

    if (mode->note[0] != '\0')
    {
        print(" (", attribute);
        print(mode->note, attribute);
        print(")", attribute);
    }
}

void vga_mode_command(char * arguments)
{
    if (*arguments == '\0')
    {
        for (uint8_t i = 0; i < vga_get_mode_count(); i++)
        {
            print_vga_mode(i, OUTPUT_COLOR);

            if (i == screen_get_mode())
            {
                print(" [current]", VARIABLE_COLOR);
            }

            print("\n", OUTPUT_COLOR);
        }

        return;
    }

    int mode = parse_vga_mode_number(arguments);

    if (mode < 0)
    {
        print("Unknown VGA mode: ", ERROR_COLOR);
        println(arguments, INPUT_COLOR);
        println("Usage: VGAMODE [number], VGAMODE lists the modes.", ERROR_COLOR);
        return;
    }

    if (screen_get_mode() < 0)
    {
        println("The VGA mode cannot be changed without a VGA card.", ERROR_COLOR);
        return;
    }

    screen_set_mode((uint8_t) mode);

    print("VGA mode set: ", OUTPUT_COLOR);
    print_vga_mode((uint8_t) mode, VARIABLE_COLOR);
    print("\n", OUTPUT_COLOR);
}
