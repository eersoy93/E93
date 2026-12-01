/* DESCRIPTION: E93 System Calls Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SYSCALL_H
#define SYSCALL_H

#include "../cpu/registers.h"

// Does the system call (user/syscalls.h) of the running user-mode program,
// whose registers are saved, and writes its result into them
void syscall_handler(registers_struct_type * registers);

#endif
