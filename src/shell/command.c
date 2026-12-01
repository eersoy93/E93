/* DESCRIPTION: E93 Shell Commands Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "command.h"

#include "../libc/audio_libc.h"
#include "../libc/cpu_libc.h"
#include "../libc/ending.h"
#include "../libc/file_libc.h"
#include "../libc/file_ops_libc.h"
#include "../libc/io.h"
#include "../libc/ide_libc.h"
#include "../libc/isa_libc.h"
#include "../libc/mem_libc.h"
#include "../libc/pager.h"
#include "../libc/pci_libc.h"
#include "../libc/sound.h"
#include "../libc/string.h"
#include "../libc/vidmode_libc.h"
#include "shell_main.h"
#include "paging.h"
#include "version.h"

// The commands in alphabetical order, as HELP lists them. To add a
// command, add an entry here; give it function if it takes no arguments,
// or arguments_function if it does.
static struct command commands[] = {
    {
        .name = "AUDIODEVS",
        .description = "Lists the audio devices and their drivers.",
        .usage = "AUDIODEVS [/V]",
        .arguments_help = "/V: Also shows the DMA buffer, the interrupts and the mixer volumes.",
        .arguments_function = &audio_devices_command
    },
    {
        .name = "AUDIOTEST",
        .description = "Plays a test sound on the audio devices.",
        .usage = "AUDIOTEST [device]",
        .arguments_help = "device: SPEAKER for the PC speaker, or SB or SB16 for the Sound Blaster.\n"
                          "Without it, AUDIOTEST tests every audio device that was found.",
        .arguments_function = &audio_test_command
    },
    {
        .name = "BEEP",
        .description = "Beeps from the PC speaker.",
        .usage = "BEEP [frequency duration]",
        .arguments_help = "frequency: The pitch in Hz, from 20 to 20000; without it, 1000 Hz.\n"
                          "duration: The length in milliseconds, from 1 to 10000; without it, 100 ms.",
        .arguments_function = &beep_command
    },
    {
        .name = "CD",
        .description = "Changes the current directory.",
        .usage = "CD [path]",
        .arguments_help = "path: The directory to go to. Without it, CD prints the current directory.\n"
                          "Each drive has its own: CD C:\\DOCS changes C:'s, CD C: prints it.",
        .arguments_function = &change_directory
    },
    {
        .name = "CLS",
        .description = "Clears the screen.",
        .usage = "CLS",
        .function = &cls
    },
    {
        .name = "COPY",
        .description = "Copies files.",
        .usage = "COPY [/Y] <source> [destination]",
        .arguments_help = "source: The file to copy; * and ? in its name choose more files.\n"
                          "destination: A directory (the current one without it), or a new name.\n"
                          "/Y: Replaces files without asking.",
        .arguments_function = &copy_command
    },
    {
        .name = "DEL",
        .description = "Deletes files.",
        .usage = "DEL <file>",
        .arguments_help = "file: The file to delete; * and ? in its name choose more files.\n"
                          "A directory, or *.*, deletes all files in it after asking.",
        .arguments_function = &delete_command
    },
    {
        .name = "DELETE",
        .description = "Deletes files (same as DEL).",
        .usage = "DELETE <file>",
        .arguments_help = "file: The file to delete; * and ? in its name choose more files.\n"
                          "A directory, or *.*, deletes all files in it after asking.",
        .arguments_function = &delete_command_long
    },
    {
        .name = "DIR",
        .description = "Lists a directory.",
        .usage = "DIR [path]",
        .arguments_help = "path: The directory to list. Without it, DIR lists the current directory.",
        .arguments_function = &list_directory
    },
    {
        .name = "DRIVES",
        .description = "Lists the drives, their file systems and free space.",
        .usage = "DRIVES",
        .arguments_help = "Type a drive letter and a colon, such as C:, to make it the current drive.",
        .function = &list_drives
    },
    {
        .name = "END",
        .description = "Halts the CPU.",
        .usage = "END",
        .function = &end
    },
    {
        .name = "HELP",
        .description = "Lists the commands or shows how a command is used.",
        .usage = "HELP [command]",
        .arguments_help = "command: The command to explain. Without it, HELP lists all commands.",
        .arguments_function = &commands_help
    },
    {
        .name = "IDEDEVS",
        .description = "Lists IDE devices.",
        .usage = "IDEDEVS [/V]",
        .arguments_help = "/V: Also shows the channel, the controller and the IDENTIFY data.",
        .arguments_function = &list_ide_devices
    },
    {
        .name = "ISADEVS",
        .description = "Lists ISA devices and their ports.",
        .usage = "ISADEVS",
        .function = &list_isa_devices
    },
    {
        .name = "MD",
        .description = "Makes a directory (short for MKDIR).",
        .usage = "MD <path>",
        .arguments_help = "path: The new directory, such as C:\\NEW, NEW or \"Long name\".",
        .arguments_function = &make_directory_short
    },
    {
        .name = "MEM",
        .description = "Shows the total, used and free memory.",
        .usage = "MEM [/V]",
        .arguments_help = "/V: Shows the BIOS memory map and where E93 is in it, as MEMMAP does.",
        .arguments_function = &memory_command
    },
    {
        .name = "MEMMAP",
        .description = "Shows the BIOS memory map and where E93 is in it.",
        .usage = "MEMMAP",
        .function = &memory_map_command
    },
    {
        .name = "MKDIR",
        .description = "Makes a directory.",
        .usage = "MKDIR <path>",
        .arguments_help = "path: The new directory, such as C:\\NEW, NEW or \"Long name\".",
        .arguments_function = &make_directory
    },
    {
        .name = "MOVE",
        .description = "Moves or renames files and directories.",
        .usage = "MOVE [/Y] <source> <destination>",
        .arguments_help = "source: The file or directory to move; * and ? in its name choose files.\n"
                          "destination: A directory to move it into, or a new name.\n"
                          "Only files can be moved to another drive.\n"
                          "/Y: Replaces files without asking.",
        .arguments_function = &move_command
    },
    {
        .name = "NEWFILE",
        .description = "Makes a new file.",
        .usage = "NEWFILE <file> [text]",
        .arguments_help = "file: The new file; it must not exist.\n"
                          "text: A line to put in the file. Without it, the file is empty.",
        .arguments_function = &new_file_command
    },
    {
        .name = "PAGE",
        .description = "Requests a kernel allocation.",
        .usage = "PAGE",
        .function = &allocate_page
    },
    {
        .name = "PCIDEVS",
        .description = "Lists PCI devices.",
        .usage = "PCIDEVS [/V]",
        .arguments_help = "/V: Also shows the class, registers, IRQ, BARs, windows and capabilities.",
        .arguments_function = &list_pci_devices
    },
    {
        .name = "PWD",
        .description = "Prints the current directory.",
        .usage = "PWD",
        .function = &print_working_directory
    },
    {
        .name = "RD",
        .description = "Removes an empty directory (short for RMDIR).",
        .usage = "RD <path>",
        .arguments_help = "path: The directory to remove; it must be empty.",
        .arguments_function = &remove_directory_short
    },
    {
        .name = "RMDIR",
        .description = "Removes an empty directory.",
        .usage = "RMDIR <path>",
        .arguments_help = "path: The directory to remove; it must be empty.",
        .arguments_function = &remove_directory
    },
    {
        .name = "SHOWCPU",
        .description = "Shows the brand, model, speed and FPU of the CPU.",
        .usage = "SHOWCPU [/V]",
        .arguments_help = "/V: Also shows the CPUID details, the features, the caches and CR0.",
        .arguments_function = &show_cpu
    },
    {
        .name = "TYPE",
        .description = "Prints a text file.",
        .usage = "TYPE <file>",
        .arguments_help = "file: The text file to print. A full screen waits for a key; Q stops.",
        .arguments_function = &print_file
    },
    {
        .name = "VER",
        .description = "Shows the version of E93.",
        .usage = "VER [/V]",
        .arguments_help = "/V: Also shows the licenses of E93 and where their texts are on the CD.",
        .arguments_function = &version_command
    },
    {
        .name = "VIDMODE",
        .description = "Lists or sets the video modes.",
        .usage = "VIDMODE [number | device]",
        .arguments_help = "number: The video mode to set. Without arguments, VIDMODE lists all modes.\n"
                          "device: VGA, SVGA, 8514 or XGA lists the modes of that device only.",
        .arguments_function = &video_mode_command
    }
};

#define COMMAND_COUNT (sizeof(commands) / sizeof(commands[0]))

// Returns the command with the name (in upper case), or NULL
static struct command * find_command(char * name)
{
    for (size_t i = 0; i < COMMAND_COUNT; i++)
    {
        if (strcmp(commands[i].name, name) == 0)
        {
            return &commands[i];
        }
    }

    return NULL;
}

void command_argument_error(char * command_name, char * argument)
{
    print("Unknown argument: ", ERROR_COLOR);
    println(argument, INPUT_COLOR);
    print("Type HELP ", ERROR_COLOR);
    print(command_name, ERROR_COLOR);
    println(" for its usage.", ERROR_COLOR);
}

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

    // A drive letter and a colon make that drive the current drive
    if (((input_command[0] >= 'A' && input_command[0] <= 'Z')) && input_command[1] == ':' &&
        input_command[2] == '\0')
    {
        if (*arguments != '\0')
        {
            print(input_command, INPUT_COLOR);
            println(" does not take arguments.", ERROR_COLOR);
            return;
        }

        change_drive(input_command[0]);
        return;
    }

    struct command * command = find_command(input_command);

    if (command != NULL)
    {
        if (command->arguments_function != NULL)
        {
            command->arguments_function(arguments);
        }
        else if (*arguments != '\0')
        {
            print(command->name, INPUT_COLOR);
            println(" does not take arguments.", ERROR_COLOR);
        }
        else
        {
            command->function();
        }
        return;
    }

    if (strcmp(input_command, "") != 0)
    {
        print("Unrecognized command: ", ERROR_COLOR);
        print(input_command, INPUT_COLOR);
        print("\n", INPUT_COLOR);
    }
}

// Prints the lines of text, first_prefix before the first one and
// next_prefix before the others
static void print_help_lines(char * text, char * first_prefix, char * next_prefix, char attribute)
{
    pager_print(first_prefix, OUTPUT_COLOR);

    for (int i = 0; text[i] != '\0'; i++)
    {
        pager_print_char(text[i], attribute);

        if (text[i] == '\n')
        {
            pager_print(next_prefix, OUTPUT_COLOR);
        }
    }

    pager_print_char('\n', attribute);
}

void commands_help(char * arguments)
{
    pager_start();

    if (*arguments == '\0')
    {
        for (size_t i = 0; i < COMMAND_COUNT; i++)
        {
            pager_print(commands[i].name, INPUT_COLOR);
            pager_print(": ", INPUT_COLOR);

            if (!pager_println(commands[i].description, OUTPUT_COLOR))
            {
                return;
            }
        }
        return;
    }

    // The command name, without the spaces after it and in upper case
    uint16_t length = strlen(arguments);

    while (length > 0 && arguments[length - 1] == ' ')
    {
        length--;
        arguments[length] = '\0';
    }

    str_to_upper(arguments);

    struct command * command = find_command(arguments);

    if (command == NULL)
    {
        print("Unknown command: ", ERROR_COLOR);
        println(arguments, INPUT_COLOR);
        println("Type HELP to list the commands.", ERROR_COLOR);
        return;
    }

    pager_print(command->name, INPUT_COLOR);
    pager_print(": ", INPUT_COLOR);
    pager_println(command->description, OUTPUT_COLOR);
    print_help_lines(command->usage, "Usage: ", "       ", INPUT_COLOR);

    if (command->arguments_help != NULL)
    {
        print_help_lines(command->arguments_help, "  ", "  ", OUTPUT_COLOR);
    }
}
