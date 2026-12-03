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
#include "../libc/string.h"
#include "../user/e93.h"

static void show_prompt(void)
{
    print(">", PROMPT_COLOR);
}

int main(void)
{
    int level = e93_shell_level();

    if (level > 1)
    {
        // A shell that SHELL started
        char number[12] = "";
        char previous[12] = "";
        int_to_ascii(level, number);
        int_to_ascii(level - 1, previous);
        print("\nThis is shell ", OUTPUT_COLOR);
        print(number, OUTPUT_COLOR);
        print(". Type END or EXIT to go back to shell ", OUTPUT_COLOR);
        print(previous, OUTPUT_COLOR);
        println(".", OUTPUT_COLOR);
    }
    else
    {
        println("\nWelcome to E93!", OUTPUT_COLOR);
        println("Type HELP for help.", OUTPUT_COLOR);
    }

    while (TRUE)
    {
        show_prompt();
        command_execute(input());
    }
}
