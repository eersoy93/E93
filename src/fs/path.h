/* DESCRIPTION: E93 File Path Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PATH_H
#define PATH_H

#include <stdint.h>

// Size of a path buffer, with the terminating NUL: a path with a name of
// 255 characters (765 bytes of UTF-8) and its directories fits
#define PATH_SIZE  1024

// Result codes
#define PATH_OK             0
#define PATH_ERROR_TOO_LONG 1

// Builds the absolute path of path, which is relative to the absolute
// directory current unless it starts with a separator. Both '/' and '\\'
// separate names in path and current; the result has only '/', and no
// ".", ".." or empty components and no trailing '/', such as "/" or
// "/BOOT/GRUB".
// ".." in the root directory stays in the root directory.
// Returns PATH_ERROR_TOO_LONG if the result does not fit in result_size bytes.
uint8_t path_resolve(const char * current, const char * path, char * result, uint32_t result_size);

#endif
