/* DESCRIPTION: E93 C Library Ending Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ENDING_H
#define ENDING_H

// SHUTDOWN [/R]: turns the computer off through ACPI or APM, or halts the
// CPU and says that it can be turned off; /R restarts it instead
void shutdown_command(char * arguments);

// REBOOT: restarts the computer (SHUTDOWN /R)
void reboot_command(void);

#endif
