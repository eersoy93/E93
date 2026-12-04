/* DESCRIPTION: E93 Kernel Command Service Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "command_service.h"

#include <stddef.h>

#include "../libc/audio_libc.h"
#include "../libc/boolean.h"
#include "../libc/cpu_libc.h"
#include "../libc/ending.h"
#include "../libc/file_libc.h"
#include "../libc/file_ops_libc.h"
#include "../libc/io.h"
#include "../libc/ide_libc.h"
#include "../libc/isa_libc.h"
#include "../libc/mem_libc.h"
#include "../libc/pci_libc.h"
#include "../libc/process_libc.h"
#include "../libc/serial_libc.h"
#include "../libc/sound.h"
#include "../libc/string.h"
#include "../libc/vidmode_libc.h"
#include "paging.h"
#include "version.h"

// A command that the kernel runs: function if it takes no arguments, or
// arguments_function if it does
struct command_service
{
    char * name;
    void (* function)(void);
    void (* arguments_function)(char * arguments);
};

// In the order of the shell's table (shell/command.c), which also has the
// commands that the shell runs itself (END, EXIT, HELP, RUN and SHELL). The host tests check
// that the two tables have the same commands.
static const struct command_service services[] = {
    { "AUDIODEVS", NULL, &audio_devices_command },
    { "AUDIOTEST", NULL, &audio_test_command },
    { "BEEP", NULL, &beep_command },
    { "CD", NULL, &change_directory },
    { "CLS", &cls, NULL },
    { "COPY", NULL, &copy_command },
    { "DEL", NULL, &delete_command },
    { "DELETE", NULL, &delete_command_long },
    { "DIR", NULL, &list_directory },
    { "DRIVES", &list_drives, NULL },
    { "IDEDEVS", NULL, &list_ide_devices },
    { "ISADEVS", &list_isa_devices, NULL },
    { "KILL", NULL, &kill_command },
    { "MD", NULL, &make_directory_short },
    { "MEM", NULL, &memory_command },
    { "MEMMAP", &memory_map_command, NULL },
    { "MKDIR", NULL, &make_directory },
    { "MOVE", NULL, &move_command },
    { "NEWFILE", NULL, &new_file_command },
    { "PAGE", &allocate_page, NULL },
    { "PCIDEVS", NULL, &list_pci_devices },
    { "PWD", &print_working_directory, NULL },
    { "RD", NULL, &remove_directory_short },
    { "REBOOT", &reboot_command, NULL },
    { "RMDIR", NULL, &remove_directory },
    { "SERDEVS", &list_serial_devices, NULL },
    { "SHOWCPU", NULL, &show_cpu },
    { "SHUTDOWN", NULL, &shutdown_command },
    { "TASKKILL", NULL, &task_kill_command },
    { "TASKLIST", &task_list_command, NULL },
    { "TYPE", NULL, &print_file },
    { "VER", NULL, &version_command },
    { "VIDMODE", NULL, &video_mode_command }
};

#define SERVICE_COUNT (sizeof(services) / sizeof(services[0]))

void command_argument_error(char * command_name, char * argument)
{
    print("Unknown argument: ", ERROR_COLOR);
    println(argument, INPUT_COLOR);
    print("Type HELP ", ERROR_COLOR);
    print(command_name, ERROR_COLOR);
    println(" for its usage.", ERROR_COLOR);
}

uint8_t command_service_run(char * name, char * arguments)
{
    // A drive letter and a colon make that drive the current drive
    if (name[0] >= 'A' && name[0] <= 'Z' && name[1] == ':' && name[2] == '\0')
    {
        if (*arguments != '\0')
        {
            print(name, INPUT_COLOR);
            println(" does not take arguments.", ERROR_COLOR);
        }
        else
        {
            change_drive(name[0]);
        }

        return TRUE;
    }

    for (size_t i = 0; i < SERVICE_COUNT; i++)
    {
        if (strcmp(services[i].name, name) != 0)
        {
            continue;
        }

        if (services[i].arguments_function != NULL)
        {
            services[i].arguments_function(arguments);
        }
        else if (*arguments != '\0')
        {
            print(services[i].name, INPUT_COLOR);
            println(" does not take arguments.", ERROR_COLOR);
        }
        else
        {
            services[i].function();
        }

        return TRUE;
    }

    return FALSE;
}
