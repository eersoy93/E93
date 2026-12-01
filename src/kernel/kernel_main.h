/* DESCRIPTION: E93 Kernel Main Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef KERNEL_MAIN_H
#define KERNEL_MAIN_H

#include <stdint.h>

#include "multiboot.h"

// Called by kernel_entry.asm with what the boot loader gives: sets up the
// memory, the display and the devices and starts the shell in user mode
void kernel_main(uint32_t magic, struct multiboot_info * mb_info);

#endif
