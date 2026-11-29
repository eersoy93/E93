/* DESCRIPTION: E93 CD-ROM Volume Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "cd_volume.h"

#include <stddef.h>

#include "../drivers/block.h"
#include "../drivers/cdrom.h"
#include "cd_cache.h"
#include "fs_bytes.h"
#include "iso9660.h"
#include "iso9660_vfs.h"
#include "udf.h"
#include "vfs.h"

uint8_t cd_mount(void)
{
    uint8_t result = ISO9660_ERROR_NO_VOLUME;

    udf_unmount();
    iso9660_unmount();

    for (uint8_t drive = 0; drive < CDROM_DRIVE_SLOTS; drive++)
    {
        if (!cdrom_is_present(drive))
        {
            continue;
        }

        cd_cache_reset();

        uint8_t udf_result = udf_mount(drive);

        result = iso9660_mount_drive(drive);

        if (udf_result == VFS_OK || result == ISO9660_OK)
        {
            return ISO9660_OK;
        }
    }

    return result;
}

// The CD-ROM drive as a block device, for the volume table
static uint8_t cdrom_block_read(struct block_device * device, uint64_t lba, uint32_t count, void * buffer)
{
    return (cdrom_read_sectors((uint8_t) device->driver_index, (uint32_t) lba, (uint8_t) count, buffer) == 0)
               ? BLOCK_OK
               : BLOCK_ERROR_IO;
}

static const struct block_operations cdrom_block_operations = {
    .read = cdrom_block_read,
    .write = NULL,
    .check_medium = NULL,
};

char cd_volume_add(void)
{
    uint8_t udf = udf_is_mounted();

    if (!udf && !iso9660_is_mounted())
    {
        return 0;
    }

    struct block_device device;
    char label[VFS_LABEL_SIZE];
    uint8_t drive = udf ? udf_get_drive() : iso9660_get_drive();

    fs_fill(&device, 0, sizeof(device));
    device.kind = BLOCK_KIND_CDROM;
    device.flags = BLOCK_FLAG_READ_ONLY | BLOCK_FLAG_REMOVABLE;
    device.sector_size = CDROM_SECTOR_SIZE;
    device.sector_count = udf ? udf_get_blocks() : iso9660_get_blocks();
    device.max_transfer = 255;
    device.driver_index = drive;
    device.operations = &cdrom_block_operations;
    fs_copy(device.name, "IDE 0", 6);
    device.name[4] = (char) ('0' + drive);

    uint8_t number = block_register(&device);

    if (number == BLOCK_NO_DEVICE)
    {
        return 0;
    }

    if (udf)
    {
        udf_get_label(label, sizeof(label));
    }
    else
    {
        // Cut at a character boundary
        char full[65];
        uint32_t length = 0;

        iso9660_get_label(full, sizeof(full));

        while (full[length] != '\0' && length < VFS_LABEL_SIZE - 1)
        {
            length++;
        }

        while (length > 0 && ((uint8_t) full[length] & 0xC0) == 0x80)
        {
            length--;
        }

        fs_copy(label, full, length);
        label[length] = '\0';
    }

    struct vfs_volume * volume = vfs_add_volume(number, udf ? VFS_FS_UDF : VFS_FS_ISO9660,
                                                udf ? &udf_vfs_operations : &iso9660_vfs_operations,
                                                VFS_READ_ONLY_DEVICE | VFS_READ_ONLY_FILE_SYSTEM, label);

    return (volume != NULL) ? volume->letter : 0;
}
