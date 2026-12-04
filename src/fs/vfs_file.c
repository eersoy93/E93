/* DESCRIPTION: E93 Open Files Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "vfs_file.h"

#include <stddef.h>

#include "fs_bytes.h"

// The entries that opening a file needs; they are large, so they are not
// on the stack
static struct vfs_dir_entry parent;
static struct vfs_dir_entry found;
static char name[VFS_NAME_SIZE];

// Whether two nodes have the same directory entry: the same place in the
// same directory (a root directory has none, and is told by its flag)
static uint8_t same_node(const struct vfs_node * node, const struct vfs_node * other)
{
    return (node->is_directory != 0) == (other->is_directory != 0) &&
           ((node->flags ^ other->flags) & VFS_NODE_ROOT) == 0 && node->parent_first == other->parent_first &&
           node->parent_flags == other->parent_flags && node->entry_position == other->entry_position;
}

// Whether the volume of the file is still the one that it was opened on
static uint8_t check_file(struct vfs_file * file)
{
    uint8_t result = vfs_check_volume(file->volume);

    if (result != VFS_OK)
    {
        return result;
    }

    if (file->volume->generation != file->generation || file->volume->operations == NULL)
    {
        return VFS_ERROR_MEDIA_CHANGED;
    }

    return VFS_OK;
}

static void fill_file(struct vfs_file * file, struct vfs_volume * volume, const struct vfs_dir_entry * entry,
                      uint8_t flags)
{
    fs_fill(file, 0, sizeof(struct vfs_file));
    file->volume = volume;
    file->generation = volume->generation;
    file->flags = flags;
    file->attributes = entry->attributes;
    file->node = entry->node;

    if (entry->node.is_directory)
    {
        file->flags |= VFS_FILE_DIRECTORY;
    }
}

uint8_t vfs_file_open(struct vfs_file * file, const char * path, uint8_t flags)
{
    struct vfs_volume * volume = NULL;

    if (flags & (VFS_FILE_CREATE | VFS_FILE_TRUNCATE | VFS_FILE_NEW))
    {
        flags |= VFS_FILE_WRITE;
    }

    uint8_t result = vfs_open_parent(path, &volume, &parent, name, VFS_NAME_SIZE, NULL, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    // Nothing can be written on a read-only volume, whether the file is
    // there or not
    if (flags & VFS_FILE_WRITE)
    {
        result = vfs_check_writable(volume);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    // The root directory
    if (name[0] == '\0')
    {
        if (flags & VFS_FILE_NEW)
        {
            return VFS_ERROR_EXISTS;
        }

        if (flags & VFS_FILE_WRITE)
        {
            return VFS_ERROR_IS_DIRECTORY;
        }

        fill_file(file, volume, &parent, flags);
        return VFS_OK;
    }

    struct vfs_node directory = parent.node;

    result = vfs_lookup(volume, &directory, name, &found);

    if (result == VFS_ERROR_NOT_FOUND && (flags & (VFS_FILE_CREATE | VFS_FILE_NEW)))
    {
        directory = parent.node;
        result = vfs_create_file(volume, &directory, name, &found);

        if (result == VFS_OK)
        {
            fill_file(file, volume, &found, flags);
        }

        return result;
    }

    if (result != VFS_OK)
    {
        return result;
    }

    if (flags & VFS_FILE_NEW)
    {
        return VFS_ERROR_EXISTS;
    }

    if (found.node.is_directory)
    {
        if (flags & VFS_FILE_WRITE)
        {
            return VFS_ERROR_IS_DIRECTORY;
        }

        fill_file(file, volume, &found, flags);
        return VFS_OK;
    }

    if ((flags & VFS_FILE_WRITE) && (found.attributes & VFS_ATTRIBUTE_READ_ONLY))
    {
        return VFS_ERROR_ACCESS_DENIED;
    }

    if (flags & VFS_FILE_TRUNCATE)
    {
        // Made again with the name that it had: VFS_ERROR_IN_USE if a
        // program has it open
        result = vfs_delete_file(volume, &found);

        if (result != VFS_OK)
        {
            return result;
        }

        fs_copy(name, found.name, VFS_NAME_SIZE);
        directory = parent.node;
        result = vfs_create_file(volume, &directory, name, &found);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    fill_file(file, volume, &found, flags);
    return VFS_OK;
}

uint8_t vfs_file_read(struct vfs_file * file, void * buffer, uint32_t size, uint32_t * done)
{
    uint8_t * to = (uint8_t *) buffer;

    *done = 0;

    if (file->flags & VFS_FILE_DIRECTORY)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    uint8_t result = check_file(file);

    if (result != VFS_OK)
    {
        return result;
    }

    if (file->position >= file->node.size)
    {
        return VFS_OK;
    }

    if (size > file->node.size - file->position)
    {
        size = (uint32_t) (file->node.size - file->position);
    }

    while (*done < size)
    {
        uint32_t part = 0;

        result = file->volume->operations->read(file->volume, &file->node, file->position, to + *done,
                                                size - *done, &part);

        if (result == VFS_OK && part == 0)
        {
            // The file ends before its size
            result = VFS_ERROR_CORRUPT;
        }

        if (result != VFS_OK)
        {
            return result;
        }

        *done += part;
        file->position += part;
    }

    return VFS_OK;
}

uint8_t vfs_file_write(struct vfs_file * file, const void * buffer, uint32_t size, uint32_t * done)
{
    *done = 0;

    if (file->flags & VFS_FILE_DIRECTORY)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    uint8_t result = check_file(file);

    if (result == VFS_OK)
    {
        result = vfs_check_writable(file->volume);
    }

    if (result != VFS_OK || size == 0)
    {
        return result;
    }

    uint64_t before = file->node.size;

    result = file->volume->operations->write(file->volume, &file->node, buffer, size);

    // The bytes written before an error stay in the file
    if (file->node.size > before)
    {
        *done = (uint32_t) (file->node.size - before);
    }

    return result;
}

uint8_t vfs_file_seek(struct vfs_file * file, int64_t offset, uint8_t whence, uint64_t * position)
{
    int64_t base = 0;

    if (whence == VFS_SEEK_CUR)
    {
        base = (int64_t) file->position;
    }
    else if (whence == VFS_SEEK_END)
    {
        base = (int64_t) file->node.size;
    }
    else if (whence != VFS_SEEK_SET)
    {
        return VFS_ERROR_BAD_POSITION;
    }

    if (base + offset < 0)
    {
        return VFS_ERROR_BAD_POSITION;
    }

    file->position = (uint64_t) (base + offset);

    if (file->position > file->node.size)
    {
        file->position = file->node.size;
    }

    *position = file->position;
    return VFS_OK;
}

uint8_t vfs_file_next_entry(struct vfs_file * file, struct vfs_dir_entry * entry)
{
    if (!(file->flags & VFS_FILE_DIRECTORY))
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    uint8_t result = check_file(file);

    if (result != VFS_OK)
    {
        return result;
    }

    return file->volume->operations->read_directory(file->volume, &file->node, &file->dir_position, entry);
}

uint8_t vfs_file_same(const struct vfs_file * file, const struct vfs_volume * volume,
                      const struct vfs_dir_entry * entry)
{
    return file->volume == volume && file->generation == volume->generation && same_node(&file->node, &entry->node);
}

uint8_t vfs_file_same_file(const struct vfs_file * file, const struct vfs_file * other)
{
    return file->volume == other->volume && file->generation == other->generation &&
           same_node(&file->node, &other->node);
}
