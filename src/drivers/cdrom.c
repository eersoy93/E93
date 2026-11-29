/* DESCRIPTION: E93 CD-ROM Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "cdrom.h"

#include "../cpu/gdt.h"
#include "ide.h"

uint8_t cdrom_is_present(uint8_t drive)
{
    if (drive >= CDROM_DRIVE_SLOTS)
    {
        return 0;
    }

    return IDEDevices[drive].Reserved == 1 && IDEDevices[drive].Type == IDE_ATAPI;
}

uint8_t cdrom_read_sectors(uint8_t drive, uint32_t lba, uint8_t count, void * buffer)
{
    if (!cdrom_is_present(drive) || count == 0)
    {
        return 1;
    }

    // The kernel uses a flat data segment, so the buffer address is its offset
    return ide_atapi_read(drive, lba, count, KERNEL_DATA_SELECTOR, (uint32_t) buffer);
}

uint8_t cdrom_get_last_block(uint8_t drive, uint32_t * last_block)
{
    uint8_t data[8] = { 0 };

    if (!cdrom_is_present(drive))
    {
        return 1;
    }

    uint8_t result = ide_atapi_read_capacity(drive, KERNEL_DATA_SELECTOR, (uint32_t) data);

    if (result == 0)
    {
        // The answer is big-endian: the last block, then the block size
        *last_block = ((uint32_t) data[0] << 24) | ((uint32_t) data[1] << 16) | ((uint32_t) data[2] << 8) | data[3];
    }

    return result;
}
