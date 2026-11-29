/* DESCRIPTION: E93 C Library Command Switches Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "switches.h"

#include <stddef.h>

// Returns the index of the letter in allowed, without regard to case, or -1
static int switch_index(char * allowed, char letter)
{
    if (letter >= 'a' && letter <= 'z')
    {
        letter = (char) (letter - 'a' + 'A');
    }

    for (int i = 0; allowed[i] != '\0' && i < 32; i++)
    {
        if (allowed[i] == letter)
        {
            return i;
        }
    }

    return -1;
}

char * switches_parse(char * arguments, char * allowed, uint32_t * given)
{
    char * cursor = arguments;

    *given = 0;

    while (*cursor != '\0')
    {
        if (*cursor == ' ')
        {
            cursor++;
            continue;
        }

        // An argument goes on until the next space
        char * argument = cursor;

        while (*cursor != '\0' && *cursor != ' ')
        {
            cursor++;
        }

        int index = -1;

        if (cursor - argument == 2 && argument[0] == '/')
        {
            index = switch_index(allowed, argument[1]);
        }

        if (index < 0)
        {
            *cursor = '\0';
            return argument;
        }

        *given |= (uint32_t) 1 << index;
    }

    return NULL;
}
