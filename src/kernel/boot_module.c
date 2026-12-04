/* DESCRIPTION: E93 Boot Modules Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "boot_module.h"

#include <stddef.h>
#include <stdint.h>

#include "../libc/boolean.h"

static char upper_case(char letter)
{
    return (letter >= 'a' && letter <= 'z') ? (char) (letter - 'a' + 'A') : letter;
}

// Whether the last name of the path is the name, in any case
static boolean has_name(const char * path, const char * name)
{
    const char * last = path;

    for (uint32_t i = 0; path[i] != '\0'; i++)
    {
        if (path[i] == '/' || path[i] == '\\')
        {
            last = path + i + 1;
        }
    }

    uint32_t i = 0;

    while (last[i] != '\0' && upper_case(last[i]) == upper_case(name[i]))
    {
        i++;
    }

    return last[i] == '\0' && name[i] == '\0';
}

const struct multiboot_module * boot_module_find(const struct multiboot_info * info, const char * name)
{
    if (!(info->flags & MULTIBOOT_HAS_MODULES))
    {
        return NULL;
    }

    const struct multiboot_module * modules = (const struct multiboot_module *) (uintptr_t) info->modules_address;

    for (uint32_t i = 0; i < info->modules_count; i++)
    {
        const struct multiboot_module * module = &modules[i];

        if (module->string != 0 && module->end > module->start &&
            has_name((const char *) (uintptr_t) module->string, name))
        {
            return module;
        }
    }

    return NULL;
}
