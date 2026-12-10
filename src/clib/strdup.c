/* DESCRIPTION: E93 Standard C Library String Copy Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stdlib.h>
#include <string.h>

// Apart from string.c, so that only the programs that use strdup() get
// the heap of malloc()
char * strdup(const char * text)
{
    size_t size = strlen(text) + 1;
    char * copy = (char *) malloc(size);

    if (copy != NULL)
    {
        memcpy(copy, text, size);
    }

    return copy;
}
