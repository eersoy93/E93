/* DESCRIPTION: E93 Kernel Command Service Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef COMMAND_SERVICE_H
#define COMMAND_SERVICE_H

#include <stddef.h>
#include <stdint.h>

// The shell runs in user mode and cannot reach the hardware, so the
// commands that use it run in the kernel: the shell asks for one with the
// E93_SYS_COMMAND system call (user/syscalls.h), and command_service_run()
// runs it. The shell has the names, descriptions and usage of the commands
// for HELP (shell/command.c); this table has what they do.

// Runs the command (its name in upper case) with its arguments, or makes
// the drive of "X:" the current drive. Returns 0 if there is no such
// command, or 1 when it was run (it printed its own errors then).
uint8_t command_service_run(char * name, char * arguments);

// Prints that the command does not take the argument, and how to see the
// arguments it takes: "Unknown argument: <argument>", "Type HELP <name>
// for its usage." Use it with switches_parse() (libc/switches.h).
void command_argument_error(char * command_name, char * argument);

#endif
