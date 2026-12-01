/* DESCRIPTION: E93 Hello, World! Application Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// An application of E93, which runs in user mode: RUN \APPS\E93HELLO.elf

#include "../../user/e93.h"

int main(void)
{
    e93_print("Hello, World!\n", OUTPUT_COLOR);
    return 0;
}
