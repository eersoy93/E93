/* DESCRIPTION: E93 Shell Commands Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef COMMAND_H
#define COMMAND_H

#include <stddef.h>
#include <stdint.h>

// A shell command. HELP lists the commands as "NAME: description", and
// HELP NAME shows the description, the usage and the arguments_help.
struct command
{
    char * name;            // In upper case; typed names are matched without regard to case
    char * description;     // One short sentence, without the usage
    char * usage;           // The syntax, such as "CD [path]"; more forms go on more lines ('\n')
    char * arguments_help;  // One line per argument or switch, such as "path: ...", or NULL
    void (* function)(char * arguments);  // A command of the shell itself, or NULL for the kernel's
};

// The HELP command: lists the commands, or shows how the named one is used
void commands_help(char * arguments);

// Runs the command line: a command of the shell, or one of the kernel
// through the E93_SYS_COMMAND system call
void command_execute(char * input_command);

// CALL: starts the batch file that the line names (with .BAT added to a
// name without an extension) with the arguments after it. Only a .BAT
// file is a batch file: another one is refused.
void command_call_batch(char * line);

#endif
