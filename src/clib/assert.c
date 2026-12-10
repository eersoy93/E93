/* DESCRIPTION: E93 Standard C Library Assertion Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

void clib_assert_fail(const char * expression, const char * file, int line, const char * function)
{
    fprintf(stderr, "Assertion failed: %s, %s, line %d, %s()\n", expression, file, line, function);
    abort();
}
