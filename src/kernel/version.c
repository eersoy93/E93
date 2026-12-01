/* DESCRIPTION: E93 Version Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "version.h"

#include "git_hash.h"
#include "../libc/io.h"
#include "../libc/pager.h"
#include "../libc/switches.h"
#include "command_service.h"

#include <stdint.h>

// The bit of /V from switches_parse()
#define VERSION_SWITCH_V 0x01

// What VER /V shows about the licenses; README.md has the details. The
// license texts are in /docs on the CD and on E93.img.
static char * license_lines[] = {
    "Licenses:",
    "  E93's own code: MIT License (/docs/license.txt)",
    "  GRUB 2 on the CD and on E93.img: GNU GPLv3 (/docs/gplv3.txt)",
    "  /etc/pci.ids: 3-clause BSD License (/docs/bsd3.txt)",
    "  Modern DOS fonts (text modes): CC0 1.0 (/docs/cc0.txt)",
    "  Unscii fonts (graphics modes): Public domain"
};

#define LICENSE_LINE_COUNT (sizeof(license_lines) / sizeof(license_lines[0]))

void version_command(char * arguments)
{
    uint32_t switches = 0;
    char * unknown = switches_parse(arguments, "V", &switches);

    if (unknown != NULL)
    {
        command_argument_error("VER", unknown);
        return;
    }

    pager_start();
    pager_println(E93_NAME " version " E93_VERSION, OUTPUT_COLOR);
    pager_print("Git hash: ", OUTPUT_COLOR);
    pager_println(E93_GIT_HASH, OUTPUT_COLOR);

    if ((switches & VERSION_SWITCH_V) == 0)
    {
        return;
    }

    for (uint32_t i = 0; i < LICENSE_LINE_COUNT; i++)
    {
        if (!pager_println(license_lines[i], OUTPUT_COLOR))
        {
            return;
        }
    }
}
