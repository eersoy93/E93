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
    void (* function)(void);                      // For commands without arguments
    void (* arguments_function)(char * arguments);  // For commands with arguments
};

// The HELP command: lists the commands, or shows how the named one is used
void commands_help(char * arguments);

// Prints that the command does not take the argument, and how to see the
// arguments it takes: "Unknown argument: <argument>", "Type HELP <name>
// for its usage." Use it with switches_parse() (libc/switches.h).
void command_argument_error(char * command_name, char * argument);

void command_execute(char * input_command);

#endif
