/* DESCRIPTION: E93 File Handles Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "file_handle.h"

#include <stddef.h>

#include "../fs/fs_bytes.h"
#include "../fs/vfs_file.h"

// The names of the entries that the programs get are those of the VFS
_Static_assert(E93_NAME_SIZE == VFS_NAME_SIZE, "E93_NAME_SIZE");
_Static_assert(E93_SHORT_NAME_SIZE == VFS_SHORT_NAME_SIZE, "E93_SHORT_NAME_SIZE");
_Static_assert(E93_OPEN_READ == VFS_FILE_READ && E93_OPEN_WRITE == VFS_FILE_WRITE &&
               E93_OPEN_CREATE == VFS_FILE_CREATE && E93_OPEN_TRUNCATE == VFS_FILE_TRUNCATE &&
               E93_OPEN_NEW == VFS_FILE_NEW, "E93_OPEN_");
_Static_assert(E93_SEEK_SET == VFS_SEEK_SET && E93_SEEK_CUR == VFS_SEEK_CUR && E93_SEEK_END == VFS_SEEK_END,
               "E93_SEEK_");

struct file_handle
{
    uint32_t owner;            // The PID of its process; 0: free
    struct vfs_file file;
};

static struct file_handle handles[FILE_HANDLE_MAX];

// A large entry for the calls, not on the stack
static struct vfs_dir_entry entry_found;

static uint32_t file_error(uint8_t result)
{
    return E93_FILE_ERROR(result);
}

// The handle of the process, or NULL
static struct file_handle * find_handle(uint32_t owner, uint32_t handle)
{
    if (owner == 0 || handle == 0 || handle > FILE_HANDLE_MAX || handles[handle - 1].owner != owner)
    {
        return NULL;
    }

    return &handles[handle - 1];
}

uint32_t file_handle_count(uint32_t owner)
{
    uint32_t count = 0;

    for (uint32_t i = 0; i < FILE_HANDLE_MAX; i++)
    {
        if (owner != 0 && handles[i].owner == owner)
        {
            count++;
        }
    }

    return count;
}

uint8_t file_handle_in_use(const struct vfs_volume * volume, const struct vfs_dir_entry * entry)
{
    for (uint32_t i = 0; i < FILE_HANDLE_MAX; i++)
    {
        if (handles[i].owner != 0 && vfs_file_same(&handles[i].file, volume, entry))
        {
            return 1;
        }
    }

    return 0;
}

// Whether the file that was opened fits with the open ones: many readers,
// or one writer
static uint8_t conflicts(const struct vfs_file * file)
{
    for (uint32_t i = 0; i < FILE_HANDLE_MAX; i++)
    {
        const struct vfs_file * other = &handles[i].file;

        if (handles[i].owner != 0 && vfs_file_same_file(other, file) &&
            ((file->flags | other->flags) & VFS_FILE_WRITE))
        {
            return 1;
        }
    }

    return 0;
}

uint32_t file_handle_open(uint32_t owner, const char * path, uint32_t flags)
{
    if (owner == 0 || (flags & VFS_FILE_MODES) == 0 || (flags & ~(uint32_t) VFS_FILE_MODES) != 0)
    {
        return E93_FILE_ERROR_WRONG_MODE;
    }

    if (file_handle_count(owner) >= E93_FILE_HANDLES_PER_PROCESS)
    {
        return E93_FILE_ERROR_TOO_MANY_OPEN;
    }

    uint32_t index = 0;

    while (index < FILE_HANDLE_MAX && handles[index].owner != 0)
    {
        index++;
    }

    if (index == FILE_HANDLE_MAX)
    {
        return E93_FILE_ERROR_TOO_MANY_OPEN;
    }

    // From now on, what is open cannot be deleted
    vfs_set_in_use_check(file_handle_in_use);

    // The handle is free until the file is open, so the in-use check of
    // TRUNCATE sees only the other handles
    struct vfs_file * file = &handles[index].file;
    uint8_t result = vfs_file_open(file, path, (uint8_t) flags);

    if (result == VFS_ERROR_IN_USE || (result == VFS_OK && conflicts(file)))
    {
        return E93_FILE_ERROR_BUSY;
    }

    if (result != VFS_OK)
    {
        return file_error(result);
    }

    handles[index].owner = owner;
    return index + 1;
}

uint32_t file_handle_read(uint32_t owner, uint32_t handle, void * buffer, uint32_t size)
{
    struct file_handle * open = find_handle(owner, handle);
    uint32_t done = 0;

    if (open == NULL)
    {
        return E93_FILE_ERROR_BAD_HANDLE;
    }

    if (!(open->file.flags & VFS_FILE_READ))
    {
        return E93_FILE_ERROR_WRONG_MODE;
    }

    // A count must not look like an error
    if (size > 0x7FFFFFFF)
    {
        size = 0x7FFFFFFF;
    }

    uint8_t result = vfs_file_read(&open->file, buffer, size, &done);

    return (result == VFS_OK) ? done : file_error(result);
}

uint32_t file_handle_write(uint32_t owner, uint32_t handle, const void * buffer, uint32_t size)
{
    struct file_handle * open = find_handle(owner, handle);
    uint32_t done = 0;

    if (open == NULL)
    {
        return E93_FILE_ERROR_BAD_HANDLE;
    }

    if (!(open->file.flags & VFS_FILE_WRITE))
    {
        return E93_FILE_ERROR_WRONG_MODE;
    }

    if (size > 0x7FFFFFFF)
    {
        size = 0x7FFFFFFF;
    }

    uint8_t result = vfs_file_write(&open->file, buffer, size, &done);

    return (result == VFS_OK) ? done : file_error(result);
}

uint32_t file_handle_close(uint32_t owner, uint32_t handle)
{
    struct file_handle * open = find_handle(owner, handle);

    if (open == NULL)
    {
        return E93_FILE_ERROR_BAD_HANDLE;
    }

    // Each write has already written the file's entry: nothing is left to
    // write
    open->owner = 0;
    return 0;
}

void file_handle_close_all(uint32_t owner)
{
    for (uint32_t i = 0; i < FILE_HANDLE_MAX; i++)
    {
        if (owner != 0 && handles[i].owner == owner)
        {
            handles[i].owner = 0;
        }
    }
}

uint32_t file_handle_seek(uint32_t owner, uint32_t handle, int32_t offset, uint32_t whence)
{
    struct file_handle * open = find_handle(owner, handle);
    uint64_t position = 0;

    if (open == NULL)
    {
        return E93_FILE_ERROR_BAD_HANDLE;
    }

    if (open->file.flags & VFS_FILE_DIRECTORY)
    {
        return E93_FILE_ERROR_IS_DIRECTORY;
    }

    uint8_t result = vfs_file_seek(&open->file, offset, (uint8_t) ((whence > 0xFF) ? 0xFF : whence), &position);

    if (result != VFS_OK)
    {
        return file_error(result);
    }

    // The position of a file of 4 GB or more (exFAT) does not fit
    return (position < E93_FILE_ERROR_BASE) ? (uint32_t) position : E93_FILE_ERROR_TOO_LARGE;
}

static void fill_entry(const struct vfs_dir_entry * from, struct e93_dir_entry * to)
{
    fs_fill(to, 0, sizeof(struct e93_dir_entry));
    fs_copy(to->name, from->name, E93_NAME_SIZE);
    fs_copy(to->short_name, from->short_name, E93_SHORT_NAME_SIZE);
    to->name[E93_NAME_SIZE - 1] = '\0';
    to->short_name[E93_SHORT_NAME_SIZE - 1] = '\0';
    to->size_low = (uint32_t) from->node.size;
    to->size_high = (uint32_t) (from->node.size >> 32);
    to->attributes = from->attributes;
    to->is_directory = from->node.is_directory ? 1 : 0;
    to->year = from->modified.year;
    to->month = from->modified.month;
    to->day = from->modified.day;
    to->hour = from->modified.hour;
    to->minute = from->modified.minute;
    to->second = from->modified.second;
}

uint32_t file_handle_read_dir(uint32_t owner, uint32_t handle, struct e93_dir_entry * entry)
{
    struct file_handle * open = find_handle(owner, handle);

    if (open == NULL)
    {
        return E93_FILE_ERROR_BAD_HANDLE;
    }

    uint8_t result = vfs_file_next_entry(&open->file, &entry_found);

    if (result == VFS_END)
    {
        return 0;
    }

    if (result != VFS_OK)
    {
        return file_error(result);
    }

    fill_entry(&entry_found, entry);
    return 1;
}

uint32_t file_handle_stat(const char * path, struct e93_dir_entry * entry)
{
    struct vfs_volume * volume = NULL;
    uint8_t result = vfs_open(path, &volume, &entry_found, NULL, 0);

    if (result != VFS_OK)
    {
        return file_error(result);
    }

    fill_entry(&entry_found, entry);
    return 0;
}

uint32_t file_handle_delete(const char * path)
{
    struct vfs_volume * volume = NULL;
    uint8_t result = vfs_open(path, &volume, &entry_found, NULL, 0);

    if (result == VFS_OK)
    {
        result = vfs_delete_file(volume, &entry_found);
    }

    return (result == VFS_OK) ? 0 : file_error(result);
}

uint32_t file_handle_make_directory(const char * path)
{
    uint8_t result = vfs_make_directory(path);

    return (result == VFS_OK) ? 0 : file_error(result);
}

uint32_t file_handle_remove_directory(const char * path)
{
    uint8_t result = vfs_remove_directory(path);

    return (result == VFS_OK) ? 0 : file_error(result);
}

uint32_t file_handle_rename(const char * source, const char * destination)
{
    uint8_t result = vfs_rename(source, destination);

    return (result == VFS_OK) ? 0 : file_error(result);
}
