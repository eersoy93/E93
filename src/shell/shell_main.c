/* DESCRIPTION: E93 Shell Main Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The shell is a program in user mode (ring 3), which the kernel starts
// when it has set up the devices (kernel/app_loader.c). It reads the
// command lines and asks the kernel to run them, with system calls.

#include "command.h"
#include "input.h"
#include "../libc/boolean.h"
#include "../libc/io.h"

static void show_prompt(void)
{
    print(">", PROMPT_COLOR);
}

int main(void)
{
    println("\nWelcome to E93!", OUTPUT_COLOR);
    println("Type HELP for help.", OUTPUT_COLOR);

    while (TRUE)
    {
        show_prompt();
        command_execute(input());
    }
}
