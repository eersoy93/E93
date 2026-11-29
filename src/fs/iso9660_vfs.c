/* DESCRIPTION: E93 ISO 9660 File System Operations Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "iso9660_vfs.h"

#include <stddef.h>

#include "../drivers/cdrom.h"
#include "fs_bytes.h"
#include "iso9660.h"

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

static void to_entry(struct vfs_dir_entry * entry)
{
    fs_fill(entry, 0, sizeof(struct vfs_dir_entry));

    uint32_t i = 0;

    while (iso_entry.name[i] != '\0' && i + 1 < VFS_NAME_SIZE)
    {
        entry->name[i] = iso_entry.name[i];
        i++;
    }

    to_node(&iso_entry.file, &entry->node);
    entry->attributes = iso_entry.is_directory ? VFS_ATTRIBUTE_DIRECTORY : 0;
    entry->is_link = iso_entry.is_link;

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

    to_entry(entry);
    return VFS_OK;
}

static uint8_t iso_lookup(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                          uint32_t length, struct vfs_dir_entry * entry)
{
    iso9660_file_t file;

    (void) volume;
    to_file(directory, &file);

    uint8_t result = iso9660_lookup(&file, name, length, &iso_entry);

    if (result != ISO9660_OK)
    {
        return vfs_result(result);
    }

    to_entry(entry);
    return VFS_OK;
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

const struct vfs_operations iso9660_vfs_operations = {
    .root = iso_root,
    .read_directory = iso_read_directory,
    .lookup = iso_lookup,
    .read = iso_read,
    .make_directory = NULL,
    .remove_directory = NULL,
    .space = iso_space,
};
