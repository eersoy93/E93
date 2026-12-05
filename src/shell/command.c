/* DESCRIPTION: E93 Shell Commands Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "command.h"

#include "batch.h"
#include "../libc/io.h"
#include "../libc/pager.h"
#include "../libc/string.h"
#include "../user/e93.h"

static void exit_command(char * arguments);
static void run_command(char * arguments);
static void shell_command(char * arguments);

// The commands in alphabetical order, as HELP lists them. The shell runs
// END, EXIT, HELP, RUN, SHELL and the commands of the batch files (CALL,
// ECHO, GOTO, IF, PAUSE, REM, SET and SHIFT, in batch.c) itself
// (function); the kernel runs the others (kernel/command_service.c), so a
// new command needs an entry there too.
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
        .name = "CALL",
        .description = "Runs a batch file and comes back to this one.",
        .usage = "CALL <batch file> [arguments]",
        .arguments_help = "batch file: The .BAT file to run, with or without .BAT (a file with another\n"
                          "extension is not a batch file and is not run). When it ends, the\n"
                          "batch file of the CALL goes on with its next line. At most 4 run at once.\n"
                          "arguments: What %1 to %9 are in it; %0 is its name.",
        .function = &call_command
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
        .name = "ECHO",
        .description = "Prints a line, or shows the lines of the batch files or not.",
        .usage = "ECHO [ON | OFF | text]\nECHO.",
        .arguments_help = "ON, OFF: Whether batch files show their lines with > before they run them.\n"
                          "An @ before a line does not show it either. ON again after a batch file.\n"
                          "text: The line to print. Without arguments, ECHO says if it is on or off.\n"
                          "ECHO. prints an empty line.",
        .function = &echo_command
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
        .name = "GOTO",
        .description = "Goes on at a label of the batch file.",
        .usage = "GOTO <label>",
        .arguments_help = "label: The name of a line \":label\" of the batch file; the case is not\n"
                          "looked at. Without such a line, the batch file ends.",
        .function = &goto_command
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
        .name = "IF",
        .description = "Runs a command if a condition holds.",
        .usage = "IF [NOT] EXIST <file> <command>\nIF [NOT] ERRORLEVEL <n> <command>\n"
                 "IF [NOT] <text1>==<text2> <command>",
        .arguments_help = "EXIST: The file or directory is there.\n"
                          "ERRORLEVEL: The last application ended with exit code n or more (an\n"
                          "exit code below 0 is more than any n).\n"
                          "text1==text2: The texts are the same, also in case, as \"%1\"==\"\".\n"
                          "NOT: Runs the command if the condition does not hold.\n"
                          "IF works only in a batch file.",
        .function = &if_command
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
        .name = "PAUSE",
        .description = "Waits for a key.",
        .usage = "PAUSE",
        .arguments_help = "Ctrl+C asks whether to stop the batch files.",
        .function = &pause_command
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
        .name = "REM",
        .description = "Starts a comment in a batch file.",
        .usage = "REM [comment]",
        .function = &rem_command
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
        .usage = "RUN [/B] <file> [arguments]",
        .arguments_help = "/B: Runs it in the background: the shell goes on at once, and the application\n"
                          "gets no keys. TASKLIST shows it, and TASKKILL ends it.\n"
                          "file: The application, such as \\APPS\\E93HELLO.elf. Without an extension,\n"
                          "RUN also tries the name with .ELF. E93's applications are in \\APPS.\n"
                          "A path with blanks goes in double quotes.\n"
                          "arguments: The text that the application gets, such as the file of E93EDIT.\n"
                          "A batch file (.BAT) runs as when its name is typed, with its arguments; it\n"
                          "cannot run in the background. A name typed as a command runs NAME.ELF or\n"
                          "NAME.BAT too.",
        .function = &run_command
    },
    {
        .name = "SERDEVS",
        .description = "Lists the serial ports, with the serial console and the serial mouse.",
        .usage = "SERDEVS"
    },
    {
        .name = "SET",
        .description = "Sets, shows or lists the variables of this shell.",
        .usage = "SET [name[=value]]",
        .arguments_help = "name: The variable to show; with =value, to set it, and with = alone, to\n"
                          "remove it. Batch files use it as %name%. Without arguments, SET lists all.\n"
                          "Each shell has its own; one that SHELL starts begins without any.",
        .function = &set_command
    },
    {
        .name = "SHELL",
        .description = "Starts a new shell; END or EXIT goes back to this one.",
        .usage = "SHELL",
        .function = &shell_command
    },
    {
        .name = "SHIFT",
        .description = "Moves the arguments of the batch file down by one.",
        .usage = "SHIFT",
        .arguments_help = "%1 becomes %0, %2 becomes %1, and so on; %9 gets the next argument.\n"
                          "SHIFT works only in a batch file.",
        .function = &shift_command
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

// The name of the command as it was typed, for the path of a program
static char typed_name[INPUT_BUFFER_SIZE];

// The path of a program with its extension
static char program_path[INPUT_BUFFER_SIZE];

// Whether the last name of the path has a '.', as in "HELLO.ELF"
static boolean has_extension(const char * path)
{
    boolean found = FALSE;

    for (uint32_t i = 0; path[i] != '\0'; i++)
    {
        if (path[i] == '.')
        {
            found = TRUE;
        }
        else if (path[i] == '\\' || path[i] == '/' || path[i] == ':')
        {
            found = FALSE;
        }
    }

    return found;
}

// Whether the path ends with ".BAT", in any case
static boolean is_batch_path(const char * path)
{
    uint32_t length = 0;

    while (path[length] != '\0')
    {
        length++;
    }

    if (length < 4 || path[length - 4] != '.')
    {
        return FALSE;
    }

    for (uint32_t i = 0; i < 3; i++)
    {
        char character = path[length - 3 + i];

        if (character >= 'a' && character <= 'z')
        {
            character = (char) (character - 'a' + 'A');
        }

        if (character != "BAT"[i])
        {
            return FALSE;
        }
    }

    return TRUE;
}

// Runs the application (RUN without /B, or its name) and keeps its exit
// code for IF ERRORLEVEL; one that could not be run, or was stopped,
// gives 1
static void run_application(char * arguments)
{
    int exit_code = 0;
    int result = e93_run(arguments, &exit_code);

    if (result != E93_RUN_OK)
    {
        batch_set_exit_code(1);
        return;
    }

    batch_set_exit_code(exit_code);

    if (exit_code != 0)
    {
        char number[12] = "";
        int_to_ascii(exit_code, number);
        print("The application ended with exit code ", WARNING_COLOR);
        print(number, WARNING_COLOR);
        println(".", WARNING_COLOR);
    }
}

// Writes the path with the extension to program_path; FALSE if it is too long
static boolean path_with_extension(const char * path, const char * extension)
{
    uint32_t length = 0;

    while (path[length] != '\0')
    {
        if (length >= sizeof(program_path) - 5)
        {
            return FALSE;
        }

        program_path[length] = path[length];
        length++;
    }

    for (uint32_t i = 0; i <= 4; i++)
    {
        program_path[length + i] = extension[i];
    }

    return TRUE;
}

// The line of RUN for an application typed by its name: the path and its
// arguments
static char run_line[INPUT_BUFFER_SIZE];

// Runs the application of the path (which has no blanks) with the
// arguments, as RUN does
static void run_with_arguments(char * path, char * arguments)
{
    uint32_t length = 0;

    for (uint32_t i = 0; path[i] != '\0' && length < sizeof(run_line) - 1; i++)
    {
        run_line[length++] = path[i];
    }

    if (*arguments != '\0' && length < sizeof(run_line) - 1)
    {
        run_line[length++] = ' ';
    }

    for (uint32_t i = 0; arguments[i] != '\0' && length < sizeof(run_line) - 1; i++)
    {
        run_line[length++] = arguments[i];
    }

    if ((uint32_t) strlen(path) + 1 + strlen(arguments) >= sizeof(run_line))
    {
        println("The command line is too long.", ERROR_COLOR);
        batch_set_exit_code(1);
        return;
    }

    run_line[length] = '\0';
    run_application(run_line);
}

// A name that is no command: NAME.BAT is a batch file, another file with
// an extension is run as an application, and a name without one runs
// NAME.ELF or else NAME.BAT, each with the arguments. Returns FALSE if
// there is no such file.
static boolean run_by_name(char * name, char * arguments)
{
    if (has_extension(name))
    {
        if (!batch_file_exists(name))
        {
            return FALSE;
        }

        if (is_batch_path(name))
        {
            batch_start(name, arguments);
        }
        else
        {
            run_with_arguments(name, arguments);
        }

        return TRUE;
    }

    if (path_with_extension(name, ".ELF") && batch_file_exists(program_path))
    {
        run_with_arguments(program_path, arguments);
        return TRUE;
    }

    if (path_with_extension(name, ".BAT") && batch_file_exists(program_path))
    {
        batch_start(program_path, arguments);
        return TRUE;
    }

    return FALSE;
}

void command_call_batch(char * line)
{
    char * arguments = line;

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

    const char * path = line;

    if (!has_extension(line))
    {
        if (!path_with_extension(line, ".BAT"))
        {
            println("The command line is too long.", ERROR_COLOR);
            return;
        }

        path = program_path;
    }
    else if (!is_batch_path(line))
    {
        print("Not a batch file (.BAT): ", ERROR_COLOR);
        println(line, INPUT_COLOR);
        return;
    }

    if (!batch_file_exists(path))
    {
        print("The batch file was not found: ", ERROR_COLOR);
        println((char *) path, INPUT_COLOR);
        return;
    }

    batch_start(path, arguments);
}

// Whether the line starts with "ECHO." in any case
static boolean is_echo_dot(const char * text)
{
    for (uint32_t i = 0; i < 5; i++)
    {
        char character = text[i];

        if (character >= 'a' && character <= 'z')
        {
            character = (char) (character - 'a' + 'A');
        }

        if (character != "ECHO."[i])
        {
            return FALSE;
        }
    }

    return TRUE;
}

void command_execute(char * input_command)
{
    while (*input_command == ' ')
    {
        input_command++;
    }

    // "ECHO." has no blank after the name
    if (is_echo_dot(input_command))
    {
        echo_dot_command(input_command + 5);
        return;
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

    // Command names are case-insensitive; the arguments are kept as typed,
    // and so is the name for the path of a program
    uint32_t length = 0;

    while (input_command[length] != '\0')
    {
        typed_name[length] = input_command[length];
        length++;
    }

    typed_name[length] = '\0';
    str_to_upper(input_command);

    struct command * command = find_command(input_command);

    if (command != NULL && command->function != NULL)
    {
        command->function(arguments);
        return;
    }

    // The kernel runs the other commands, and makes the drive of "X:" the
    // current drive (1); then the name may be a program or a batch file.
    // A name too long for the kernel's commands is E93_SYS_ERROR.
    if (e93_command(input_command, arguments) != 1 && !run_by_name(typed_name, arguments))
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
// which exception stopped it. A batch file runs in this shell.
static void run_command(char * arguments)
{
    if (*arguments == '\0')
    {
        println("Usage: RUN [/B] <file> [arguments]", ERROR_COLOR);
        return;
    }

    // The switch /B, and the path after it, in quotes or up to a blank
    char * text = arguments;
    boolean background = FALSE;

    if (text[0] == '/' && (text[1] == 'B' || text[1] == 'b') && (text[2] == ' ' || text[2] == '\0'))
    {
        background = TRUE;
        text += 2;

        while (*text == ' ')
        {
            text++;
        }
    }

    char * path = text;
    char * end = text;

    if (*path == '"')
    {
        path++;
        end = path;

        while (*end != '\0' && *end != '"')
        {
            end++;
        }
    }
    else
    {
        while (*end != '\0' && *end != ' ')
        {
            end++;
        }
    }

    char saved = *end;
    *end = '\0';

    if (is_batch_path(path))
    {
        if (background)
        {
            println("Batch files cannot run in the background.", ERROR_COLOR);
            return;
        }

        char * rest = (saved == '\0') ? end : end + 1;

        while (*rest == ' ')
        {
            rest++;
        }

        batch_start(path, rest);
        return;
    }

    *end = saved;

    if (background)
    {
        int exit_code = 0;
        e93_run(arguments, &exit_code);
        return;
    }

    run_application(arguments);
}
