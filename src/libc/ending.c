/* DESCRIPTION: E93 C Library Ending Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "ending.h"

#include <stddef.h>

#include "../cpu/halt.h"
#include "../drivers/power.h"
#include "../kernel/command_service.h"
#include "io.h"
#include "switches.h"

// The bit of /R from switches_parse()
#define SHUTDOWN_SWITCH_R 0x01

void reboot_command(void)
{
    println("Restarting the computer...", WARNING_COLOR);
    power_reboot();
}

void shutdown_command(char * arguments)
{
    uint32_t switches = 0;
    char * unknown = switches_parse(arguments, "R", &switches);

    if (unknown != NULL)
    {
        command_argument_error("SHUTDOWN", unknown);
        return;
    }

    if (switches & SHUTDOWN_SWITCH_R)
    {
        reboot_command();
    }

    println("Turning off the computer...", WARNING_COLOR);

    // ACPI first, as computers that have both may not turn off through APM
    power_off_acpi();
    power_off_apm();

    println("It is now safe to turn off your computer.", HALT_COLOR);
    halt();
}
