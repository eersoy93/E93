/* DESCRIPTION: E93 Boot Modules Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef BOOT_MODULE_H
#define BOOT_MODULE_H

#include "multiboot.h"

// The modules that the boot loader loaded with the kernel are found by
// their names: the last name of the module's string (after its last '/'
// or '\'), in any case. GRUB 2 gives the text after the file name of the
// module command as the string, QEMU's -initrd the path of the file.

// Returns the first module of the name that is not empty, or NULL
const struct multiboot_module * boot_module_find(const struct multiboot_info * info, const char * name);

#endif
