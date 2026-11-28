/* DESCRIPTION: E93 Driver Utility Definitions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2024 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef DRVUTILS_H
#define DRVUTILS_H

#include <stdint.h>

#include "../libc/boolean.h"
#include "../libc/function.h"

#define low16(address) (uint16_t)((address) & 0xFFFF)
#define high16(address) (uint16_t)(((address) >> 16) & 0xFFFF)

// String and memory helpers are implemented in the C library.
#include "../libc/memory.h"
#include "../libc/string.h"

#endif
