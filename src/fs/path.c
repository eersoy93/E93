/* DESCRIPTION: E93 File Path Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "path.h"

// '/' and '\\' both separate the names of a path
static uint8_t is_separator(char character)
{
    return character == '/' || character == '\\';
}

// Adds the components of path to the absolute path in result, whose length
// is *length. "." is skipped and ".." removes the last component.
static uint8_t add_components(const char * path, char * result, uint32_t * length, uint32_t result_size)
{
    while (1)
    {
        while (is_separator(*path))
        {
            path++;
        }

        if (*path == '\0')
        {
            return PATH_OK;
        }

        uint32_t component_length = 0;
        while (path[component_length] != '\0' && !is_separator(path[component_length]))
        {
            component_length++;
        }

        if (component_length == 1 && path[0] == '.')
        {
            // The same directory
        }
        else if (component_length == 2 && path[0] == '.' && path[1] == '.')
        {
            // Go back to the slash before the last component, and drop that
            // slash too unless it is the one of the root directory
            while (*length > 1 && result[*length - 1] != '/')
            {
                (*length)--;
            }
            if (*length > 1)
            {
                (*length)--;
            }
        }
        else
        {
            uint32_t separator = (*length > 1) ? 1 : 0;

            if (*length + separator + component_length >= result_size)
            {
                return PATH_ERROR_TOO_LONG;
            }

            if (separator)
            {
                result[(*length)++] = '/';
            }

            for (uint32_t i = 0; i < component_length; i++)
            {
                result[(*length)++] = path[i];
            }
        }

        result[*length] = '\0';
        path += component_length;
    }
}

uint8_t path_resolve(const char * current, const char * path, char * result, uint32_t result_size)
{
    if (result_size < 2)
    {
        return PATH_ERROR_TOO_LONG;
    }

    uint32_t length = 1;
    result[0] = '/';
    result[1] = '\0';

    if (!is_separator(path[0]))
    {
        uint8_t status = add_components(current, result, &length, result_size);

        if (status != PATH_OK)
        {
            return status;
        }
    }

    return add_components(path, result, &length, result_size);
}
