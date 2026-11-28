/* DESCRIPTION: E93 CPU Halting Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "halt.h"

void halt(void)
{
    // An NMI can wake the CPU from hlt even with interrupts disabled,
    // so keep halting in a loop.
    while (1)
    {
        asm volatile("cli");
        asm volatile("hlt");
    }
}
