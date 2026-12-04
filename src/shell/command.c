/* DESCRIPTION: E93 Shell Commands Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "command.h"

#include "../libc/io.h"
#include "../libc/pager.h"
#include "../libc/string.h"
#include "../user/e93.h"

static void exit_command(char * arguments);
static void run_command(char * arguments);
static void shell_command(char * arguments);

// The commands in alphabetical order, as HELP lists them. The shell runs
// END, EXIT, HELP, RUN and SHELL itself (function); the kernel runs the others
// (kernel/command_service.c), so a new command needs an entry there too.
static struct command commands[] = {
    {
        .name = "AUDIODEVS",
        .description = "Lists the audio devices and their drivers.",
        .usage = "AUDIODEVS [/V]",
        .arguments_help = "/V: Also shows the DMA buffer, the interrupts and the mixer volumes."
    },
    {
        .name = "AUDIOTEST",
        .description = "Plays a test sound on the audio devices.",
        .usage = "AUDIOTEST [device]",
        .arguments_help = "device: SPEAKER for the PC speaker, or SB or SB16 for the Sound Blaster.\n"
                          "Without it, AUDIOTEST tests every audio device that was found."
    },
    {
        .name = "BEEP",
        .description = "Beeps from the PC speaker.",
        .usage = "BEEP [frequency duration]",
        .arguments_help = "frequency: The pitch in Hz, from 20 to 20000; without it, 1000 Hz.\n"
                          "duration: The length in milliseconds, from 1 to 10000; without it, 100 ms."
    },
    {
        .name = "CD",
        .description = "Changes the current directory.",
        .usage = "CD [path]",
        .arguments_help = "path: The directory to go to. Without it, CD prints the current directory.\n"
                          "Each drive has its own: CD C:\\DOCS changes C:'s, CD C: prints it."
    },
    {
        .name = "CLS",
        .description = "Clears the screen.",
        .usage = "CLS"
    },
    {
        .name = "COPY",
        .description = "Copies files.",
        .usage = "COPY [/Y] <source> [destination]",
        .arguments_help = "source: The file to copy; * and ? in its name choose more files.\n"
                          "destination: A directory (the current one without it), or a new name.\n"
                          "/Y: Replaces files without asking."
    },
    {
        .name = "DEL",
        .description = "Deletes files.",
        .usage = "DEL <file>",
        .arguments_help = "file: The file to delete; * and ? in its name choose more files.\n"
                          "A directory, or *.*, deletes all files in it after asking."
    },
    {
        .name = "DELETE",
        .description = "Deletes files (same as DEL).",
        .usage = "DELETE <file>",
        .arguments_help = "file: The file to delete; * and ? in its name choose more files.\n"
                          "A directory, or *.*, deletes all files in it after asking."
    },
    {
        .name = "DIR",
        .description = "Lists a directory.",
        .usage = "DIR [path]",
        .arguments_help = "path: The directory to list. Without it, DIR lists the current directory."
    },
    {
        .name = "DRIVES",
        .description = "Lists the drives, their file systems and free space.",
        .usage = "DRIVES",
        .arguments_help = "Type a drive letter and a colon, such as C:, to make it the current drive."
    },
    {
        .name = "END",
        .description = "Leaves this shell and goes back to the shell that started it.",
        .usage = "END",
        .function = &exit_command
    },
    {
        .name = "EXIT",
        .description = "Leaves this shell (same as END).",
        .usage = "EXIT",
        .function = &exit_command
    },
    {
        .name = "HELP",
        .description = "Lists the commands or shows how a command is used.",
        .usage = "HELP [command]",
        .arguments_help = "command: The command to explain. Without it, HELP lists all commands.",
        .function = &commands_help
    },
    {
        .name = "IDEDEVS",
        .description = "Lists IDE devices.",
        .usage = "IDEDEVS [/V]",
        .arguments_help = "/V: Also shows the channel, the controller and the IDENTIFY data."
    },
    {
        .name = "ISADEVS",
        .description = "Lists ISA devices and their ports.",
        .usage = "ISADEVS"
    },
    {
        .name = "KILL",
        .description = "Ends a process (same as TASKKILL).",
        .usage = "KILL <PID>",
        .arguments_help = "PID: The number of the process, as TASKLIST shows it. The processes that it\n"
                          "started end too, in the foreground and in the background, and the shell\n"
                          "before them goes on. The first shell (PID 1 after startup) cannot be ended."
    },
    {
        .name = "MD",
        .description = "Makes a directory (short for MKDIR).",
        .usage = "MD <path>",
        .arguments_help = "path: The new directory, such as C:\\NEW, NEW or \"Long name\"."
    },
    {
        .name = "MEM",
        .description = "Shows the total, used and free memory.",
        .usage = "MEM [/V]",
        .arguments_help = "/V: Shows the BIOS memory map and where E93 is in it, as MEMMAP does."
    },
    {
        .name = "MEMMAP",
        .description = "Shows the BIOS memory map and where E93 is in it.",
        .usage = "MEMMAP"
    },
    {
        .name = "MKDIR",
        .description = "Makes a directory.",
        .usage = "MKDIR <path>",
        .arguments_help = "path: The new directory, such as C:\\NEW, NEW or \"Long name\"."
    },
    {
        .name = "MOVE",
        .description = "Moves or renames files and directories.",
        .usage = "MOVE [/Y] <source> <destination>",
        .arguments_help = "source: The file or directory to move; * and ? in its name choose files.\n"
                          "destination: A directory to move it into, or a new name.\n"
                          "Only files can be moved to another drive.\n"
                          "/Y: Replaces files without asking."
    },
    {
        .name = "NEWFILE",
        .description = "Makes a new file.",
        .usage = "NEWFILE <file> [text]",
        .arguments_help = "file: The new file; it must not exist.\n"
                          "text: A line to put in the file. Without it, the file is empty."
    },
    {
        .name = "PAGE",
        .description = "Requests a kernel allocation.",
        .usage = "PAGE"
    },
    {
        .name = "PCIDEVS",
        .description = "Lists PCI devices.",
        .usage = "PCIDEVS [/V]",
        .arguments_help = "/V: Also shows the class, registers, IRQ, BARs, windows and capabilities."
    },
    {
        .name = "PWD",
        .description = "Prints the current directory.",
        .usage = "PWD"
    },
    {
        .name = "RD",
        .description = "Removes an empty directory (short for RMDIR).",
        .usage = "RD <path>",
        .arguments_help = "path: The directory to remove; it must be empty."
    },
    {
        .name = "REBOOT",
        .description = "Restarts the computer (same as SHUTDOWN /R).",
        .usage = "REBOOT"
    },
    {
        .name = "RMDIR",
        .description = "Removes an empty directory.",
        .usage = "RMDIR <path>",
        .arguments_help = "path: The directory to remove; it must be empty."
    },
    {
        .name = "RUN",
        .description = "Runs an application in user mode.",
        .usage = "RUN [/B] <file>",
        .arguments_help = "/B: Runs it in the background: the shell goes on at once, and the application\n"
                          "gets no keys. TASKLIST shows it, and TASKKILL ends it.\n"
                          "file: The application, such as \\APPS\\E93HELLO.elf. Without an extension,\n"
                          "RUN also tries the name with .ELF. E93's applications are in \\APPS.",
        .function = &run_command
    },
    {
        .name = "SHELL",
        .description = "Starts a new shell; END or EXIT goes back to this one.",
        .usage = "SHELL",
        .function = &shell_command
    },
    {
        .name = "SHOWCPU",
        .description = "Shows the brand, model, speed and FPU of the CPU.",
        .usage = "SHOWCPU [/V]",
        .arguments_help = "/V: Also shows the CPUID details, the features, the caches and CR0."
    },
    {
        .name = "SHUTDOWN",
        .description = "Turns off or restarts the computer.",
        .usage = "SHUTDOWN [/R]",
        .arguments_help = "/R: Restarts the computer. Without it, SHUTDOWN turns it off through ACPI\n"
                          "or APM, or says when it is safe to turn it off."
    },
    {
        .name = "TASKKILL",
        .description = "Ends a process and the processes that it started.",
        .usage = "TASKKILL <PID>",
        .arguments_help = "PID: The number of the process, as TASKLIST shows it. The processes that it\n"
                          "started end too, in the foreground and in the background, and the shell\n"
                          "before them goes on. The first shell (PID 1 after startup) cannot be ended."
    },
    {
        .name = "TASKLIST",
        .description = "Lists the processes.",
        .usage = "TASKLIST",
        .arguments_help = "PID is the number of a process, PPID that of the process that started it\n"
                          "(0: the kernel). The processes run at the same time and are Running, but\n"
                          "a shell is Waiting while the application or the shell that it started\n"
                          "runs in the foreground (RUN without /B, or SHELL)."
    },
    {
        .name = "TYPE",
        .description = "Prints a text file.",
        .usage = "TYPE <file>",
        .arguments_help = "file: The text file to print. A full screen waits for a key; Q stops."
    },
    {
        .name = "VER",
        .description = "Shows the version of E93.",
        .usage = "VER [/V]",
        .arguments_help = "/V: Also shows the licenses of E93 and where their texts are on the CD."
    },
    {
        .name = "VIDMODE",
        .description = "Lists or sets the video modes.",
        .usage = "VIDMODE [number | device]",
        .arguments_help = "number: The video mode to set. Without arguments, VIDMODE lists all modes.\n"
                          "device: One device to list: VGA, SVGA, 8514, XGA, MCGA, EGA, CGA, MDA, PGC,\n"
                          "HERCULES or OLIVETTI."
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

    if (*input_command == '\0')
    {
        return;
    }

    // Command names are case-insensitive; the arguments are kept as typed
    str_to_upper(input_command);

    struct command * command = find_command(input_command);

    if (command != NULL && command->function != NULL)
    {
        command->function(arguments);
        return;
    }

    // The kernel runs the other commands, and makes the drive of "X:" the
    // current drive
    if (!e93_command(input_command, arguments))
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

// END and EXIT: as EXIT in DOS, they end a shell that SHELL started, and
// the shell that started it goes on. The first shell is not ended.
static void exit_command(char * arguments)
{
    if (*arguments != '\0')
    {
        println("END and EXIT do not take arguments.", ERROR_COLOR);
        return;
    }

    if (e93_shell_level() > 1)
    {
        e93_exit(0);
    }

    println("This is the first shell; there is no other shell to go back to.", WARNING_COLOR);
    println("Type SHUTDOWN to turn off the computer.", WARNING_COLOR);
}

// SHELL: the kernel starts a new shell, and this call returns when it has
// ended. The kernel prints why it could not be started, or which
// exception stopped it.
static void shell_command(char * arguments)
{
    if (*arguments != '\0')
    {
        println("SHELL does not take arguments.", ERROR_COLOR);
        return;
    }

    e93_shell();
}

// RUN: the kernel loads the application and runs it in user mode, and this
// call returns when it has ended, or at once with /B, when it runs in the
// background. The kernel prints why an application could not be run, or
// which exception stopped it.
static void run_command(char * arguments)
{
    if (*arguments == '\0')
    {
        println("Usage: RUN [/B] <file>", ERROR_COLOR);
        return;
    }

    int exit_code = 0;

    if (e93_run(arguments, &exit_code) == E93_RUN_OK && exit_code != 0)
    {
        char number[12] = "";
        int_to_ascii(exit_code, number);
        print("The application ended with exit code ", WARNING_COLOR);
        print(number, WARNING_COLOR);
        println(".", WARNING_COLOR);
    }
}
