/* DESCRIPTION: E93 IDE Block Devices Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "ide_block.h"

#include <stddef.h>

#include "../cpu/gdt.h"
#include "block.h"
#include "ide.h"

// The 32-bit LBA of ide_ata_access() reaches this many sectors (2 TB)
#define IDE_MAX_SECTORS 0xFFFFFFFFULL

// The error codes of ide_ata_access(): 1 device fault, 2 the device set
// ERR, 3 no data request, IDE_ERROR_TIMEOUT
static uint8_t block_result(uint8_t error)
{
    switch (error)
    {
        case 0:
            return BLOCK_OK;
        case IDE_ERROR_TIMEOUT:
            return BLOCK_ERROR_TIMEOUT;
        default:
            return BLOCK_ERROR_IO;
    }
}

static uint8_t ide_block_read(struct block_device * device, uint64_t lba, uint32_t count, void * buffer)
{
    if (device->sector_size != 512)
    {
        return BLOCK_ERROR_UNSUPPORTED;
    }

    // The kernel's data segment is flat, so the address is the offset
    return block_result(ide_ata_access(ATA_READ, (uint8_t) device->driver_index, (uint32_t) lba, (uint8_t) count,
                                       KERNEL_DATA_SELECTOR, (uint32_t) buffer));
}

static uint8_t ide_block_write(struct block_device * device, uint64_t lba, uint32_t count, const void * buffer)
{
    if (device->sector_size != 512)
    {
        return BLOCK_ERROR_UNSUPPORTED;
    }

    return block_result(ide_ata_access(ATA_WRITE, (uint8_t) device->driver_index, (uint32_t) lba, (uint8_t) count,
                                       KERNEL_DATA_SELECTOR, (uint32_t) buffer));
}

static const struct block_operations ide_block_operations = {
    .read = ide_block_read,
    .write = ide_block_write,
    .check_medium = NULL,
};

void ide_block_register(void)
{
    for (uint8_t slot = 0; slot < IDE_DEVICE_SLOTS; slot++)
    {
        struct ide_device * ide = &IDEDevices[slot];

        if (ide->Reserved != 1 || ide->Type != IDE_ATA)
        {
            continue;
        }

        struct block_device device = { 0 };
        uint64_t sectors = ide->identity.sectors;

        device.kind = ide->identity.compact_flash ? BLOCK_KIND_COMPACT_FLASH : BLOCK_KIND_DISK;
        device.flags = ide->identity.removable ? BLOCK_FLAG_REMOVABLE : 0;
        device.sector_size = ide->identity.logical_sector_size ? ide->identity.logical_sector_size : 512;
        device.sector_count = (sectors > IDE_MAX_SECTORS) ? IDE_MAX_SECTORS : sectors;
        device.max_transfer = 255;
        device.driver_index = slot;
        device.operations = &ide_block_operations;
        device.name[0] = 'I';
        device.name[1] = 'D';
        device.name[2] = 'E';
        device.name[3] = ' ';
        device.name[4] = (char) ('0' + slot);
        device.name[5] = '\0';

        block_register(&device);
    }
}
