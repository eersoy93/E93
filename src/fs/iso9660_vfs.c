/* DESCRIPTION: E93 ISO 9660 Volume Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "iso9660_vfs.h"

#include <stddef.h>

#include "../drivers/block.h"
#include "../drivers/cdrom.h"
#include "fs_bytes.h"
#include "fs_name.h"
#include "iso9660.h"
#include "vfs.h"

static iso9660_dir_entry_t iso_entry;

static uint8_t vfs_result(uint8_t result)
{
    switch (result)
    {
        case ISO9660_OK:
            return VFS_OK;
        case ISO9660_END:
            return VFS_END;
        case ISO9660_ERROR_NOT_FOUND:
            return VFS_ERROR_NOT_FOUND;
        case ISO9660_ERROR_NOT_DIRECTORY:
            return VFS_ERROR_NOT_DIRECTORY;
        case ISO9660_ERROR_READ:
            return VFS_ERROR_IO;
        case ISO9660_ERROR_CORRUPT:
            return VFS_ERROR_CORRUPT;
        case ISO9660_ERROR_UNSUPPORTED:
            return VFS_ERROR_UNSUPPORTED;
        default:
            return VFS_ERROR_NO_FILE_SYSTEM;
    }
}

static void to_file(const struct vfs_node * node, iso9660_file_t * file)
{
    file->extent = node->first;
    file->size = (uint32_t) node->size;
    file->flags = node->is_directory ? ISO9660_FILE_FLAG_DIRECTORY : 0;
}

static void to_node(const iso9660_file_t * file, struct vfs_node * node)
{
    fs_fill(node, 0, sizeof(struct vfs_node));
    node->is_directory = (file->flags & ISO9660_FILE_FLAG_DIRECTORY) != 0;
    node->first = file->extent;
    node->size = file->size;
    node->valid_size = file->size;

    if (file->flags & ISO9660_FILE_FLAG_MULTI_EXTENT)
    {
        node->flags |= VFS_NODE_MULTI_EXTENT;
    }
}

static uint8_t iso_root(struct vfs_volume * volume, struct vfs_node * root)
{
    iso9660_file_t file;
    uint8_t result = iso9660_get_root(&file);

    (void) volume;

    if (result != ISO9660_OK)
    {
        return vfs_result(result);
    }

    to_node(&file, root);
    root->flags |= VFS_NODE_ROOT;
    return VFS_OK;
}

static uint8_t iso_read_directory(struct vfs_volume * volume, struct vfs_node * directory, uint32_t * position,
                                  struct vfs_dir_entry * entry)
{
    iso9660_file_t file;

    (void) volume;

    if (!directory->is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    to_file(directory, &file);

    uint8_t result = iso9660_read_directory(&file, position, &iso_entry);

    if (result != ISO9660_OK)
    {
        return vfs_result(result);
    }

    fs_fill(entry, 0, sizeof(struct vfs_dir_entry));

    uint32_t length = 0;

    // The names of ISO 9660 are ASCII ("d-characters"); other bytes are
    // shown as Latin-1
    for (uint32_t i = 0; iso_entry.name[i] != '\0'; i++)
    {
        fs_utf8_append(entry->name, VFS_NAME_SIZE, &length, (uint8_t) iso_entry.name[i]);
    }

    to_node(&iso_entry.file, &entry->node);
    entry->attributes = iso_entry.is_directory ? VFS_ATTRIBUTE_DIRECTORY : 0;

    // Recorded by the 1900-based year; a zero date means none
    if (iso_entry.recorded.month != 0)
    {
        entry->modified.year = (uint16_t) (1900 + iso_entry.recorded.years_since_1900);
        entry->modified.month = iso_entry.recorded.month;
        entry->modified.day = iso_entry.recorded.day;
        entry->modified.hour = iso_entry.recorded.hour;
        entry->modified.minute = iso_entry.recorded.minute;
        entry->modified.second = iso_entry.recorded.second;
    }

    return VFS_OK;
}

static uint8_t iso_lookup(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                          uint32_t length, struct vfs_dir_entry * entry)
{
    uint32_t position = 0;
    uint8_t result = 0;

    while ((result = iso_read_directory(volume, directory, &position, entry)) == VFS_OK)
    {
        uint32_t entry_length = 0;

        while (entry->name[entry_length] != '\0')
        {
            entry_length++;
        }

        if (fs_names_equal(name, length, entry->name, entry_length))
        {
            return VFS_OK;
        }
    }

    return (result == VFS_END) ? VFS_ERROR_NOT_FOUND : result;
}

static uint8_t iso_read(struct vfs_volume * volume, struct vfs_node * node, uint64_t offset, void * buffer,
                        uint32_t size, uint32_t * done)
{
    iso9660_file_t file;

    (void) volume;
    *done = 0;

    if (node->is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    // Files split into several extents are not supported yet
    if (node->flags & VFS_NODE_MULTI_EXTENT)
    {
        return VFS_ERROR_UNSUPPORTED;
    }

    if (offset >= node->size)
    {
        return VFS_OK;
    }

    to_file(node, &file);
    return vfs_result(iso9660_read(&file, (uint32_t) offset, buffer, size, done));
}

static uint8_t iso_space(struct vfs_volume * volume, uint64_t * total, uint64_t * free)
{
    (void) volume;

    *total = (uint64_t) iso9660_get_blocks() * CDROM_SECTOR_SIZE;
    *free = 0;
    return VFS_OK;
}

static const struct vfs_operations iso_operations = {
    .root = iso_root,
    .read_directory = iso_read_directory,
    .lookup = iso_lookup,
    .read = iso_read,
    .make_directory = NULL,
    .remove_directory = NULL,
    .space = iso_space,
};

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

char iso9660_vfs_add(void)
{
    if (!iso9660_is_mounted())
    {
        return 0;
    }

    struct block_device device;
    char label[VFS_LABEL_SIZE];
    uint8_t drive = iso9660_get_drive();

    fs_fill(&device, 0, sizeof(device));
    device.kind = BLOCK_KIND_CDROM;
    device.flags = BLOCK_FLAG_READ_ONLY | BLOCK_FLAG_REMOVABLE;
    device.sector_size = CDROM_SECTOR_SIZE;
    device.sector_count = iso9660_get_blocks();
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

    iso9660_get_label(label, sizeof(label));

    struct vfs_volume * volume = vfs_add_volume(number, VFS_FS_ISO9660, &iso_operations,
                                                VFS_READ_ONLY_DEVICE | VFS_READ_ONLY_FILE_SYSTEM, label);

    return (volume != NULL) ? volume->letter : 0;
}
