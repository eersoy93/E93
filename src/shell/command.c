/* DESCRIPTION: E93 Shell Commands Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "command.h"

#include "../libc/ending.h"
#include "../libc/file_libc.h"
#include "../libc/io.h"
#include "../libc/ide_libc.h"
#include "../libc/pci_libc.h"
#include "../libc/sound.h"
#include "../libc/string.h"
#include "../libc/vga_libc.h"
#include "shell_main.h"
#include "paging.h"

struct command commands[] = {
    {0, "BEEP", "Beeps from PC speaker.", &beep, NULL},
    {1, "CD", "Changes the current directory: CD [path]", NULL, &change_directory},
    {2, "CLS", "Clears the screen.", &cls, NULL},
    {3, "DIR", "Lists a CD-ROM directory: DIR [path]", NULL, &list_directory},
    {4, "END", "Halts the CPU.", &end, NULL},
    {5, "HELP", "Shows this help message.", &commands_help, NULL},
    {6, "IDEDEVS", "Lists IDE devices.", &list_ide_devices, NULL},
    {7, "PAGE", "Requests a kernel allocation.", &allocate_page, NULL},
    {8, "PCIDEVS", "Lists PCI devices.", &list_pci_devices, NULL},
    {9, "PWD", "Prints the current directory.", &print_working_directory, NULL},
    {10, "TYPE", "Prints a CD-ROM text file: TYPE <file>", NULL, &print_file},
    {11, "VGAMODE", "Lists or sets the VGA modes: VGAMODE [number]", NULL, &vga_mode_command}
};

void command_execute(char * input_command)
{
    while (*input_command == ' ')
    {
        input_command++;
    }

    // Split the input into the command name and its arguments
    char * arguments = input_command;

    while (*arguments != '\0' && *arguments != ' ')
    {
        arguments++;
    }

    if (*arguments == ' ')
    {
        *arguments = '\0';
        arguments++;

        while (*arguments == ' ')
        {
            arguments++;
        }
    }

    // Command names are case-insensitive; the arguments are kept as typed
    str_to_upper(input_command);

    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
    {
        if (strcmp(commands[i].command_name, input_command) == 0)
        {
            if (commands[i].command_arguments_function != NULL)
            {
                commands[i].command_arguments_function(arguments);
            }
            else if (*arguments != '\0')
            {
                print(commands[i].command_name, INPUT_COLOR);
                println(" does not take arguments.", ERROR_COLOR);
            }
            else
            {
                commands[i].command_function();
            }
            return;
        }
    }

    if (strcmp(input_command, "") != 0)
    {
        print("Unrecognized command: ", ERROR_COLOR);
        print(input_command, INPUT_COLOR);
        print("\n", INPUT_COLOR);
    }
}

void commands_help(void)
{
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
    {
        print(commands[i].command_name, INPUT_COLOR);
        print(": ", INPUT_COLOR);
        print(commands[i].command_help, OUTPUT_COLOR);
        print("\n", OUTPUT_COLOR);
    }
}
