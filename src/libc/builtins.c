/* DESCRIPTION: E93 C Library Compiler Support Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// GCC may call memcpy, memmove, memset and memcmp for copies and
// initializations of large structures, even with -ffreestanding, so the
// kernel has them. The rest of E93 uses its own functions. The host tests
// do not link this file: they have the host C library.

#include <stddef.h>
#include <stdint.h>

// GCC could make the loops below into calls of the functions themselves
#define NO_LOOP_CALLS __attribute__((optimize("no-tree-loop-distribute-patterns")))

void * memcpy(void * destination, const void * source, size_t count);
void * memmove(void * destination, const void * source, size_t count);
void * memset(void * destination, int value, size_t count);
int memcmp(const void * first, const void * second, size_t count);

NO_LOOP_CALLS void * memcpy(void * destination, const void * source, size_t count)
{
    uint8_t * to = (uint8_t *) destination;
    const uint8_t * from = (const uint8_t *) source;

    for (size_t i = 0; i < count; i++)
    {
        to[i] = from[i];
    }

    return destination;
}

NO_LOOP_CALLS void * memmove(void * destination, const void * source, size_t count)
{
    uint8_t * to = (uint8_t *) destination;
    const uint8_t * from = (const uint8_t *) source;

    if (to < from)
    {
        for (size_t i = 0; i < count; i++)
        {
            to[i] = from[i];
        }
    }
    else
    {
        for (size_t i = count; i > 0; i--)
        {
            to[i - 1] = from[i - 1];
        }
    }

    return destination;
}

NO_LOOP_CALLS void * memset(void * destination, int value, size_t count)
{
    uint8_t * to = (uint8_t *) destination;

    for (size_t i = 0; i < count; i++)
    {
        to[i] = (uint8_t) value;
    }

    return destination;
}

NO_LOOP_CALLS int memcmp(const void * first, const void * second, size_t count)
{
    const uint8_t * a = (const uint8_t *) first;
    const uint8_t * b = (const uint8_t *) second;

    for (size_t i = 0; i < count; i++)
    {
        if (a[i] != b[i])
        {
            return (a[i] < b[i]) ? -1 : 1;
        }
    }

    return 0;
}
