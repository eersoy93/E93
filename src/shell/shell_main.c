/* DESCRIPTION: E93 Shell Main Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2024 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "shell_main.h"

#include "command.h"
#include "mb_header.h"
#include "mb_info.h"
#include "../cpu/halt.h"
#include "../libc/boolean.h"
#include "../libc/init.h"
#include "../libc/io.h"
#include "../libc/memory.h"
#include "../libc/string.h"

void shell_main(uint32_t magic, struct multiboot_info * mb_info)
{
    cls();

    uint32_t win_mode = 0;

    if (magic != MULTIBOOT_VALID)
    {
        println("Invalid magic number!", ERROR_COLOR);

        halt();
    }

    if (!(mb_info->flags & (1 << 2)))
    {
        println("Multiboot command line is not available!", ERROR_COLOR);

        halt();
    }

    char * cmdline = (char *)(mb_info->cmdline);
    char * win_mode_parameter = "win_mode=";
    char * win_mode_str = strstr(cmdline, win_mode_parameter);

    if (win_mode_str != NULL)
    {
        win_mode_str += strlen(win_mode_parameter);
        win_mode = atoi(win_mode_str);
    }
    else
    {
        println("Mode parameter not found in command line!", ERROR_COLOR);

        halt();
    }

    if (win_mode == 0)
    {
        println("Executing the shell...", OUTPUT_COLOR);

        init();

        println("Welcome to E93!", OUTPUT_COLOR);
        println("Type HELP for help.", OUTPUT_COLOR);

        while(TRUE)
        {
            show_prompt();
            char * str = input();
            command_execute(str);
        }
    }
    else
    {
        println("Executing the Windows mode...", OUTPUT_COLOR);

        init();

        println("Windows mode has not implemented yet!", ERROR_COLOR);

        halt();
    }
}

void show_prompt(void)
{
    print(">", PROMPT_COLOR);
}
