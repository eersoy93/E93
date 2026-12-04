/* DESCRIPTION: E93 Volumes and Virtual File System Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "vfs.h"

#include <stddef.h>

#include "../drivers/block.h"
#include "fs_bytes.h"

static struct vfs_volume volumes[VFS_MAX_VOLUMES];
static uint32_t volume_count = 0;
static char next_letter = 'C';
static struct vfs_volume * current_drive = NULL;
static struct vfs_volume * error_volume = NULL;
static vfs_clock_function clock_function = NULL;
static vfs_in_use_function in_use_function = NULL;

static uint8_t sector[BLOCK_SECTOR_SIZE];

// The entries that the path functions need; they are large, so they are
// not on the stack
static struct vfs_dir_entry walk_entry;
static struct vfs_dir_entry parent_entry;
static char resolved[PATH_SIZE];
static char actual[PATH_SIZE];

void vfs_set_clock(vfs_clock_function function)
{
    clock_function = function;
}

void vfs_set_in_use_check(vfs_in_use_function function)
{
    in_use_function = function;
}

static uint8_t in_use(const struct vfs_volume * volume, const struct vfs_dir_entry * entry)
{
    return in_use_function != NULL && in_use_function(volume, entry);
}

void vfs_now(struct vfs_time * now)
{
    now->year = 0;

    if (clock_function != NULL)
    {
        clock_function(now);
    }

    // FAT dates go from 1980 to 2107
    if (now->year < 1980 || now->year > 2107 || now->month < 1 || now->month > 12 || now->day < 1 ||
        now->day > 31 || now->hour > 23 || now->minute > 59 || now->second > 59)
    {
        now->year = 2026;
        now->month = 1;
        now->day = 1;
        now->hour = 0;
        now->minute = 0;
        now->second = 0;
    }
}

void vfs_reset(void)
{
    for (uint32_t i = 0; i < VFS_MAX_VOLUMES; i++)
    {
        volumes[i].used = 0;
    }

    volume_count = 0;
    next_letter = 'C';
    current_drive = NULL;
    error_volume = NULL;
}

uint8_t vfs_block_result(uint8_t result)
{
    switch (result)
    {
        case BLOCK_OK:
            return VFS_OK;
        case BLOCK_ERROR_NO_MEDIUM:
            return VFS_ERROR_NO_MEDIUM;
        case BLOCK_ERROR_MEDIA_CHANGED:
            return VFS_ERROR_MEDIA_CHANGED;
        case BLOCK_ERROR_READ_ONLY:
            return VFS_ERROR_READ_ONLY;
        case BLOCK_ERROR_RANGE:
            return VFS_ERROR_CORRUPT;
        case BLOCK_ERROR_UNSUPPORTED:
            return VFS_ERROR_UNSUPPORTED;
        default:
            return VFS_ERROR_IO;
    }
}

uint8_t vfs_chain_loops(struct vfs_node * node, uint32_t next)
{
    // Brent's method: the mark moves on at each power of 2 of steps, so a
    // loop of any length and from any cluster comes back to it
    if (node->loop_power == 0)
    {
        node->loop_mark = node->first;
        node->loop_power = 1;
        node->loop_steps = 0;
    }

    if (next == node->loop_mark)
    {
        return 1;
    }

    if (++node->loop_steps == node->loop_power)
    {
        node->loop_mark = next;
        node->loop_power <<= 1;
        node->loop_steps = 0;
    }

    return 0;
}

uint8_t vfs_read_sector(struct vfs_volume * volume, uint32_t number, void * buffer)
{
    // Nothing outside the volume is read: a structure that points there is damaged
    if (number >= volume->partition.count)
    {
        return VFS_ERROR_CORRUPT;
    }

    return vfs_block_result(block_read_sector(volume->device, volume->partition.start + number, buffer));
}

uint8_t vfs_write_sector(struct vfs_volume * volume, uint32_t number, const void * buffer)
{
    if (number >= volume->partition.count)
    {
        return VFS_ERROR_CORRUPT;
    }

    return vfs_block_result(block_write_sector(volume->device, volume->partition.start + number, buffer));
}

uint8_t vfs_read_sectors(struct vfs_volume * volume, uint32_t number, uint32_t count, void * buffer)
{
    if (number >= volume->partition.count || count > volume->partition.count - number)
    {
        return VFS_ERROR_CORRUPT;
    }

    return vfs_block_result(block_read(volume->device, volume->partition.start + number, count, buffer));
}

uint8_t vfs_write_sectors(struct vfs_volume * volume, uint32_t number, uint32_t count, const void * buffer)
{
    if (number >= volume->partition.count || count > volume->partition.count - number)
    {
        return VFS_ERROR_CORRUPT;
    }

    return vfs_block_result(block_write(volume->device, volume->partition.start + number, count, buffer));
}

static struct vfs_volume * new_volume(uint8_t device)
{
    if (volume_count >= VFS_MAX_VOLUMES)
    {
        return NULL;
    }

    struct vfs_volume * volume = &volumes[volume_count++];

    fs_fill(volume, 0, sizeof(struct vfs_volume));
    volume->used = 1;
    volume->device = device;
    volume->current[0] = '/';
    volume->current[1] = '\0';

    return volume;
}

// Z: is kept for the RAM disk (vfs_add_ram_disk())
static void give_letter(struct vfs_volume * volume)
{
    if (next_letter < VFS_RAM_DISK_LETTER)
    {
        volume->letter = next_letter++;
    }
}

// Finds out which file system the volume has, and mounts it
static void mount_volume(struct vfs_volume * volume)
{
    struct block_device * device = block_get(volume->device);

    volume->fs_type = VFS_FS_NONE;
    volume->operations = NULL;
    volume->read_only = 0;
    volume->label[0] = '\0';
    volume->current[0] = '/';
    volume->current[1] = '\0';
    volume->current_first = 0;
    volume->last_error = VFS_OK;

    if (device == NULL)
    {
        volume->state = VFS_STATE_ERROR;
        volume->last_error = VFS_ERROR_INVALID_DRIVE;
        return;
    }

    volume->generation = device->media_generation;

    // A medium without partitions (a floppy disk) is a volume as a whole,
    // whatever its size is
    if (device->flags & BLOCK_FLAG_NO_PARTITIONS)
    {
        volume->partition.start = 0;
        volume->partition.count = device->sector_count;
    }

    if (device->flags & BLOCK_FLAG_READ_ONLY)
    {
        volume->read_only |= VFS_READ_ONLY_DEVICE;
    }

    // Sector numbers of a volume are 32-bit: 2 TB with 512-byte sectors
    if (volume->partition.count > 0xFFFFFFFFULL)
    {
        volume->partition.count = 0xFFFFFFFFULL;
    }

    if (device->sector_size != BLOCK_SECTOR_SIZE)
    {
        volume->state = VFS_STATE_UNSUPPORTED;
        volume->last_error = VFS_ERROR_UNSUPPORTED;
        return;
    }

    if (volume->partition.count == 0)
    {
        volume->state = VFS_STATE_NO_FILE_SYSTEM;
        volume->last_error = VFS_ERROR_NO_FILE_SYSTEM;
        return;
    }

    uint8_t result = vfs_read_sector(volume, 0, sector);

    if (result == VFS_ERROR_NO_MEDIUM)
    {
        volume->state = VFS_STATE_NO_MEDIUM;
        volume->last_error = result;
        return;
    }

    if (result != VFS_OK)
    {
        volume->state = VFS_STATE_ERROR;
        volume->last_error = result;
        return;
    }

    if (fs_equal(sector + 3, "NTFS    ", 8))
    {
        volume->fs_type = VFS_FS_NTFS;
        result = VFS_ERROR_UNSUPPORTED;
    }
    else if (fs_equal(sector + 3, "EXFAT   ", 8))
    {
        result = exfat_mount(volume, sector);
    }
    else if (fs_equal(sector, "FATX", 4) || fs_equal(sector, "XTAF", 4))
    {
        result = fatx_mount(volume, sector);
    }
    else
    {
        result = fat_mount(volume, sector);
    }

    volume->last_error = result;

    if (result == VFS_OK)
    {
        volume->state = VFS_STATE_MOUNTED;

        struct vfs_node root;

        if (volume->operations->root(volume, &root) == VFS_OK)
        {
            volume->current_first = root.first;
        }
    }
    else if (result == VFS_ERROR_NO_FILE_SYSTEM)
    {
        volume->state = VFS_STATE_NO_FILE_SYSTEM;
    }
    else if (result == VFS_ERROR_UNSUPPORTED)
    {
        volume->state = VFS_STATE_UNSUPPORTED;
    }
    else if (result == VFS_ERROR_NO_MEDIUM)
    {
        volume->state = VFS_STATE_NO_MEDIUM;
    }
    else
    {
        volume->state = VFS_STATE_ERROR;
    }

    if (volume->state != VFS_STATE_MOUNTED)
    {
        volume->operations = NULL;
    }
}

void vfs_init(void)
{
    static struct partition_table table;

    // The floppy drives first, so that a floppy disk is not given C:
    for (uint8_t number = 0; number < block_device_count(); number++)
    {
        struct block_device * device = block_get(number);

        if (device->kind == BLOCK_KIND_FLOPPY || device->letter == 'A' || device->letter == 'B')
        {
            struct vfs_volume * volume = new_volume(number);

            if (volume != NULL)
            {
                volume->letter = (device->letter == 'B') ? 'B' : 'A';
                volume->partition.kind = PARTITION_KIND_WHOLE;
                volume->partition.count = device->sector_count;
                volume->state = VFS_STATE_NOT_MOUNTED;
            }
        }
    }

    for (uint8_t number = 0; number < block_device_count(); number++)
    {
        struct block_device * device = block_get(number);

        if (device->kind == BLOCK_KIND_FLOPPY || device->kind == BLOCK_KIND_CDROM || device->letter != 0)
        {
            continue;
        }

        if (partition_scan(number, &table) != BLOCK_OK && table.count == 0)
        {
            // The device cannot be read: it is listed without a letter
            struct vfs_volume * volume = new_volume(number);

            if (volume != NULL)
            {
                volume->state = VFS_STATE_ERROR;
                volume->last_error = VFS_ERROR_IO;
                volume->partition.kind = PARTITION_KIND_WHOLE;
                volume->partition.count = device->sector_count;
            }
            continue;
        }

        for (uint32_t i = 0; i < table.count; i++)
        {
            struct vfs_volume * volume = new_volume(number);

            if (volume == NULL)
            {
                break;
            }

            volume->partition = table.entries[i];
            mount_volume(volume);

            if (volume->state == VFS_STATE_MOUNTED)
            {
                give_letter(volume);
            }
        }
    }
}

void vfs_add_ram_disk(uint8_t number)
{
    struct vfs_volume * volume = new_volume(number);

    if (volume == NULL)
    {
        return;
    }

    // A device without partitions: mount_volume() takes it as a whole
    volume->partition.kind = PARTITION_KIND_WHOLE;
    mount_volume(volume);

    if (volume->state == VFS_STATE_MOUNTED)
    {
        volume->letter = VFS_RAM_DISK_LETTER;
    }
}

struct vfs_volume * vfs_add_volume(uint8_t device, uint8_t fs_type, const struct vfs_operations * operations,
                                   uint8_t read_only, const char * label)
{
    struct vfs_volume * volume = new_volume(device);

    if (volume == NULL)
    {
        return NULL;
    }

    volume->fs_type = fs_type;
    volume->operations = operations;
    volume->read_only = read_only;
    volume->state = VFS_STATE_MOUNTED;
    volume->partition.kind = PARTITION_KIND_WHOLE;

    struct block_device * block = block_get(device);

    if (block != NULL)
    {
        volume->generation = block->media_generation;
        volume->partition.count = block->sector_count;
    }

    uint32_t i = 0;

    while (label != NULL && label[i] != '\0' && i < VFS_LABEL_SIZE - 1)
    {
        volume->label[i] = label[i];
        i++;
    }
    volume->label[i] = '\0';

    struct vfs_node root;

    if (operations->root(volume, &root) == VFS_OK)
    {
        volume->current_first = root.first;
    }

    // The CD-ROM drive gets D: at least, so that C: is kept for the hard
    // disk even without one
    if (next_letter < 'D')
    {
        next_letter = 'D';
    }

    give_letter(volume);

    // The CD-ROM drive, which is added last, is the current drive at startup
    current_drive = volume;

    return volume;
}

uint32_t vfs_volume_count(void)
{
    return volume_count;
}

struct vfs_volume * vfs_volume_at(uint32_t index)
{
    return (index < volume_count) ? &volumes[index] : NULL;
}

static char upper_letter(char letter)
{
    return (letter >= 'a' && letter <= 'z') ? (char) (letter - 'a' + 'A') : letter;
}

struct vfs_volume * vfs_find_drive(char letter)
{
    letter = upper_letter(letter);

    for (uint32_t i = 0; i < volume_count; i++)
    {
        if (volumes[i].letter != 0 && volumes[i].letter == letter)
        {
            return &volumes[i];
        }
    }

    return NULL;
}

struct vfs_volume * vfs_current_drive(void)
{
    if (current_drive == NULL)
    {
        current_drive = vfs_find_drive('C');
    }

    return current_drive;
}

uint8_t vfs_set_current_drive(char letter)
{
    struct vfs_volume * volume = vfs_find_drive(letter);

    error_volume = volume;

    if (volume == NULL)
    {
        return VFS_ERROR_INVALID_DRIVE;
    }

    // DOS does not change the drive when it cannot be read
    uint8_t result = vfs_check_volume(volume);

    if (result == VFS_OK)
    {
        current_drive = volume;
    }

    return result;
}

static uint8_t state_result(struct vfs_volume * volume)
{
    switch (volume->state)
    {
        case VFS_STATE_MOUNTED:
            return VFS_OK;
        case VFS_STATE_NO_MEDIUM:
            return VFS_ERROR_NO_MEDIUM;
        case VFS_STATE_NO_FILE_SYSTEM:
            return VFS_ERROR_NO_FILE_SYSTEM;
        case VFS_STATE_UNSUPPORTED:
            return VFS_ERROR_UNSUPPORTED;
        default:
            return (volume->last_error != VFS_OK) ? volume->last_error : VFS_ERROR_IO;
    }
}

uint8_t vfs_check_volume(struct vfs_volume * volume)
{
    error_volume = volume;

    struct block_device * device = block_get(volume->device);

    // The CD-ROM volume is read by the ISO 9660 and UDF code, not through here
    if (volume->fs_type == VFS_FS_ISO9660 || volume->fs_type == VFS_FS_UDF || device == NULL)
    {
        return state_result(volume);
    }

    if (device->flags & BLOCK_FLAG_REMOVABLE)
    {
        uint8_t result = block_check_medium(volume->device);

        if (result == BLOCK_ERROR_NO_MEDIUM)
        {
            // Nothing of the medium that was taken out is shown any more,
            // and the next one starts at its root directory
            volume->state = VFS_STATE_NO_MEDIUM;
            volume->operations = NULL;
            volume->fs_type = VFS_FS_NONE;
            volume->read_only = 0;
            volume->label[0] = '\0';
            volume->current[0] = '/';
            volume->current[1] = '\0';
            volume->current_first = 0;
            volume->last_error = VFS_ERROR_NO_MEDIUM;

            if (device->flags & BLOCK_FLAG_NO_PARTITIONS)
            {
                volume->partition.count = 0;
            }

            return VFS_ERROR_NO_MEDIUM;
        }

        if (result != BLOCK_OK && result != BLOCK_ERROR_MEDIA_CHANGED)
        {
            return vfs_block_result(result);
        }

        // A medium that could not be read is tried again: the error may
        // have been a passing one (floppy disks have them)
        if (volume->state == VFS_STATE_NOT_MOUNTED || volume->state == VFS_STATE_NO_MEDIUM ||
            volume->state == VFS_STATE_ERROR || volume->generation != device->media_generation)
        {
            mount_volume(volume);
        }
    }
    else if (volume->state == VFS_STATE_NOT_MOUNTED || volume->generation != device->media_generation)
    {
        mount_volume(volume);
    }

    return state_result(volume);
}

uint8_t vfs_resolve(const char * input, struct vfs_volume ** volume, char * path, uint32_t path_size)
{
    struct vfs_volume * found = NULL;

    if (((input[0] >= 'A' && input[0] <= 'Z') || (input[0] >= 'a' && input[0] <= 'z')) && input[1] == ':')
    {
        found = vfs_find_drive(input[0]);
        input += 2;

        if (found == NULL)
        {
            error_volume = NULL;
            return VFS_ERROR_INVALID_DRIVE;
        }
    }
    else
    {
        found = vfs_current_drive();

        if (found == NULL)
        {
            error_volume = NULL;
            return VFS_ERROR_NO_DRIVE;
        }
    }

    // A new medium starts at its root directory
    uint8_t result = vfs_check_volume(found);

    if (result != VFS_OK)
    {
        return result;
    }

    *volume = found;

    if (path_resolve(found->current, input, path, path_size) != PATH_OK)
    {
        return VFS_ERROR_PATH_TOO_LONG;
    }

    return VFS_OK;
}

static uint8_t append_name(char * path, uint32_t size, const char * name)
{
    uint32_t length = 0;

    while (path[length] != '\0')
    {
        length++;
    }

    if (length > 1)
    {
        if (length + 1 >= size)
        {
            return 0;
        }
        path[length++] = '/';
    }

    for (uint32_t i = 0; name[i] != '\0'; i++)
    {
        if (length + 1 >= size)
        {
            return 0;
        }
        path[length++] = name[i];
    }

    path[length] = '\0';
    return 1;
}

uint8_t vfs_walk(struct vfs_volume * volume, const char * path, struct vfs_dir_entry * entry,
                 char * actual_path, uint32_t actual_size)
{
    error_volume = volume;

    if (volume->operations == NULL)
    {
        return state_result(volume);
    }

    fs_fill(entry, 0, sizeof(struct vfs_dir_entry));

    uint8_t result = volume->operations->root(volume, &entry->node);

    if (result != VFS_OK)
    {
        return result;
    }

    entry->attributes = VFS_ATTRIBUTE_DIRECTORY;

    if (actual_path != NULL)
    {
        if (actual_size < 2)
        {
            return VFS_ERROR_PATH_TOO_LONG;
        }
        actual_path[0] = '/';
        actual_path[1] = '\0';
    }

    while (1)
    {
        while (*path == '/')
        {
            path++;
        }

        if (*path == '\0')
        {
            return VFS_OK;
        }

        uint32_t length = 0;

        while (path[length] != '\0' && path[length] != '/')
        {
            length++;
        }

        if (!entry->node.is_directory)
        {
            return VFS_ERROR_NOT_DIRECTORY;
        }

        struct vfs_node directory = entry->node;

        result = volume->operations->lookup(volume, &directory, path, length, entry);

        if (result != VFS_OK)
        {
            return result;
        }

        if (actual_path != NULL && !append_name(actual_path, actual_size, entry->name))
        {
            return VFS_ERROR_PATH_TOO_LONG;
        }

        path += length;
    }
}

uint8_t vfs_open(const char * input, struct vfs_volume ** volume, struct vfs_dir_entry * entry,
                 char * actual_path, uint32_t actual_size)
{
    uint8_t result = vfs_resolve(input, volume, resolved, PATH_SIZE);

    if (result != VFS_OK)
    {
        return result;
    }

    return vfs_walk(*volume, resolved, entry, actual_path, actual_size);
}

uint8_t vfs_change_directory(const char * input)
{
    struct vfs_volume * volume = NULL;
    uint8_t result = vfs_open(input, &volume, &walk_entry, actual, PATH_SIZE);

    if (result != VFS_OK)
    {
        return result;
    }

    if (!walk_entry.node.is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    fs_copy(volume->current, actual, PATH_SIZE);
    volume->current_first = walk_entry.node.first;

    return VFS_OK;
}

// Splits the absolute path into its parent directory (in place) and the
// last name, which it returns. For "/" the name is empty; for "/NAME" the
// parent becomes "", which stands for the root directory.
static char * split_last_name(char * path)
{
    uint32_t last = 0;

    for (uint32_t i = 0; path[i] != '\0'; i++)
    {
        if (path[i] == '/')
        {
            last = i;
        }
    }

    if (path[last + 1] == '\0')
    {
        return path + last + 1;
    }

    path[last] = '\0';
    return path + last + 1;
}

static uint32_t text_length(const char * text)
{
    uint32_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    return length;
}

// Resolves the input and finds the directory that has its last name
static uint8_t open_parent(const char * input, struct vfs_volume ** volume, char ** name)
{
    uint8_t result = vfs_resolve(input, volume, resolved, PATH_SIZE);

    if (result != VFS_OK)
    {
        return result;
    }

    *name = split_last_name(resolved);

    result = vfs_walk(*volume, (resolved[0] == '\0') ? "/" : resolved, &parent_entry, NULL, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    if (!parent_entry.node.is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    return VFS_OK;
}

static uint8_t check_writable(struct vfs_volume * volume)
{
    if (volume->read_only != 0 || volume->operations->make_directory == NULL ||
        volume->operations->remove_directory == NULL)
    {
        return VFS_ERROR_READ_ONLY;
    }

    return VFS_OK;
}

// Whether files can be written: the operations for them are there too
static uint8_t check_files_writable(struct vfs_volume * volume)
{
    error_volume = volume;

    if (volume->operations == NULL)
    {
        return state_result(volume);
    }

    if (check_writable(volume) != VFS_OK || volume->operations->create_file == NULL ||
        volume->operations->write == NULL || volume->operations->remove_file == NULL ||
        volume->operations->rename == NULL)
    {
        return VFS_ERROR_READ_ONLY;
    }

    return VFS_OK;
}

uint8_t vfs_make_directory(const char * input)
{
    struct vfs_volume * volume = NULL;
    char * name = NULL;
    uint8_t result = open_parent(input, &volume, &name);

    if (result != VFS_OK)
    {
        return result;
    }

    // The root directory is always there
    if (name[0] == '\0')
    {
        return VFS_ERROR_EXISTS;
    }

    result = check_writable(volume);

    if (result != VFS_OK)
    {
        return result;
    }

    return volume->operations->make_directory(volume, &parent_entry.node, name, text_length(name));
}

uint8_t vfs_remove_directory(const char * input)
{
    struct vfs_volume * volume = NULL;
    char * name = NULL;
    uint8_t result = open_parent(input, &volume, &name);

    if (result != VFS_OK)
    {
        return result;
    }

    if (name[0] == '\0')
    {
        return VFS_ERROR_IS_ROOT;
    }

    struct vfs_node parent = parent_entry.node;

    result = volume->operations->lookup(volume, &parent, name, text_length(name), &walk_entry);

    if (result != VFS_OK)
    {
        return result;
    }

    if (!walk_entry.node.is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    // The current directory of the drive cannot go away
    if (volume->current[1] != '\0' && walk_entry.node.first == volume->current_first)
    {
        return VFS_ERROR_IS_CURRENT;
    }

    result = check_writable(volume);

    if (result != VFS_OK)
    {
        return result;
    }

    if (in_use(volume, &walk_entry))
    {
        return VFS_ERROR_IN_USE;
    }

    return volume->operations->remove_directory(volume, &parent_entry.node, &walk_entry);
}

uint8_t vfs_check_writable(struct vfs_volume * volume)
{
    return check_files_writable(volume);
}

uint8_t vfs_open_parent(const char * input, struct vfs_volume ** volume, struct vfs_dir_entry * parent,
                        char * name, uint32_t name_size, char * actual_path, uint32_t actual_size)
{
    uint8_t result = vfs_resolve(input, volume, resolved, PATH_SIZE);

    if (result != VFS_OK)
    {
        return result;
    }

    char * last = split_last_name(resolved);
    uint32_t length = text_length(last);

    if (length >= name_size)
    {
        return VFS_ERROR_PATH_TOO_LONG;
    }

    fs_copy(name, last, length + 1);

    result = vfs_walk(*volume, (resolved[0] == '\0') ? "/" : resolved, parent, actual_path, actual_size);

    if (result != VFS_OK)
    {
        return result;
    }

    return parent->node.is_directory ? VFS_OK : VFS_ERROR_NOT_DIRECTORY;
}

uint8_t vfs_lookup(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                   struct vfs_dir_entry * entry)
{
    error_volume = volume;

    if (volume->operations == NULL)
    {
        return state_result(volume);
    }

    if (!directory->is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    return volume->operations->lookup(volume, directory, name, text_length(name), entry);
}

void vfs_parent_node(const struct vfs_dir_entry * entry, struct vfs_node * parent)
{
    fs_fill(parent, 0, sizeof(struct vfs_node));
    parent->is_directory = 1;
    parent->first = entry->node.parent_first;
    parent->flags = entry->node.parent_flags;
    parent->size = entry->node.parent_size;
    parent->valid_size = entry->node.parent_size;
}

uint8_t vfs_same_entry(const struct vfs_volume * volume_1, const struct vfs_dir_entry * entry_1,
                       const struct vfs_volume * volume_2, const struct vfs_dir_entry * entry_2)
{
    return volume_1 == volume_2 && entry_1->node.parent_first == entry_2->node.parent_first &&
           entry_1->node.parent_flags == entry_2->node.parent_flags &&
           entry_1->node.entry_position == entry_2->node.entry_position;
}

uint8_t vfs_create_file(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                        struct vfs_dir_entry * entry)
{
    uint8_t result = check_files_writable(volume);

    if (result != VFS_OK)
    {
        return result;
    }

    if (!directory->is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    if (name[0] == '\0')
    {
        return VFS_ERROR_INVALID_NAME;
    }

    return volume->operations->create_file(volume, directory, name, text_length(name), entry);
}

uint8_t vfs_write_file(struct vfs_volume * volume, struct vfs_dir_entry * file, const void * buffer, uint32_t size)
{
    uint8_t result = check_files_writable(volume);

    if (result != VFS_OK)
    {
        return result;
    }

    if (file->node.is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    result = volume->operations->write(volume, &file->node, buffer, size);

    if (result == VFS_OK)
    {
        vfs_now(&file->modified);
    }

    return result;
}

uint8_t vfs_delete_file(struct vfs_volume * volume, struct vfs_dir_entry * file)
{
    struct vfs_node parent;
    uint8_t result = check_files_writable(volume);

    if (result != VFS_OK)
    {
        return result;
    }

    if (file->node.is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    // As in DOS, a read-only file stays until its attribute is taken away
    if (file->attributes & VFS_ATTRIBUTE_READ_ONLY)
    {
        return VFS_ERROR_ACCESS_DENIED;
    }

    if (in_use(volume, file))
    {
        return VFS_ERROR_IN_USE;
    }

    vfs_parent_node(file, &parent);
    return volume->operations->remove_file(volume, &parent, file);
}

uint8_t vfs_copy_file(struct vfs_volume * from, struct vfs_dir_entry * source, struct vfs_volume * to,
                      struct vfs_node * directory, const char * name, void * buffer, uint32_t buffer_size)
{
    static struct vfs_dir_entry copy;
    struct vfs_node file = source->node;
    uint64_t offset = 0;

    error_volume = from;

    if (file.is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    if (from->operations == NULL)
    {
        return state_result(from);
    }

    uint8_t result = vfs_create_file(to, directory, name, &copy);

    if (result != VFS_OK)
    {
        return result;
    }

    while (offset < file.size)
    {
        uint32_t done = 0;

        error_volume = from;
        result = from->operations->read(from, &file, offset, buffer, buffer_size, &done);

        if (result == VFS_OK && done == 0)
        {
            // The file ends before its size
            result = VFS_ERROR_CORRUPT;
        }

        if (result == VFS_OK)
        {
            result = vfs_write_file(to, &copy, buffer, done);
        }

        if (result != VFS_OK)
        {
            // The part that was copied is deleted; the first error is the
            // one that is told
            struct vfs_volume * failed = error_volume;

            vfs_delete_file(to, &copy);
            error_volume = failed;
            return result;
        }

        offset += done;
    }

    return VFS_OK;
}

// Whether the path is the directory or in it: "/A" and "/A/B" are in "/A",
// "/AB" is not, and all paths are in "/"
static uint8_t path_is_within(const char * path, const char * directory)
{
    uint32_t length = text_length(directory);

    if (length == 1)
    {
        return 1;
    }

    return fs_equal(path, directory, length) && (path[length] == '\0' || path[length] == '/');
}

uint8_t vfs_rename(const char * source, const char * destination)
{
    static struct vfs_dir_entry moved;
    static struct vfs_dir_entry existing;
    static char source_path[PATH_SIZE];
    static char target_directory[PATH_SIZE];
    static char name[VFS_NAME_SIZE];
    static char new_current[PATH_SIZE];
    struct vfs_volume * volume = NULL;
    struct vfs_volume * target_volume = NULL;
    struct vfs_node parent;

    uint8_t result = vfs_open(source, &volume, &moved, source_path, PATH_SIZE);

    if (result != VFS_OK)
    {
        return result;
    }

    if (moved.node.flags & VFS_NODE_ROOT)
    {
        return VFS_ERROR_IS_ROOT;
    }

    result = vfs_open_parent(destination, &target_volume, &parent_entry, name, VFS_NAME_SIZE, target_directory,
                             PATH_SIZE);

    if (result != VFS_OK)
    {
        return result;
    }

    if (target_volume != volume)
    {
        return VFS_ERROR_OTHER_DRIVE;
    }

    // The destination is a root directory
    if (name[0] == '\0')
    {
        return VFS_ERROR_EXISTS;
    }

    result = check_files_writable(volume);

    if (result != VFS_OK)
    {
        return result;
    }

    // An open file keeps its entry where it is
    if (in_use(volume, &moved))
    {
        return VFS_ERROR_IN_USE;
    }

    // A directory cannot go into itself, or into a directory in it
    if (moved.node.is_directory && path_is_within(target_directory, source_path))
    {
        return VFS_ERROR_INTO_ITSELF;
    }

    result = vfs_lookup(volume, &parent_entry.node, name, &existing);

    // A name that differs only in case is the entry itself
    if (result == VFS_OK && !vfs_same_entry(volume, &existing, volume, &moved))
    {
        return VFS_ERROR_EXISTS;
    }

    if (result != VFS_OK && result != VFS_ERROR_NOT_FOUND)
    {
        return result;
    }

    vfs_parent_node(&moved, &parent);

    struct vfs_node * new_parent = &parent_entry.node;

    if (parent.first == new_parent->first && parent.flags == new_parent->flags)
    {
        // The same name: nothing changes
        if (fs_equal(moved.name, name, text_length(name) + 1))
        {
            return VFS_OK;
        }

        new_parent = &parent;
    }

    // The new path of the drive's current directory, if it is moved
    uint8_t current_moves = moved.node.is_directory && path_is_within(volume->current, source_path);

    if (current_moves)
    {
        const char * rest = volume->current + text_length(source_path);

        new_current[0] = '\0';

        if (!append_name(new_current, PATH_SIZE, target_directory) || !append_name(new_current, PATH_SIZE, name) ||
            text_length(new_current) + text_length(rest) >= PATH_SIZE)
        {
            return VFS_ERROR_PATH_TOO_LONG;
        }

        fs_copy(new_current + text_length(new_current), rest, text_length(rest) + 1);
    }

    error_volume = volume;
    result = volume->operations->rename(volume, &parent, &moved, new_parent, name, text_length(name));

    if (result == VFS_OK && current_moves)
    {
        fs_copy(volume->current, new_current, PATH_SIZE);
    }

    return result;
}

void vfs_format_path(const struct vfs_volume * volume, const char * path, char * text, uint32_t size)
{
    uint32_t length = 0;

    if (size < 4)
    {
        if (size > 0)
        {
            text[0] = '\0';
        }
        return;
    }

    text[length++] = (volume != NULL && volume->letter != 0) ? volume->letter : '?';
    text[length++] = ':';

    if (path[0] != '/')
    {
        text[length++] = '\\';
    }

    for (uint32_t i = 0; path[i] != '\0' && length + 1 < size; i++)
    {
        text[length++] = (path[i] == '/') ? '\\' : path[i];
    }

    text[length] = '\0';
}

uint8_t vfs_space(struct vfs_volume * volume, uint64_t * total, uint64_t * free)
{
    *total = 0;
    *free = 0;
    error_volume = volume;

    uint8_t result = vfs_check_volume(volume);

    if (result != VFS_OK)
    {
        return result;
    }

    return volume->operations->space(volume, total, free);
}

struct vfs_volume * vfs_error_volume(void)
{
    return error_volume;
}

const char * vfs_error_string(uint8_t result)
{
    switch (result)
    {
        case VFS_OK:
            return "Success";
        case VFS_END:
            return "End of directory";
        case VFS_ERROR_NOT_FOUND:
            return "File not found";
        case VFS_ERROR_NOT_DIRECTORY:
            return "Not a directory";
        case VFS_ERROR_IS_DIRECTORY:
            return "This is a directory";
        case VFS_ERROR_NOT_EMPTY:
            return "The directory is not empty";
        case VFS_ERROR_EXISTS:
            return "A file or directory with this name exists";
        case VFS_ERROR_INVALID_NAME:
            return "Invalid name";
        case VFS_ERROR_READ_ONLY:
            return "The drive is read-only";
        case VFS_ERROR_DISK_FULL:
            return "The disk is full";
        case VFS_ERROR_ROOT_FULL:
            return "The root directory is full";
        case VFS_ERROR_DIRECTORY_FULL:
            return "The directory is full";
        case VFS_ERROR_IO:
            return "I/O error";
        case VFS_ERROR_NO_MEDIUM:
            return "No medium in the drive";
        case VFS_ERROR_MEDIA_CHANGED:
            return "The medium was changed, try again";
        case VFS_ERROR_CORRUPT:
            return "The file system is damaged";
        case VFS_ERROR_UNSUPPORTED:
            return "This file system feature is not supported";
        case VFS_ERROR_INVALID_DRIVE:
            return "Invalid drive";
        case VFS_ERROR_NO_FILE_SYSTEM:
            return "No supported file system on the drive";
        case VFS_ERROR_PATH_TOO_LONG:
            return "Path is too long";
        case VFS_ERROR_IS_ROOT:
            return "The root directory cannot be removed";
        case VFS_ERROR_IS_CURRENT:
            return "The current directory cannot be removed";
        case VFS_ERROR_NO_DRIVE:
            return "No drive";
        case VFS_ERROR_ACCESS_DENIED:
            return "Access denied";
        case VFS_ERROR_INTO_ITSELF:
            return "A directory cannot be moved into itself";
        case VFS_ERROR_TOO_LARGE:
            return "The file is too large for the file system";
        case VFS_ERROR_SAME_FILE:
            return "A file cannot be copied onto itself";
        case VFS_ERROR_OTHER_DRIVE:
            return "The destination is on another drive";
        case VFS_ERROR_IN_USE:
            return "The file is in use";
        case VFS_ERROR_BAD_POSITION:
            return "Invalid file position";
        default:
            return "Unknown error";
    }
}

const char * vfs_fs_name(uint8_t fs_type)
{
    switch (fs_type)
    {
        case VFS_FS_FAT12:
            return "FAT12";
        case VFS_FS_FAT16:
            return "FAT16";
        case VFS_FS_FAT32:
            return "FAT32";
        case VFS_FS_EXFAT:
            return "exFAT";
        case VFS_FS_FATX16:
            return "FATX16";
        case VFS_FS_FATX32:
            return "FATX32";
        case VFS_FS_ISO9660:
            return "ISO 9660";
        case VFS_FS_XTAF:
            return "XTAF";
        case VFS_FS_NTFS:
            return "NTFS";
        case VFS_FS_UDF:
            return "UDF";
        default:
            return "-";
    }
}
