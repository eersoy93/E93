/* DESCRIPTION: E93 CD-ROM Sector Cache Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "cd_cache.h"

#include <stddef.h>

#include "../drivers/cdrom.h"

// Sectors read ahead with one ATAPI command
#define WINDOW_SECTORS  8

// Two windows, so that reading the entries of the files of a directory does
// not throw away the directory's own sectors
#define WINDOWS         2

struct window
{
    uint8_t drive;
    uint32_t lba;
    uint32_t count;     // 0: empty
    uint8_t data[WINDOW_SECTORS * CDROM_SECTOR_SIZE];
};

static struct window windows[WINDOWS];
static uint32_t last_used = 0;

void cd_cache_reset(void)
{
    for (uint32_t i = 0; i < WINDOWS; i++)
    {
        windows[i].count = 0;
    }
}

const uint8_t * cd_cache_get(uint8_t drive, uint32_t lba, uint32_t end_lba)
{
    for (uint32_t i = 0; i < WINDOWS; i++)
    {
        struct window * window = &windows[i];

        if (window->count != 0 && window->drive == drive && lba >= window->lba && lba - window->lba < window->count)
        {
            last_used = i;
            return window->data + (lba - window->lba) * CDROM_SECTOR_SIZE;
        }
    }

    // The window that was not used last is replaced
    last_used = (last_used + 1) % WINDOWS;

    struct window * window = &windows[last_used];
    uint32_t count = 1;

    if (end_lba > lba)
    {
        count = end_lba - lba;

        if (count > WINDOW_SECTORS)
        {
            count = WINDOW_SECTORS;
        }
    }

    window->count = 0;

    if (cdrom_read_sectors(drive, lba, (uint8_t) count, window->data) != 0)
    {
        return NULL;
    }

    window->drive = drive;
    window->lba = lba;
    window->count = count;

    return window->data;
}
