/* DESCRIPTION: E93 exFAT File System Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// exFAT, from Microsoft's "exFAT file system specification" (2019): the
// main boot region and its checksum, the allocation bitmap, the up-case
// table, and the file, stream extension and file name entry sets of the
// directories. Directories are made and removed, and files are made,
// written at their end (with FAT chains), renamed, moved and deleted.
// Sector numbers are of 512-byte device sectors, relative to the start of
// the volume.

#include "vfs.h"

#include <stddef.h>

#include "../drivers/block.h"
#include "fs_bytes.h"
#include "fs_name.h"

#define ENTRY_SIZE            32
#define SECTOR_SHIFT          9
#define MAX_DIRECTORY_BYTES   (256UL * 1024 * 1024)
#define MAX_NAME_UNITS        255
#define NAME_UNITS_PER_ENTRY  15
#define MAX_SET_ENTRIES       (2 + (MAX_NAME_UNITS + NAME_UNITS_PER_ENTRY - 1) / NAME_UNITS_PER_ENTRY)
#define BOOT_REGION_SECTORS   12   // Boot sector, 8 extended boot sectors, OEM, reserved, checksum

// Entry types
#define TYPE_END              0x00
#define TYPE_IN_USE           0x80
#define TYPE_SECONDARY        0x40
#define TYPE_BITMAP           0x81
#define TYPE_UPCASE           0x82
#define TYPE_LABEL            0x83
#define TYPE_FILE             0x85
#define TYPE_STREAM           0xC0
#define TYPE_NAME             0xC1

// GeneralSecondaryFlags
#define FLAG_ALLOCATION_POSSIBLE 0x01
#define FLAG_NO_FAT_CHAIN        0x02

// VolumeFlags
#define VOLUME_ACTIVE_FAT     0x0001
#define VOLUME_DIRTY          0x0002
#define VOLUME_MEDIA_FAILURE  0x0004

#define FAT_END_OF_CHAIN      0xFFFFFFFF
#define FAT_BAD_CLUSTER       0xFFFFFFF7

// The up-case mappings of the mounted volumes, as pairs of a character and
// its upper case where they differ, sorted. Microsoft's recommended table
// has about 900 of them.
#define UPCASE_POOL_SIZE      4096
static uint16_t upcase_from[UPCASE_POOL_SIZE];
static uint16_t upcase_to[UPCASE_POOL_SIZE];
static uint32_t upcase_used = 0;

// Which volume has which part of the pool, so that a volume that is
// mounted again (a new medium) can use its part again
struct upcase_slice
{
    struct vfs_volume * volume;
    uint32_t first;
    uint32_t capacity;
};

static struct upcase_slice slices[VFS_MAX_VOLUMES];

static const struct vfs_operations exfat_operations;

static uint8_t sector_data[BLOCK_SECTOR_SIZE];
static struct vfs_volume * sector_volume = NULL;
static uint32_t sector_number = 0;

static uint8_t work[BLOCK_SECTOR_SIZE];
static uint8_t set_data[MAX_SET_ENTRIES * ENTRY_SIZE];
static uint8_t new_set[MAX_SET_ENTRIES * ENTRY_SIZE];
static uint8_t entry_set[MAX_SET_ENTRIES * ENTRY_SIZE];   // A set being made
static uint8_t old_set[MAX_SET_ENTRIES * ENTRY_SIZE];     // The set of a file that is written or renamed

// Clusters, and the values of their FAT entries, that are written together
#define BATCH_CLUSTERS 32
static uint32_t batch[BATCH_CLUSTERS + 1];
static uint32_t batch_values[BATCH_CLUSTERS + 1];
static uint16_t name_units[MAX_NAME_UNITS + 1];
static uint16_t wanted_units[MAX_NAME_UNITS + 1];
static struct vfs_dir_entry scratch_entry;

static struct exfat_state * state(struct vfs_volume * volume)
{
    return &volume->fs.exfat;
}

static uint8_t damaged(struct vfs_volume * volume)
{
    volume->read_only |= VFS_READ_ONLY_DAMAGED;
    return VFS_ERROR_CORRUPT;
}

static uint8_t is_cluster(struct exfat_state * exfat, uint32_t value)
{
    return value >= 2 && value - 2 < exfat->cluster_count;
}

static const uint8_t * get_sector(struct vfs_volume * volume, uint32_t number, uint8_t * result)
{
    if (sector_volume != volume || sector_number != number)
    {
        sector_volume = NULL;
        *result = vfs_read_sector(volume, number, sector_data);

        if (*result != VFS_OK)
        {
            return NULL;
        }

        sector_volume = volume;
        sector_number = number;
    }

    *result = VFS_OK;
    return sector_data;
}

static uint8_t write_sector(struct vfs_volume * volume, uint32_t number, const uint8_t * buffer)
{
    if (sector_volume == volume && sector_number == number)
    {
        sector_volume = NULL;
    }

    return vfs_write_sector(volume, number, buffer);
}

static uint32_t cluster_sector(struct exfat_state * exfat, uint32_t cluster)
{
    return exfat->heap_start + ((cluster - 2) << exfat->cluster_shift);
}

static uint32_t cluster_bytes(struct exfat_state * exfat)
{
    return 1U << (exfat->cluster_shift + SECTOR_SHIFT);
}

// The FAT

static uint8_t read_fat(struct vfs_volume * volume, uint32_t cluster, uint32_t * value)
{
    struct exfat_state * exfat = state(volume);
    uint32_t offset = cluster * 4;
    uint8_t result = 0;

    if (cluster >= exfat->cluster_count + 2)
    {
        return damaged(volume);
    }

    const uint8_t * data = get_sector(volume, exfat->fat_start + (offset >> SECTOR_SHIFT), &result);

    if (data == NULL)
    {
        return result;
    }

    *value = fs_get32(data + (offset & (BLOCK_SECTOR_SIZE - 1)));
    return VFS_OK;
}

// Writes values[i] into the FAT entry of clusters[i], for count entries; a
// FAT sector is read and written once for the entries in it that come one
// after another in the list
static uint8_t write_fat_entries(struct vfs_volume * volume, const uint32_t * clusters, const uint32_t * values,
                                 uint32_t count)
{
    struct exfat_state * exfat = state(volume);
    uint32_t loaded = 0xFFFFFFFF;   // The sector in work
    uint8_t result = VFS_OK;

    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t offset = clusters[i] * 4;
        uint32_t number = exfat->fat_start + (offset >> SECTOR_SHIFT);

        if (clusters[i] >= exfat->cluster_count + 2)
        {
            return damaged(volume);
        }

        if (number != loaded)
        {
            if (loaded != 0xFFFFFFFF)
            {
                result = write_sector(volume, loaded, work);

                if (result != VFS_OK)
                {
                    return result;
                }
            }

            result = vfs_read_sector(volume, number, work);

            if (result != VFS_OK)
            {
                return result;
            }

            loaded = number;
        }

        fs_put32(work + (offset & (BLOCK_SECTOR_SIZE - 1)), values[i]);
    }

    return (loaded != 0xFFFFFFFF) ? write_sector(volume, loaded, work) : VFS_OK;
}

static uint8_t write_fat(struct vfs_volume * volume, uint32_t cluster, uint32_t value)
{
    return write_fat_entries(volume, &cluster, &value, 1);
}

// Writes whole sectors of the data of a file
static uint8_t write_sectors(struct vfs_volume * volume, uint32_t number, uint32_t count, const uint8_t * buffer)
{
    if (sector_volume == volume && sector_number - number < count)
    {
        sector_volume = NULL;
    }

    return vfs_write_sectors(volume, number, count, buffer);
}

// The cluster with the index in the clusters of the node: one after
// another for a contiguous node, or else from the FAT
static uint8_t cluster_at(struct vfs_volume * volume, struct vfs_node * node, uint32_t index, uint32_t * cluster)
{
    struct exfat_state * exfat = state(volume);

    if (index >= exfat->cluster_count || !is_cluster(exfat, node->first))
    {
        return damaged(volume);
    }

    if (node->flags & VFS_NODE_CONTIGUOUS)
    {
        if (!is_cluster(exfat, node->first + index))
        {
            return damaged(volume);
        }

        *cluster = node->first + index;
        return VFS_OK;
    }

    uint32_t current = node->first;
    uint32_t at = 0;

    if (node->cursor_cluster != 0 && index >= node->cursor_index)
    {
        current = node->cursor_cluster;
        at = node->cursor_index;
    }
    else
    {
        node->loop_power = 0;
    }

    while (at < index)
    {
        uint32_t next = 0;
        uint8_t result = read_fat(volume, current, &next);

        if (result != VFS_OK)
        {
            return result;
        }

        if (next == FAT_END_OF_CHAIN)
        {
            return VFS_END;
        }

        if (!is_cluster(exfat, next) || vfs_chain_loops(node, next))
        {
            return damaged(volume);
        }

        current = next;
        at++;
    }

    node->cursor_index = index;
    node->cursor_cluster = current;
    *cluster = current;

    return VFS_OK;
}

// The sector of the byte at position of the node's data
static uint8_t data_sector(struct vfs_volume * volume, struct vfs_node * node, uint64_t position, uint32_t * number)
{
    struct exfat_state * exfat = state(volume);
    uint64_t index = position >> (exfat->cluster_shift + SECTOR_SHIFT);
    uint32_t cluster = 0;

    if (index >= exfat->cluster_count)
    {
        return damaged(volume);
    }

    uint8_t result = cluster_at(volume, node, (uint32_t) index, &cluster);

    if (result != VFS_OK)
    {
        return result;
    }

    *number = cluster_sector(exfat, cluster) +
              ((uint32_t) (position >> SECTOR_SHIFT) & ((1U << exfat->cluster_shift) - 1));
    return VFS_OK;
}

// The bytes of a directory: the root ends with its chain; the others have
// their size
static uint32_t directory_limit(struct vfs_node * directory)
{
    if ((directory->flags & VFS_NODE_ROOT) || directory->size > MAX_DIRECTORY_BYTES)
    {
        return MAX_DIRECTORY_BYTES;
    }

    return (uint32_t) directory->size;
}

// Reads the 32-byte entry at position; VFS_END after the end of the directory
static uint8_t read_entry(struct vfs_volume * volume, struct vfs_node * directory, uint32_t position,
                          uint8_t * entry)
{
    uint32_t number = 0;

    if (position >= directory_limit(directory))
    {
        return VFS_END;
    }

    uint8_t result = data_sector(volume, directory, position, &number);

    if (result != VFS_OK)
    {
        return result;
    }

    const uint8_t * data = get_sector(volume, number, &result);

    if (data == NULL)
    {
        return result;
    }

    fs_copy(entry, data + (position & (BLOCK_SECTOR_SIZE - 1)), ENTRY_SIZE);
    return VFS_OK;
}

// Writes count entries from position, a sector at a time
static uint8_t write_entries(struct vfs_volume * volume, struct vfs_node * directory, uint32_t position,
                             const uint8_t * entries, uint32_t count)
{
    uint32_t done = 0;

    while (done < count)
    {
        uint32_t number = 0;
        uint8_t result = data_sector(volume, directory, position + done * ENTRY_SIZE, &number);

        if (result == VFS_END)
        {
            return damaged(volume);
        }

        if (result != VFS_OK)
        {
            return result;
        }

        result = vfs_read_sector(volume, number, work);

        if (result != VFS_OK)
        {
            return result;
        }

        do
        {
            fs_copy(work + ((position + done * ENTRY_SIZE) & (BLOCK_SECTOR_SIZE - 1)), entries + done * ENTRY_SIZE,
                    ENTRY_SIZE);
            done++;
        } while (done < count && ((position + done * ENTRY_SIZE) & (BLOCK_SECTOR_SIZE - 1)) != 0);

        result = write_sector(volume, number, work);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    return VFS_OK;
}

// Checksums and names

static uint16_t set_checksum(const uint8_t * entries, uint32_t count)
{
    uint16_t checksum = 0;

    for (uint32_t i = 0; i < count * ENTRY_SIZE; i++)
    {
        if (i == 2 || i == 3)
        {
            continue;
        }

        checksum = (uint16_t) (((checksum & 1) ? 0x8000 : 0) + (checksum >> 1) + entries[i]);
    }

    return checksum;
}

static uint32_t add_to_checksum(uint32_t checksum, uint8_t byte)
{
    return ((checksum & 1) ? 0x80000000 : 0) + (checksum >> 1) + byte;
}

static uint16_t upcase(struct vfs_volume * volume, uint16_t character)
{
    struct exfat_state * exfat = state(volume);

    if (!exfat->upcase_valid)
    {
        return (character >= 'a' && character <= 'z') ? (uint16_t) (character - 0x20) : character;
    }

    // Binary search in the volume's sorted pairs
    uint32_t low = exfat->upcase_first;
    uint32_t high = exfat->upcase_first + exfat->upcase_count;

    while (low < high)
    {
        uint32_t middle = low + (high - low) / 2;

        if (upcase_from[middle] == character)
        {
            return upcase_to[middle];
        }

        if (upcase_from[middle] < character)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }

    return character;
}

static uint16_t name_hash(struct vfs_volume * volume, const uint16_t * units, uint32_t count)
{
    uint16_t hash = 0;

    for (uint32_t i = 0; i < count; i++)
    {
        uint16_t character = upcase(volume, units[i]);

        hash = (uint16_t) (((hash & 1) ? 0x8000 : 0) + (hash >> 1) + (character & 0xFF));
        hash = (uint16_t) (((hash & 1) ? 0x8000 : 0) + (hash >> 1) + (character >> 8));
    }

    return hash;
}

static void decode_time(uint32_t timestamp, struct vfs_time * time)
{
    time->year = (uint16_t) (1980 + (timestamp >> 25));
    time->month = (uint8_t) ((timestamp >> 21) & 0x0F);
    time->day = (uint8_t) ((timestamp >> 16) & 0x1F);
    time->hour = (uint8_t) ((timestamp >> 11) & 0x1F);
    time->minute = (uint8_t) ((timestamp >> 5) & 0x3F);
    time->second = (uint8_t) ((timestamp & 0x1F) * 2);

    if (timestamp == 0)
    {
        time->year = 0;
    }
}

static uint32_t encode_time(const struct vfs_time * now)
{
    return ((uint32_t) (now->year - 1980) << 25) | ((uint32_t) now->month << 21) | ((uint32_t) now->day << 16) |
           ((uint32_t) now->hour << 11) | ((uint32_t) now->minute << 5) | (now->second / 2);
}

// Directories

// Reads the entry set from position (its file entry) into set_data and
// checks it. Returns VFS_OK, VFS_ERROR_CORRUPT for a set that is not
// valid (it is skipped), or another error.
static uint8_t read_set(struct vfs_volume * volume, struct vfs_node * directory, uint32_t position,
                        uint32_t * count, uint32_t * name_length)
{
    uint32_t secondary = set_data[1];

    if (secondary < 2 || secondary + 1 > MAX_SET_ENTRIES)
    {
        return VFS_ERROR_CORRUPT;
    }

    for (uint32_t i = 1; i <= secondary; i++)
    {
        uint8_t result = read_entry(volume, directory, position + i * ENTRY_SIZE, set_data + i * ENTRY_SIZE);

        if (result == VFS_END)
        {
            return VFS_ERROR_CORRUPT;
        }

        if (result != VFS_OK)
        {
            return result;
        }
    }

    if (set_checksum(set_data, secondary + 1) != fs_get16(set_data + 2))
    {
        return VFS_ERROR_CORRUPT;
    }

    const uint8_t * stream = set_data + ENTRY_SIZE;
    uint32_t length = stream[3];
    uint32_t name_entries = (length + NAME_UNITS_PER_ENTRY - 1) / NAME_UNITS_PER_ENTRY;

    if (stream[0] != TYPE_STREAM || length == 0 || 1 + name_entries > secondary)
    {
        return VFS_ERROR_CORRUPT;
    }

    for (uint32_t i = 0; i < name_entries; i++)
    {
        const uint8_t * name = set_data + (2 + i) * ENTRY_SIZE;

        if (name[0] != TYPE_NAME)
        {
            return VFS_ERROR_CORRUPT;
        }

        for (uint32_t j = 0; j < NAME_UNITS_PER_ENTRY && i * NAME_UNITS_PER_ENTRY + j < length; j++)
        {
            name_units[i * NAME_UNITS_PER_ENTRY + j] = fs_get16(name + 2 + j * 2);
        }
    }

    // The hash only tells about the name if the up-case table is the volume's
    if (state(volume)->upcase_valid && name_hash(volume, name_units, length) != fs_get16(stream + 4))
    {
        return VFS_ERROR_CORRUPT;
    }

    *count = secondary + 1;
    *name_length = length;
    return VFS_OK;
}

static void fill_entry(struct vfs_volume * volume, struct vfs_node * directory, uint32_t position, uint32_t count,
                       uint32_t name_length, struct vfs_dir_entry * entry)
{
    const uint8_t * file = set_data;
    const uint8_t * stream = set_data + ENTRY_SIZE;

    fs_fill(entry, 0, sizeof(struct vfs_dir_entry));
    fs_utf16_to_utf8(name_units, name_length, entry->name, VFS_NAME_SIZE);

    entry->attributes = (uint8_t) (fs_get16(file + 4) & 0x3F);
    decode_time(fs_get32(file + 12), &entry->modified);

    entry->node.is_directory = (entry->attributes & VFS_ATTRIBUTE_DIRECTORY) != 0;
    entry->node.flags = (stream[1] & FLAG_NO_FAT_CHAIN) ? VFS_NODE_CONTIGUOUS : 0;
    entry->node.first = fs_get32(stream + 20);
    entry->node.size = fs_get64(stream + 24);
    entry->node.valid_size = fs_get64(stream + 8);
    entry->node.parent_first = directory->first;
    entry->node.parent_flags = directory->flags;
    entry->node.parent_size = directory->size;
    entry->node.entry_position = position;
    entry->node.entry_count = (uint8_t) count;

    (void) volume;
}

// The next file entry set from *position
static uint8_t next_set(struct vfs_volume * volume, struct vfs_node * directory, uint32_t * position,
                        struct vfs_dir_entry * entry)
{
    while (1)
    {
        uint32_t at = *position;
        uint8_t result = read_entry(volume, directory, at, set_data);

        if (result != VFS_OK)
        {
            return result;
        }

        if (set_data[0] == TYPE_END)
        {
            return VFS_END;
        }

        *position = at + ENTRY_SIZE;

        // Unused entries, secondary entries without their primary one, and
        // the other primary entries (bitmap, up-case table, label, ...)
        if (set_data[0] != TYPE_FILE)
        {
            continue;
        }

        uint32_t count = 0;
        uint32_t name_length = 0;

        result = read_set(volume, directory, at, &count, &name_length);

        if (result == VFS_ERROR_CORRUPT)
        {
            // A set that is not valid is skipped, from its next entry on
            continue;
        }

        if (result != VFS_OK)
        {
            return result;
        }

        fill_entry(volume, directory, at, count, name_length, entry);
        *position = at + count * ENTRY_SIZE;
        return VFS_OK;
    }
}

static uint8_t exfat_root(struct vfs_volume * volume, struct vfs_node * root)
{
    fs_fill(root, 0, sizeof(struct vfs_node));
    root->is_directory = 1;
    root->flags = VFS_NODE_ROOT;
    root->first = state(volume)->root_cluster;

    return VFS_OK;
}

static uint8_t check_directory(struct vfs_volume * volume, struct vfs_node * directory)
{
    struct exfat_state * exfat = state(volume);

    if (!directory->is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    // A directory other than the root has its size, in whole clusters
    if (!(directory->flags & VFS_NODE_ROOT) &&
        (directory->size == 0 || (directory->size & (cluster_bytes(exfat) - 1)) != 0 ||
         !is_cluster(exfat, directory->first)))
    {
        return damaged(volume);
    }

    return VFS_OK;
}

static uint8_t exfat_read_directory(struct vfs_volume * volume, struct vfs_node * directory, uint32_t * position,
                                    struct vfs_dir_entry * entry)
{
    uint8_t result = check_directory(volume, directory);

    if (result != VFS_OK)
    {
        return result;
    }

    return next_set(volume, directory, position, entry);
}

static uint8_t names_equal(struct vfs_volume * volume, const uint16_t * units_1, const uint16_t * units_2,
                           uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (upcase(volume, units_1[i]) != upcase(volume, units_2[i]))
        {
            return 0;
        }
    }

    return 1;
}

static uint8_t find_name(struct vfs_volume * volume, struct vfs_node * directory, const uint16_t * units,
                         uint32_t count, struct vfs_dir_entry * entry)
{
    uint16_t hash = name_hash(volume, units, count);
    uint32_t position = 0;
    uint8_t result = check_directory(volume, directory);

    if (result != VFS_OK)
    {
        return result;
    }

    while ((result = next_set(volume, directory, &position, entry)) == VFS_OK)
    {
        // name_units has the name of the set just read
        const uint8_t * stream = set_data + ENTRY_SIZE;

        if (stream[3] == count && (!state(volume)->upcase_valid || fs_get16(stream + 4) == hash) &&
            names_equal(volume, name_units, units, count))
        {
            return VFS_OK;
        }
    }

    return (result == VFS_END) ? VFS_ERROR_NOT_FOUND : result;
}

static uint8_t exfat_lookup(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                            uint32_t length, struct vfs_dir_entry * entry)
{
    uint32_t count = fs_utf8_to_utf16(name, length, wanted_units, MAX_NAME_UNITS);

    if (count == FS_INVALID_UNITS || count == 0)
    {
        return VFS_ERROR_NOT_FOUND;
    }

    return find_name(volume, directory, wanted_units, count, entry);
}

static uint8_t exfat_read(struct vfs_volume * volume, struct vfs_node * file, uint64_t offset, void * buffer,
                          uint32_t size, uint32_t * done)
{
    struct exfat_state * exfat = state(volume);
    uint8_t * to = (uint8_t *) buffer;

    *done = 0;

    if (file->is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    if (offset >= file->size)
    {
        return VFS_OK;
    }

    if (size > file->size - offset)
    {
        size = (uint32_t) (file->size - offset);
    }

    if (file->valid_size > file->size || ((file->size - 1) >> (exfat->cluster_shift + SECTOR_SHIFT)) >=
        exfat->cluster_count)
    {
        return damaged(volume);
    }

    while (*done < size)
    {
        uint64_t position = offset + *done;
        uint32_t left = size - *done;

        // The bytes after the valid data length read as zeros
        if (position >= file->valid_size)
        {
            fs_fill(to + *done, 0, left);
            *done = size;
            break;
        }

        if (left > file->valid_size - position)
        {
            left = (uint32_t) (file->valid_size - position);
        }

        uint32_t number = 0;
        uint8_t result = data_sector(volume, file, position, &number);

        if (result == VFS_END)
        {
            return damaged(volume);
        }

        if (result != VFS_OK)
        {
            return result;
        }

        uint32_t in_sector = (uint32_t) position & (BLOCK_SECTOR_SIZE - 1);
        uint32_t in_cluster_left = (1U << exfat->cluster_shift) -
                                   (((uint32_t) position >> SECTOR_SHIFT) & ((1U << exfat->cluster_shift) - 1));

        if (in_sector == 0 && left >= BLOCK_SECTOR_SIZE)
        {
            uint32_t count = left >> SECTOR_SHIFT;

            if (count > in_cluster_left)
            {
                count = in_cluster_left;
            }

            result = vfs_read_sectors(volume, number, count, to + *done);

            if (result != VFS_OK)
            {
                return result;
            }

            *done += count << SECTOR_SHIFT;
            continue;
        }

        result = vfs_read_sector(volume, number, work);

        if (result != VFS_OK)
        {
            return result;
        }

        uint32_t part = BLOCK_SECTOR_SIZE - in_sector;

        if (part > left)
        {
            part = left;
        }

        fs_copy(to + *done, work + in_sector, part);
        *done += part;
    }

    return VFS_OK;
}

// The allocation bitmap

static void bitmap_node(struct vfs_volume * volume, struct vfs_node * node)
{
    fs_fill(node, 0, sizeof(struct vfs_node));
    node->first = state(volume)->bitmap_cluster;
    node->size = state(volume)->bitmap_bytes;
}

static uint8_t bitmap_sector(struct vfs_volume * volume, struct vfs_node * bitmap, uint32_t cluster,
                             uint32_t * number, uint32_t * byte, uint8_t * bit)
{
    uint32_t index = cluster - 2;
    uint32_t offset = index >> 3;
    uint8_t result = data_sector(volume, bitmap, offset, number);

    if (result == VFS_END)
    {
        return damaged(volume);
    }

    *byte = offset & (BLOCK_SECTOR_SIZE - 1);
    *bit = (uint8_t) (1 << (index & 7));
    return result;
}

// Marks count clusters as used or free in the allocation bitmap; a bitmap
// sector is read and written once for the clusters in it that come one
// after another in the list
static uint8_t set_bitmap_bits(struct vfs_volume * volume, const uint32_t * clusters, uint32_t count, uint8_t used)
{
    struct vfs_node bitmap;
    uint32_t loaded = 0xFFFFFFFF;   // The sector in work
    uint8_t result = VFS_OK;

    bitmap_node(volume, &bitmap);

    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t number = 0;
        uint32_t byte = 0;
        uint8_t bit = 0;

        if (!is_cluster(state(volume), clusters[i]))
        {
            return damaged(volume);
        }

        result = bitmap_sector(volume, &bitmap, clusters[i], &number, &byte, &bit);

        if (result != VFS_OK)
        {
            return result;
        }

        if (number != loaded)
        {
            if (loaded != 0xFFFFFFFF)
            {
                result = write_sector(volume, loaded, work);

                if (result != VFS_OK)
                {
                    return result;
                }
            }

            result = vfs_read_sector(volume, number, work);

            if (result != VFS_OK)
            {
                return result;
            }

            loaded = number;
        }

        work[byte] = used ? (uint8_t) (work[byte] | bit) : (uint8_t) (work[byte] & ~bit);
    }

    return (loaded != 0xFFFFFFFF) ? write_sector(volume, loaded, work) : VFS_OK;
}

static uint8_t set_bitmap(struct vfs_volume * volume, uint32_t cluster, uint8_t used)
{
    return set_bitmap_bits(volume, &cluster, 1, used);
}

static uint8_t count_free(struct vfs_volume * volume)
{
    struct exfat_state * exfat = state(volume);
    struct vfs_node bitmap;
    uint32_t free = 0;

    bitmap_node(volume, &bitmap);

    for (uint32_t offset = 0; offset < (exfat->cluster_count + 7) / 8; offset += BLOCK_SECTOR_SIZE)
    {
        uint32_t number = 0;
        uint8_t result = data_sector(volume, &bitmap, offset, &number);

        if (result == VFS_END)
        {
            return damaged(volume);
        }

        if (result != VFS_OK)
        {
            return result;
        }

        const uint8_t * data = get_sector(volume, number, &result);

        if (data == NULL)
        {
            return result;
        }

        for (uint32_t i = 0; i < BLOCK_SECTOR_SIZE; i++)
        {
            for (uint32_t j = 0; j < 8; j++)
            {
                uint32_t index = (offset + i) * 8 + j;

                if (index < exfat->cluster_count && !(data[i] & (1 << j)))
                {
                    free++;
                }
            }
        }
    }

    exfat->free_count = free;
    return VFS_OK;
}

static uint8_t exfat_space(struct vfs_volume * volume, uint64_t * total, uint64_t * free)
{
    struct exfat_state * exfat = state(volume);

    if (exfat->free_count == FS_UNKNOWN_COUNT)
    {
        uint8_t result = count_free(volume);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    *total = (uint64_t) exfat->cluster_count << (exfat->cluster_shift + SECTOR_SHIFT);
    *free = (uint64_t) exfat->free_count << (exfat->cluster_shift + SECTOR_SHIFT);

    return VFS_OK;
}

static uint8_t is_free(struct vfs_volume * volume, uint32_t cluster, uint8_t * free)
{
    struct vfs_node bitmap;
    uint32_t number = 0;
    uint32_t byte = 0;
    uint8_t bit = 0;

    bitmap_node(volume, &bitmap);

    uint8_t result = bitmap_sector(volume, &bitmap, cluster, &number, &byte, &bit);

    if (result != VFS_OK)
    {
        return result;
    }

    const uint8_t * data = get_sector(volume, number, &result);

    if (data == NULL)
    {
        return result;
    }

    *free = !(data[byte] & bit);
    return VFS_OK;
}

static uint8_t find_free_cluster(struct vfs_volume * volume, const uint32_t * skip, uint32_t skip_count,
                                 uint32_t * found)
{
    struct exfat_state * exfat = state(volume);
    uint32_t start = is_cluster(exfat, exfat->next_free) ? exfat->next_free : 2;

    for (uint32_t i = 0; i < exfat->cluster_count; i++)
    {
        uint32_t cluster = 2 + (start - 2 + i) % exfat->cluster_count;
        uint8_t taken = 0;
        uint8_t free = 0;

        for (uint32_t j = 0; j < skip_count; j++)
        {
            taken |= (skip[j] == cluster);
        }

        if (taken)
        {
            continue;
        }

        uint8_t result = is_free(volume, cluster, &free);

        if (result != VFS_OK)
        {
            return result;
        }

        if (free)
        {
            *found = cluster;
            return VFS_OK;
        }
    }

    return VFS_ERROR_DISK_FULL;
}

// Writing

// Sets or clears VolumeDirty in the main boot sector; VolumeFlags is not
// part of the boot checksum. Also keeps PercentInUse up to date.
static uint8_t mark_dirty(struct vfs_volume * volume, uint8_t dirty)
{
    struct exfat_state * exfat = state(volume);
    uint8_t result = vfs_read_sector(volume, 0, work);

    if (result != VFS_OK)
    {
        return result;
    }

    uint16_t flags = fs_get16(work + 106);

    flags = dirty ? (uint16_t) (flags | VOLUME_DIRTY) : (uint16_t) (flags & ~VOLUME_DIRTY);
    fs_put16(work + 106, flags);

    if (!dirty && exfat->free_count != FS_UNKNOWN_COUNT && exfat->cluster_count > 0)
    {
        uint32_t used = exfat->cluster_count - exfat->free_count;
        uint32_t count = exfat->cluster_count;

        // Without a 64-bit division: scale down large counts
        while (count > 0x01000000)
        {
            used >>= 1;
            count >>= 1;
        }

        work[112] = (uint8_t) (used * 100 / count);
    }

    return write_sector(volume, 0, work);
}

static uint8_t zero_cluster(struct vfs_volume * volume, uint32_t cluster)
{
    struct exfat_state * exfat = state(volume);
    uint32_t first = cluster_sector(exfat, cluster);

    fs_fill(work, 0, BLOCK_SECTOR_SIZE);

    for (uint32_t i = 0; i < (1U << exfat->cluster_shift); i++)
    {
        uint8_t result = write_sector(volume, first + i, work);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    return VFS_OK;
}

static uint8_t is_invalid_character(uint16_t character)
{
    switch (character)
    {
        case '"':
        case '*':
        case '/':
        case ':':
        case '<':
        case '>':
        case '?':
        case '\\':
        case '|':
            return 1;
        default:
            return character < 0x20;
    }
}

// Finds count unused entries one after another. Sets *position to the
// first and *grow to the clusters to add at the end of the directory.
static uint8_t find_free_entries(struct vfs_volume * volume, struct vfs_node * directory, uint32_t count,
                                 uint32_t * position, uint32_t * grow)
{
    struct exfat_state * exfat = state(volume);
    uint32_t at = 0;
    uint32_t run_start = 0;
    uint32_t run = 0;
    uint8_t entry[ENTRY_SIZE];

    while (1)
    {
        uint8_t result = read_entry(volume, directory, at, entry);

        if (result == VFS_END)
        {
            break;
        }

        if (result != VFS_OK)
        {
            return result;
        }

        if (!(entry[0] & TYPE_IN_USE))
        {
            if (run == 0)
            {
                run_start = at;
            }

            if (++run == count)
            {
                *position = run_start;
                *grow = 0;
                return VFS_OK;
            }
        }
        else
        {
            run = 0;
        }

        at += ENTRY_SIZE;
    }

    uint32_t bytes = cluster_bytes(exfat);
    uint32_t clusters = ((count - run) * ENTRY_SIZE + bytes - 1) / bytes;

    if (at + clusters * bytes > MAX_DIRECTORY_BYTES || at + clusters * bytes < at)
    {
        return VFS_ERROR_DIRECTORY_FULL;
    }

    *position = (run > 0) ? run_start : at;
    *grow = clusters;
    return VFS_OK;
}

// The number of clusters of a directory node and its last cluster
static uint8_t last_cluster(struct vfs_volume * volume, struct vfs_node * node, uint32_t * last, uint32_t * count)
{
    struct exfat_state * exfat = state(volume);

    if (node->flags & VFS_NODE_CONTIGUOUS)
    {
        *count = (uint32_t) (node->size >> (exfat->cluster_shift + SECTOR_SHIFT));
        *last = node->first + *count - 1;

        return (*count > 0 && is_cluster(exfat, *last)) ? VFS_OK : damaged(volume);
    }

    uint32_t current = node->first;

    if (!is_cluster(exfat, current))
    {
        return damaged(volume);
    }

    for (uint32_t steps = 1; steps <= exfat->cluster_count; steps++)
    {
        uint32_t next = 0;
        uint8_t result = read_fat(volume, current, &next);

        if (result != VFS_OK)
        {
            return result;
        }

        if (next == FAT_END_OF_CHAIN)
        {
            *last = current;
            *count = steps;
            return VFS_OK;
        }

        if (!is_cluster(exfat, next))
        {
            return damaged(volume);
        }

        current = next;
    }

    return damaged(volume);
}

// Changes the stream extension entry of a node in the directory that has
// it: its first cluster (which was old_first), its size and its NoFatChain
// flag. With now, also the file entry's modification time, and its archive
// attribute.
static uint8_t update_stream(struct vfs_volume * volume, struct vfs_node * node, uint32_t old_first,
                             const struct vfs_time * now)
{
    struct vfs_node parent;
    uint32_t count = node->entry_count;

    fs_fill(&parent, 0, sizeof(struct vfs_node));
    parent.is_directory = 1;
    parent.first = node->parent_first;
    parent.flags = node->parent_flags;
    parent.size = node->parent_size;

    if (count < 3 || count > MAX_SET_ENTRIES)
    {
        return damaged(volume);
    }

    for (uint32_t i = 0; i < count; i++)
    {
        uint8_t result = read_entry(volume, &parent, node->entry_position + i * ENTRY_SIZE, new_set + i * ENTRY_SIZE);

        if (result == VFS_END)
        {
            return damaged(volume);
        }

        if (result != VFS_OK)
        {
            return result;
        }
    }

    uint8_t * stream = new_set + ENTRY_SIZE;

    if (new_set[0] != TYPE_FILE || stream[0] != TYPE_STREAM || fs_get32(stream + 20) != old_first)
    {
        return damaged(volume);
    }

    stream[1] = (uint8_t) ((stream[1] & ~FLAG_NO_FAT_CHAIN) |
                           ((node->flags & VFS_NODE_CONTIGUOUS) ? FLAG_NO_FAT_CHAIN : 0));
    fs_put64(stream + 8, node->size);
    fs_put32(stream + 20, node->first);
    fs_put64(stream + 24, node->size);

    if (now != NULL)
    {
        uint32_t timestamp = encode_time(now);

        fs_put16(new_set + 4, (uint16_t) (fs_get16(new_set + 4) | VFS_ATTRIBUTE_ARCHIVE));
        fs_put32(new_set + 12, timestamp);
        fs_put32(new_set + 16, timestamp);
        new_set[21] = (uint8_t) ((now->second & 1) * 100);
    }

    fs_put16(new_set + 2, set_checksum(new_set, count));

    return write_entries(volume, &parent, node->entry_position, new_set, count);
}

// Adds the clusters to the end of the directory
static uint8_t grow_directory(struct vfs_volume * volume, struct vfs_node * directory, const uint32_t * clusters,
                              uint32_t grow)
{
    struct exfat_state * exfat = state(volume);
    uint32_t last = 0;
    uint32_t count = 0;
    uint8_t result = last_cluster(volume, directory, &last, &count);

    if (result != VFS_OK)
    {
        return result;
    }

    for (uint32_t i = 0; i < grow; i++)
    {
        result = zero_cluster(volume, clusters[i]);

        if (result == VFS_OK)
        {
            result = set_bitmap(volume, clusters[i], 1);
        }

        if (result != VFS_OK)
        {
            return result;
        }
    }

    // A contiguous directory stays so if the new clusters follow it
    uint8_t contiguous = (directory->flags & VFS_NODE_CONTIGUOUS) != 0;

    for (uint32_t i = 0; i < grow && contiguous; i++)
    {
        contiguous = (clusters[i] == last + 1 + i);
    }

    if (!contiguous)
    {
        for (uint32_t i = 0; i < grow; i++)
        {
            result = write_fat(volume, clusters[i], (i + 1 < grow) ? clusters[i + 1] : FAT_END_OF_CHAIN);

            if (result != VFS_OK)
            {
                return result;
            }
        }

        // A contiguous directory gets its FAT chain first
        if (directory->flags & VFS_NODE_CONTIGUOUS)
        {
            for (uint32_t i = 0; i + 1 < count; i++)
            {
                result = write_fat(volume, directory->first + i, directory->first + i + 1);

                if (result != VFS_OK)
                {
                    return result;
                }
            }

            directory->flags &= (uint8_t) ~VFS_NODE_CONTIGUOUS;
        }

        result = write_fat(volume, last, clusters[0]);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    directory->cursor_cluster = 0;

    if (directory->flags & VFS_NODE_ROOT)
    {
        return VFS_OK;
    }

    directory->size += (uint64_t) grow * cluster_bytes(exfat);
    directory->valid_size = directory->size;

    return update_stream(volume, directory, directory->first, NULL);
}

// Names may have all characters but these, and may not end with a dot or
// a space, nor start with a space
static uint8_t check_name(const uint16_t * units, uint32_t count)
{
    if (count == FS_INVALID_UNITS || count == 0)
    {
        return VFS_ERROR_INVALID_NAME;
    }

    for (uint32_t i = 0; i < count; i++)
    {
        if (is_invalid_character(units[i]))
        {
            return VFS_ERROR_INVALID_NAME;
        }
    }

    if (units[count - 1] == '.' || units[count - 1] == ' ' || units[0] == ' ')
    {
        return VFS_ERROR_INVALID_NAME;
    }

    return VFS_OK;
}

// The entries of a new file or directory: a file entry with the times and
// the attributes, and a stream extension entry with the clusters and size
static void new_entries_of(uint8_t * file, uint8_t * stream, uint16_t attributes, uint32_t first, uint64_t size,
                           const struct vfs_time * now)
{
    uint32_t timestamp = encode_time(now);

    fs_fill(file, 0, ENTRY_SIZE);
    fs_fill(stream, 0, ENTRY_SIZE);
    fs_put16(file + 4, attributes);
    fs_put32(file + 8, timestamp);
    fs_put32(file + 12, timestamp);
    fs_put32(file + 16, timestamp);
    file[20] = (uint8_t) ((now->second & 1) * 100);
    file[21] = file[20];

    stream[1] = FLAG_ALLOCATION_POSSIBLE;
    fs_put64(stream + 8, size);
    fs_put32(stream + 20, first);
    fs_put64(stream + 24, size);
}

// Makes an entry set in entry_set from a file entry and a stream extension
// entry, with the name in wanted_units; returns its number of entries
static uint32_t build_set(struct vfs_volume * volume, const uint8_t * file, const uint8_t * stream, uint32_t count)
{
    uint32_t name_entries = (count + NAME_UNITS_PER_ENTRY - 1) / NAME_UNITS_PER_ENTRY;
    uint32_t set_count = 2 + name_entries;

    fs_fill(entry_set, 0, set_count * ENTRY_SIZE);
    fs_copy(entry_set, file, ENTRY_SIZE);
    fs_copy(entry_set + ENTRY_SIZE, stream, ENTRY_SIZE);

    entry_set[0] = TYPE_FILE;
    entry_set[1] = (uint8_t) (set_count - 1);
    entry_set[ENTRY_SIZE] = TYPE_STREAM;
    entry_set[ENTRY_SIZE + 3] = (uint8_t) count;
    fs_put16(entry_set + ENTRY_SIZE + 4, name_hash(volume, wanted_units, count));

    for (uint32_t i = 0; i < name_entries; i++)
    {
        uint8_t * entry = entry_set + (2 + i) * ENTRY_SIZE;

        entry[0] = TYPE_NAME;

        for (uint32_t j = 0; j < NAME_UNITS_PER_ENTRY && i * NAME_UNITS_PER_ENTRY + j < count; j++)
        {
            fs_put16(entry + 2 + j * 2, wanted_units[i * NAME_UNITS_PER_ENTRY + j]);
        }
    }

    fs_put16(entry_set + 2, set_checksum(entry_set, set_count));
    return set_count;
}

// Where a new entry set goes in a directory
struct set_place
{
    uint32_t position;
    uint32_t grow;                         // Clusters that the directory grows by
    uint32_t clusters[MAX_SET_ENTRIES];
};

// Finds room for count entries in the directory, and the clusters that it
// grows by, after checking its clusters; also makes sure that the free
// count is known. Nothing is written.
static uint8_t plan_set(struct vfs_volume * volume, struct vfs_node * directory, uint32_t count,
                        struct set_place * place)
{
    struct exfat_state * exfat = state(volume);
    uint32_t last = 0;
    uint32_t clusters = 0;
    uint8_t result = last_cluster(volume, directory, &last, &clusters);

    if (result == VFS_OK && !(directory->flags & VFS_NODE_ROOT) &&
        (uint64_t) clusters * cluster_bytes(exfat) < directory->size)
    {
        result = damaged(volume);
    }

    if (result == VFS_OK)
    {
        result = find_free_entries(volume, directory, count, &place->position, &place->grow);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    if (place->grow > MAX_SET_ENTRIES)
    {
        return VFS_ERROR_DIRECTORY_FULL;
    }

    // After the directory's last cluster if they are free, so that a
    // contiguous directory stays so
    if (place->grow > 0 && (directory->flags & VFS_NODE_CONTIGUOUS))
    {
        exfat->next_free = last + 1;
    }

    for (uint32_t i = 0; i < place->grow; i++)
    {
        result = find_free_cluster(volume, place->clusters, i, &place->clusters[i]);

        if (result != VFS_OK)
        {
            return result;
        }

        exfat->next_free = place->clusters[i] + 1;
    }

    if (exfat->free_count == FS_UNKNOWN_COUNT)
    {
        result = count_free(volume);
    }

    return result;
}

// Grows the directory as planned, then writes the set of count entries in
// entry_set: its secondary entries first, so that the set is not there for
// a reader until its file entry is written
static uint8_t write_set(struct vfs_volume * volume, struct vfs_node * directory, struct set_place * place,
                         uint32_t count)
{
    struct exfat_state * exfat = state(volume);
    uint8_t result = VFS_OK;

    if (place->grow > 0)
    {
        result = grow_directory(volume, directory, place->clusters, place->grow);

        if (result != VFS_OK)
        {
            return result;
        }

        exfat->free_count -= place->grow;
    }

    result = write_entries(volume, directory, place->position + ENTRY_SIZE, entry_set + ENTRY_SIZE, count - 1);

    if (result == VFS_OK)
    {
        result = write_entries(volume, directory, place->position, entry_set, 1);
    }

    return result;
}

// Checks a new name, which is converted into wanted_units, and that the
// directory does not have it yet; *count is its number of units
static uint8_t check_new_name(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                              uint32_t length, uint32_t * count)
{
    uint8_t result = check_directory(volume, directory);

    *count = fs_utf8_to_utf16(name, length, wanted_units, MAX_NAME_UNITS);

    if (result == VFS_OK)
    {
        result = check_name(wanted_units, *count);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    result = find_name(volume, directory, wanted_units, *count, &scratch_entry);

    if (result == VFS_OK)
    {
        return VFS_ERROR_EXISTS;
    }

    return (result == VFS_ERROR_NOT_FOUND) ? VFS_OK : result;
}

static uint8_t exfat_make_directory(struct vfs_volume * volume, struct vfs_node * parent, const char * name,
                                    uint32_t length)
{
    struct exfat_state * exfat = state(volume);
    struct set_place place;
    uint32_t count = 0;
    uint8_t result = check_new_name(volume, parent, name, length, &count);

    if (result != VFS_OK)
    {
        return result;
    }

    uint32_t set_count = 2 + (count + NAME_UNITS_PER_ENTRY - 1) / NAME_UNITS_PER_ENTRY;
    uint32_t directory_cluster = 0;

    // The clusters that the parent grows by, then the new directory's
    result = plan_set(volume, parent, set_count, &place);

    if (result == VFS_OK)
    {
        result = find_free_cluster(volume, place.clusters, place.grow, &directory_cluster);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    struct vfs_time now;
    vfs_now(&now);

    // From here on the volume is changed: VolumeDirty is set first, and the
    // new clusters are marked as used before anything points to them
    result = mark_dirty(volume, 1);

    if (result != VFS_OK)
    {
        return result;
    }

    result = zero_cluster(volume, directory_cluster);

    if (result == VFS_OK)
    {
        result = write_fat(volume, directory_cluster, FAT_END_OF_CHAIN);
    }

    if (result == VFS_OK)
    {
        result = set_bitmap(volume, directory_cluster, 1);
    }

    if (result == VFS_OK)
    {
        uint8_t file[ENTRY_SIZE];
        uint8_t stream[ENTRY_SIZE];

        exfat->free_count--;
        new_entries_of(file, stream, VFS_ATTRIBUTE_DIRECTORY, directory_cluster, cluster_bytes(exfat), &now);
        result = write_set(volume, parent, &place, build_set(volume, file, stream, count));
    }

    if (result != VFS_OK)
    {
        return result;
    }

    exfat->next_free = directory_cluster + 1;

    return mark_dirty(volume, 0);
}

// Frees count clusters from cluster: clusters one after another, or along
// the FAT chain, where the end of the chain also stops it. They are added
// to the free count.
static uint8_t free_clusters(struct vfs_volume * volume, uint32_t cluster, uint32_t count, uint8_t contiguous)
{
    struct exfat_state * exfat = state(volume);
    uint32_t done = 0;

    while (done < count && cluster != FAT_END_OF_CHAIN)
    {
        uint32_t taken = 0;

        // Each cluster's next one is read before it is freed
        while (done + taken < count && cluster != FAT_END_OF_CHAIN && taken < BATCH_CLUSTERS)
        {
            if (!is_cluster(exfat, cluster))
            {
                return damaged(volume);
            }

            batch[taken] = cluster;
            batch_values[taken] = 0;
            taken++;

            if (contiguous)
            {
                cluster++;
            }
            else
            {
                uint8_t result = read_fat(volume, cluster, &cluster);

                if (result != VFS_OK)
                {
                    return result;
                }
            }
        }

        uint8_t result = contiguous ? VFS_OK : write_fat_entries(volume, batch, batch_values, taken);

        if (result == VFS_OK)
        {
            result = set_bitmap_bits(volume, batch, taken, 0);
        }

        if (result != VFS_OK)
        {
            return result;
        }

        done += taken;
        exfat->free_count += taken;
    }

    return VFS_OK;
}

// Removes the entry set of the node from the parent, then frees its count
// clusters
static uint8_t remove_set(struct vfs_volume * volume, struct vfs_node * parent, struct vfs_node * node,
                          uint32_t count)
{
    struct exfat_state * exfat = state(volume);
    uint8_t result = VFS_OK;

    if (exfat->free_count == FS_UNKNOWN_COUNT)
    {
        result = count_free(volume);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    result = mark_dirty(volume, 1);

    if (result != VFS_OK)
    {
        return result;
    }

    // The file entry first, so that the set is gone at once; then its
    // secondary entries
    for (uint32_t i = 0; i < node->entry_count && result == VFS_OK; i++)
    {
        uint8_t data[ENTRY_SIZE];

        result = read_entry(volume, parent, node->entry_position + i * ENTRY_SIZE, data);

        if (result == VFS_OK)
        {
            data[0] &= (uint8_t) ~TYPE_IN_USE;
            result = write_entries(volume, parent, node->entry_position + i * ENTRY_SIZE, data, 1);
        }
    }

    // Then the clusters are freed
    if (result == VFS_OK && count > 0)
    {
        result = free_clusters(volume, node->first, count, (node->flags & VFS_NODE_CONTIGUOUS) != 0);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    return mark_dirty(volume, 0);
}

static uint8_t exfat_remove_directory(struct vfs_volume * volume, struct vfs_node * parent,
                                      struct vfs_dir_entry * entry)
{
    struct exfat_state * exfat = state(volume);
    struct vfs_node directory = entry->node;
    uint32_t position = 0;
    uint8_t result = check_directory(volume, &directory);

    if (result != VFS_OK)
    {
        return result;
    }

    result = next_set(volume, &directory, &position, &scratch_entry);

    if (result == VFS_OK)
    {
        return VFS_ERROR_NOT_EMPTY;
    }

    if (result != VFS_END)
    {
        return result;
    }

    // The clusters must be right before any of them is freed
    uint32_t last = 0;
    uint32_t count = 0;

    result = last_cluster(volume, &directory, &last, &count);

    if (result != VFS_OK)
    {
        return result;
    }

    if ((uint64_t) count * cluster_bytes(exfat) < directory.size)
    {
        return damaged(volume);
    }

    uint32_t parent_last = 0;
    uint32_t parent_clusters = 0;

    result = last_cluster(volume, parent, &parent_last, &parent_clusters);

    if (result != VFS_OK)
    {
        return result;
    }

    return remove_set(volume, parent, &directory, count);
}

// Files

// Reads the entry set of the node into old_set, and checks that it is
// still the node's, with first as its first cluster
static uint8_t read_node_set(struct vfs_volume * volume, struct vfs_node * node, uint32_t first)
{
    struct vfs_node parent;
    uint32_t count = node->entry_count;

    fs_fill(&parent, 0, sizeof(struct vfs_node));
    parent.is_directory = 1;
    parent.first = node->parent_first;
    parent.flags = node->parent_flags;
    parent.size = node->parent_size;

    if (count < 3 || count > MAX_SET_ENTRIES)
    {
        return damaged(volume);
    }

    for (uint32_t i = 0; i < count; i++)
    {
        uint8_t result = read_entry(volume, &parent, node->entry_position + i * ENTRY_SIZE, old_set + i * ENTRY_SIZE);

        if (result == VFS_END)
        {
            return damaged(volume);
        }

        if (result != VFS_OK)
        {
            return result;
        }
    }

    const uint8_t * stream = old_set + ENTRY_SIZE;

    if (old_set[0] != TYPE_FILE || old_set[1] != count - 1 || stream[0] != TYPE_STREAM ||
        fs_get32(stream + 20) != first || set_checksum(old_set, count) != fs_get16(old_set + 2) ||
        ((fs_get16(old_set + 4) & VFS_ATTRIBUTE_DIRECTORY) != 0) != (node->is_directory != 0))
    {
        return damaged(volume);
    }

    return VFS_OK;
}

// The number of clusters of a file, after checking them
static uint8_t file_clusters(struct vfs_volume * volume, struct vfs_node * file, uint32_t * count)
{
    struct exfat_state * exfat = state(volume);
    uint32_t cluster_bits = exfat->cluster_shift + SECTOR_SHIFT;
    uint64_t needed = (file->size == 0) ? 0 : ((file->size - 1) >> cluster_bits) + 1;
    uint32_t last = 0;

    *count = 0;

    if (file->first == 0)
    {
        return (file->size == 0) ? VFS_OK : damaged(volume);
    }

    if (needed > exfat->cluster_count || !is_cluster(exfat, file->first))
    {
        return damaged(volume);
    }

    if (file->flags & VFS_NODE_CONTIGUOUS)
    {
        *count = (uint32_t) needed;
        return (needed == 0 || is_cluster(exfat, file->first + *count - 1)) ? VFS_OK : damaged(volume);
    }

    // A chain, which must be long enough for the size
    uint8_t result = last_cluster(volume, file, &last, count);

    if (result == VFS_OK && *count < needed)
    {
        result = damaged(volume);
    }

    return result;
}

static uint8_t exfat_create_file(struct vfs_volume * volume, struct vfs_node * parent, const char * name,
                                 uint32_t length, struct vfs_dir_entry * entry)
{
    struct set_place place;
    uint32_t count = 0;
    uint8_t result = check_new_name(volume, parent, name, length, &count);

    if (result != VFS_OK)
    {
        return result;
    }

    uint32_t set_count = 2 + (count + NAME_UNITS_PER_ENTRY - 1) / NAME_UNITS_PER_ENTRY;

    result = plan_set(volume, parent, set_count, &place);

    if (result != VFS_OK)
    {
        return result;
    }

    struct vfs_time now;
    uint8_t file[ENTRY_SIZE];
    uint8_t stream[ENTRY_SIZE];

    vfs_now(&now);
    result = mark_dirty(volume, 1);

    if (result != VFS_OK)
    {
        return result;
    }

    // No clusters yet: an empty file has cluster 0
    new_entries_of(file, stream, VFS_ATTRIBUTE_ARCHIVE, 0, 0, &now);
    result = write_set(volume, parent, &place, build_set(volume, file, stream, count));

    if (result == VFS_OK)
    {
        result = mark_dirty(volume, 0);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    fs_fill(entry, 0, sizeof(struct vfs_dir_entry));
    fs_copy(entry->name, name, length);
    entry->name[length] = '\0';
    entry->attributes = VFS_ATTRIBUTE_ARCHIVE;
    entry->modified = now;
    entry->node.parent_first = parent->first;
    entry->node.parent_flags = parent->flags;
    entry->node.parent_size = parent->size;
    entry->node.entry_position = place.position;
    entry->node.entry_count = (uint8_t) set_count;

    return VFS_OK;
}

static uint8_t exfat_write(struct vfs_volume * volume, struct vfs_node * file, const void * buffer, uint32_t size)
{
    struct exfat_state * exfat = state(volume);
    const uint8_t * from = (const uint8_t *) buffer;
    uint32_t cluster_bits = exfat->cluster_shift + SECTOR_SHIFT;
    uint32_t cluster_size = 1U << cluster_bits;

    if (file->is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    if (size == 0)
    {
        return VFS_OK;
    }

    // Bytes are added after the valid data only
    if (file->valid_size != file->size)
    {
        return VFS_ERROR_UNSUPPORTED;
    }

    uint64_t old_size = file->size;
    uint32_t old_first = file->first;
    uint64_t clusters = (old_size == 0) ? 0 : ((old_size - 1) >> cluster_bits) + 1;
    uint32_t allocated = (uint32_t) clusters;
    uint32_t last = 0;
    uint8_t result = read_node_set(volume, file, old_first);

    if (result != VFS_OK)
    {
        return result;
    }

    // Exactly the clusters that the size needs: one after another, or a
    // chain that ends there (found from the cursor of the last write)
    if ((allocated == 0 && file->first != 0) || clusters > exfat->cluster_count)
    {
        return damaged(volume);
    }

    if (allocated > 0 && (file->flags & VFS_NODE_CONTIGUOUS))
    {
        last = file->first + allocated - 1;

        if (!is_cluster(exfat, file->first) || !is_cluster(exfat, last))
        {
            return damaged(volume);
        }
    }
    else if (allocated > 0)
    {
        uint32_t next = 0;

        result = cluster_at(volume, file, allocated - 1, &last);

        if (result == VFS_OK)
        {
            result = read_fat(volume, last, &next);
        }

        if (result == VFS_END || (result == VFS_OK && next != FAT_END_OF_CHAIN))
        {
            return damaged(volume);
        }
    }

    if (result == VFS_OK && exfat->free_count == FS_UNKNOWN_COUNT)
    {
        result = count_free(volume);
    }

    if (result == VFS_OK)
    {
        result = mark_dirty(volume, 1);
    }

    // The file gets a FAT chain: a contiguous one gets it for the clusters
    // it has
    if (result == VFS_OK && (file->flags & VFS_NODE_CONTIGUOUS))
    {
        for (uint32_t done = 0; done < allocated && result == VFS_OK;)
        {
            uint32_t taken = 0;

            while (done + taken < allocated && taken < BATCH_CLUSTERS)
            {
                uint32_t cluster = file->first + done + taken;

                batch[taken] = cluster;
                batch_values[taken] = (done + taken + 1 < allocated) ? cluster + 1 : FAT_END_OF_CHAIN;
                taken++;
            }

            result = write_fat_entries(volume, batch, batch_values, taken);
            done += taken;
        }

        file->cursor_cluster = 0;
    }

    if (result != VFS_OK)
    {
        return result;
    }

    file->flags &= (uint8_t) ~VFS_NODE_CONTIGUOUS;

    uint32_t done = 0;

    while (result == VFS_OK && done < size)
    {
        uint64_t position = old_size + done;
        uint32_t index = (uint32_t) (position >> cluster_bits);

        if (index >= allocated)
        {
            // New clusters for the rest, as many as one batch takes: marked
            // as used, then linked to each other and to the file's end
            uint32_t needed = (uint32_t) (((old_size + size - 1) >> cluster_bits) + 1 - allocated);
            uint32_t count = 0;

            if (needed > BATCH_CLUSTERS)
            {
                needed = BATCH_CLUSTERS;
            }

            while (count < needed)
            {
                result = find_free_cluster(volume, batch, count, &batch[count]);

                if (result != VFS_OK)
                {
                    break;
                }

                exfat->next_free = batch[count] + 1;
                count++;
            }

            // The disk is full after count clusters: they are used first
            if (count == 0 || (result != VFS_OK && result != VFS_ERROR_DISK_FULL))
            {
                break;
            }

            uint32_t links = count;

            for (uint32_t i = 0; i < count; i++)
            {
                batch_values[i] = (i + 1 < count) ? batch[i + 1] : FAT_END_OF_CHAIN;
            }

            if (allocated > 0)
            {
                batch[links] = last;
                batch_values[links] = batch[0];
                links++;
            }

            result = set_bitmap_bits(volume, batch, count, 1);

            if (result == VFS_OK)
            {
                exfat->free_count = (exfat->free_count > count) ? exfat->free_count - count : 0;
                result = write_fat_entries(volume, batch, batch_values, links);
            }

            if (result != VFS_OK)
            {
                break;
            }

            if (allocated == 0)
            {
                file->first = batch[0];
                file->cursor_cluster = 0;
            }

            last = batch[count - 1];
            allocated += count;
        }

        uint32_t sector = 0;

        result = data_sector(volume, file, position, &sector);

        if (result == VFS_END)
        {
            result = damaged(volume);
        }

        if (result != VFS_OK)
        {
            break;
        }

        uint32_t in_cluster = (uint32_t) position & (cluster_size - 1);
        uint32_t in_sector = (uint32_t) position & (BLOCK_SECTOR_SIZE - 1);
        uint32_t part = size - done;

        if (part > cluster_size - in_cluster)
        {
            part = cluster_size - in_cluster;
        }

        if (in_sector == 0 && part >= BLOCK_SECTOR_SIZE)
        {
            part &= ~(uint32_t) (BLOCK_SECTOR_SIZE - 1);
            result = write_sectors(volume, sector, part >> SECTOR_SHIFT, from + done);
        }
        else
        {
            if (part > BLOCK_SECTOR_SIZE - in_sector)
            {
                part = BLOCK_SECTOR_SIZE - in_sector;
            }

            if (in_sector != 0)
            {
                result = vfs_read_sector(volume, sector, work);
            }
            else
            {
                fs_fill(work, 0, BLOCK_SECTOR_SIZE);
            }

            if (result == VFS_OK)
            {
                fs_copy(work + in_sector, from + done, part);
                result = write_sector(volume, sector, work);
            }
        }

        if (result == VFS_OK)
        {
            done += part;
            file->size = old_size + done;
            file->valid_size = file->size;
        }
    }

    // Clusters that got no data after an error leave the chain
    uint8_t final = VFS_OK;
    uint32_t keep = (file->size == 0) ? 0 : (uint32_t) ((file->size - 1) >> cluster_bits) + 1;

    if (allocated > keep)
    {
        uint32_t cut = 0;

        if (keep == 0)
        {
            cut = file->first;
            file->first = 0;
            file->cursor_cluster = 0;
        }
        else
        {
            uint32_t end = 0;

            final = cluster_at(volume, file, keep - 1, &end);

            if (final == VFS_OK)
            {
                final = read_fat(volume, end, &cut);
            }

            if (final == VFS_OK)
            {
                final = write_fat(volume, end, FAT_END_OF_CHAIN);
            }
        }

        if (final == VFS_OK)
        {
            final = free_clusters(volume, cut, allocated - keep, 0);
        }
    }

    // The set gets the first cluster, the size and the time
    if (final == VFS_OK)
    {
        struct vfs_time now;

        vfs_now(&now);
        final = update_stream(volume, file, old_first, &now);
    }

    if (final == VFS_OK)
    {
        final = mark_dirty(volume, 0);
    }

    return (result != VFS_OK) ? result : final;
}

static uint8_t exfat_remove_file(struct vfs_volume * volume, struct vfs_node * parent, struct vfs_dir_entry * entry)
{
    struct vfs_node file = entry->node;
    uint32_t count = 0;

    if (file.is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    // The set must still be the file's, and its clusters right
    uint8_t result = read_node_set(volume, &file, file.first);

    if (result == VFS_OK)
    {
        result = file_clusters(volume, &file, &count);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    return remove_set(volume, parent, &file, count);
}

static uint8_t exfat_rename(struct vfs_volume * volume, struct vfs_node * parent, struct vfs_dir_entry * entry,
                            struct vfs_node * new_parent, const char * name, uint32_t length)
{
    struct set_place place;
    struct vfs_node node = entry->node;
    uint32_t count = fs_utf8_to_utf16(name, length, wanted_units, MAX_NAME_UNITS);
    uint8_t result = check_name(wanted_units, count);

    if (result == VFS_OK)
    {
        result = check_directory(volume, new_parent);
    }

    // The new set is a copy of the old one with the new name
    if (result == VFS_OK)
    {
        result = read_node_set(volume, &node, node.first);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    uint32_t set_count = build_set(volume, old_set, old_set + ENTRY_SIZE, count);

    result = plan_set(volume, new_parent, set_count, &place);

    if (result == VFS_OK && new_parent != parent)
    {
        uint32_t last = 0;
        uint32_t clusters = 0;

        result = last_cluster(volume, parent, &last, &clusters);
    }

    if (result == VFS_OK)
    {
        result = mark_dirty(volume, 1);
    }

    // The new set first, then the old one is marked as unused, its file
    // entry first
    if (result == VFS_OK)
    {
        result = write_set(volume, new_parent, &place, set_count);
    }

    for (uint32_t i = 0; i < node.entry_count && result == VFS_OK; i++)
    {
        uint8_t data[ENTRY_SIZE];

        result = read_entry(volume, parent, node.entry_position + i * ENTRY_SIZE, data);

        if (result == VFS_OK)
        {
            data[0] &= (uint8_t) ~TYPE_IN_USE;
            result = write_entries(volume, parent, node.entry_position + i * ENTRY_SIZE, data, 1);
        }
    }

    if (result != VFS_OK)
    {
        return result;
    }

    return mark_dirty(volume, 0);
}

static const struct vfs_operations exfat_operations = {
    .root = exfat_root,
    .read_directory = exfat_read_directory,
    .lookup = exfat_lookup,
    .read = exfat_read,
    .make_directory = exfat_make_directory,
    .remove_directory = exfat_remove_directory,
    .space = exfat_space,
    .create_file = exfat_create_file,
    .write = exfat_write,
    .remove_file = exfat_remove_file,
    .rename = exfat_rename,
};

// Mounting

// Checks the boot checksum of the boot region from first: the checksum of
// its first 11 sectors must fill its 12th sector
static uint8_t check_boot_region(struct vfs_volume * volume, uint32_t first, uint8_t sector_shift, uint8_t * valid)
{
    uint32_t checksum = 0;
    uint32_t device_sectors = 1U << sector_shift;

    *valid = 0;

    for (uint32_t i = 0; i < 11 * device_sectors; i++)
    {
        uint8_t result = vfs_read_sector(volume, first + i, work);

        if (result != VFS_OK)
        {
            return result;
        }

        for (uint32_t j = 0; j < BLOCK_SECTOR_SIZE; j++)
        {
            if (i == 0 && (j == 106 || j == 107 || j == 112))
            {
                continue;
            }

            checksum = add_to_checksum(checksum, work[j]);
        }
    }

    for (uint32_t i = 0; i < device_sectors; i++)
    {
        uint8_t result = vfs_read_sector(volume, first + 11 * device_sectors + i, work);

        if (result != VFS_OK)
        {
            return result;
        }

        for (uint32_t j = 0; j < BLOCK_SECTOR_SIZE; j += 4)
        {
            if (fs_get32(work + j) != checksum)
            {
                return VFS_OK;
            }
        }
    }

    *valid = 1;
    return VFS_OK;
}

// Checks the fields of a boot sector and fills the state from them
static uint8_t read_boot_sector(struct vfs_volume * volume, const uint8_t * boot)
{
    struct exfat_state * exfat = state(volume);

    if (!fs_equal(boot + 3, "EXFAT   ", 8) || boot[510] != 0x55 || boot[511] != 0xAA)
    {
        return VFS_ERROR_NO_FILE_SYSTEM;
    }

    for (uint32_t i = 11; i < 64; i++)
    {
        if (boot[i] != 0)
        {
            return VFS_ERROR_CORRUPT;
        }
    }

    uint64_t volume_length = fs_get64(boot + 72);
    uint32_t fat_offset = fs_get32(boot + 80);
    uint32_t fat_length = fs_get32(boot + 84);
    uint32_t heap_offset = fs_get32(boot + 88);
    uint32_t cluster_count = fs_get32(boot + 92);
    uint32_t root_cluster = fs_get32(boot + 96);
    uint16_t revision = fs_get16(boot + 104);
    uint8_t bytes_shift = boot[108];
    uint8_t cluster_shift = boot[109];
    uint8_t fat_count = boot[110];

    if (bytes_shift < 9 || bytes_shift > 12 || cluster_shift > 25 - bytes_shift || (fat_count != 1 && fat_count != 2) ||
        (revision >> 8) != 1)
    {
        return VFS_ERROR_CORRUPT;
    }

    uint8_t sector_shift = (uint8_t) (bytes_shift - 9);

    // The parts follow each other in the volume, and the volume is in its
    // partition
    if (fat_offset < 24 || heap_offset < fat_offset + (uint64_t) fat_length * fat_count ||
        ((uint64_t) fat_length << bytes_shift) < ((uint64_t) cluster_count + 2) * 4 ||
        heap_offset + ((uint64_t) cluster_count << cluster_shift) > volume_length ||
        (volume_length << sector_shift) > volume->partition.count || cluster_count == 0)
    {
        return VFS_ERROR_CORRUPT;
    }

    fs_fill(exfat, 0, sizeof(struct exfat_state));
    exfat->cluster_shift = (uint8_t) (sector_shift + cluster_shift);
    exfat->fat_shift = bytes_shift;
    exfat->fat_count = fat_count;
    exfat->volume_flags = fs_get16(boot + 106);
    exfat->fat_sectors = fat_length << sector_shift;
    exfat->fat_start = fat_offset << sector_shift;
    exfat->heap_start = heap_offset << sector_shift;
    exfat->cluster_count = cluster_count;
    exfat->root_cluster = root_cluster;
    exfat->free_count = FS_UNKNOWN_COUNT;
    exfat->next_free = 2;

    // TexFAT: the second FAT may be the active one
    if (exfat->volume_flags & VOLUME_ACTIVE_FAT)
    {
        exfat->fat_start += exfat->fat_sectors;
    }

    if (!is_cluster(exfat, root_cluster))
    {
        return VFS_ERROR_CORRUPT;
    }

    return VFS_OK;
}

// Reads the up-case table into the pool; returns 0 if it is not usable
static uint8_t read_upcase_table(struct vfs_volume * volume, uint32_t first, uint64_t length, uint32_t checksum)
{
    struct exfat_state * exfat = state(volume);
    struct vfs_node table;
    uint32_t sum = 0;
    uint32_t character = 0;
    uint32_t pairs = 0;
    uint8_t skip_next = 0;
    struct upcase_slice * slice = NULL;

    for (uint32_t i = 0; i < VFS_MAX_VOLUMES && slice == NULL; i++)
    {
        if (slices[i].volume == volume)
        {
            slice = &slices[i];
        }
    }

    for (uint32_t i = 0; i < VFS_MAX_VOLUMES && slice == NULL; i++)
    {
        if (slices[i].volume == NULL)
        {
            slice = &slices[i];
            slice->volume = volume;
            slice->first = upcase_used;
            slice->capacity = 0;
        }
    }

    if (slice == NULL)
    {
        return 0;
    }

    // The last part of the pool can grow
    if (slice->first + slice->capacity == upcase_used)
    {
        slice->capacity = UPCASE_POOL_SIZE - slice->first;
    }

    uint32_t start = slice->first;

    // A table of up to 64 K characters, compressed or not
    if (length == 0 || length > 2 * 65536 || (length & 1) || !is_cluster(exfat, first))
    {
        return 0;
    }

    fs_fill(&table, 0, sizeof(struct vfs_node));
    table.first = first;

    for (uint32_t offset = 0; offset < length; offset += 2)
    {
        uint32_t number = 0;
        uint8_t result = data_sector(volume, &table, offset, &number);

        if (result != VFS_OK)
        {
            return 0;
        }

        const uint8_t * data = get_sector(volume, number, &result);

        if (data == NULL)
        {
            return 0;
        }

        uint32_t in_sector = offset & (BLOCK_SECTOR_SIZE - 1);
        uint16_t unit = fs_get16(data + in_sector);

        sum = add_to_checksum(sum, data[in_sector]);
        sum = add_to_checksum(sum, data[in_sector + 1]);

        if (skip_next)
        {
            // The number of characters that map to themselves
            character += unit;
            skip_next = 0;
            continue;
        }

        if (unit == 0xFFFF && offset + 2 < length)
        {
            skip_next = 1;
            continue;
        }

        if (character < 0x10000 && unit != character)
        {
            if (pairs >= slice->capacity)
            {
                return 0;
            }

            // The pairs must come in order for the binary search
            upcase_from[start + pairs] = (uint16_t) character;
            upcase_to[start + pairs] = unit;
            pairs++;
        }

        character++;
    }

    if (sum != checksum)
    {
        return 0;
    }

    exfat->upcase_first = start;
    exfat->upcase_count = pairs;

    if (start + slice->capacity == UPCASE_POOL_SIZE)
    {
        slice->capacity = pairs;
        upcase_used = start + pairs;
    }

    return 1;
}

// Reads the bitmap, up-case table and label entries of the root directory
static uint8_t read_root_entries(struct vfs_volume * volume)
{
    struct exfat_state * exfat = state(volume);
    struct vfs_node root;
    uint8_t entry[ENTRY_SIZE];
    uint8_t bitmap_found = 0;
    uint8_t upcase_found = 0;
    uint32_t upcase_first = 0;
    uint64_t upcase_length = 0;
    uint32_t upcase_checksum = 0;

    exfat_root(volume, &root);

    for (uint32_t position = 0;; position += ENTRY_SIZE)
    {
        uint8_t result = read_entry(volume, &root, position, entry);

        if (result == VFS_END)
        {
            break;
        }

        if (result != VFS_OK)
        {
            return result;
        }

        if (entry[0] == TYPE_END)
        {
            break;
        }

        // With two FATs, there is a bitmap for each; bit 0 of its flags
        // tells which FAT it belongs to
        if (entry[0] == TYPE_BITMAP && !bitmap_found &&
            (entry[1] & 1) == ((exfat->volume_flags & VOLUME_ACTIVE_FAT) ? 1 : 0))
        {
            exfat->bitmap_cluster = fs_get32(entry + 20);
            uint64_t length = fs_get64(entry + 24);

            if (!is_cluster(exfat, exfat->bitmap_cluster) || length < (exfat->cluster_count + 7) / 8 ||
                length > 0xFFFFFFFF)
            {
                return VFS_ERROR_CORRUPT;
            }

            exfat->bitmap_bytes = (uint32_t) length;
            bitmap_found = 1;
        }
        else if (entry[0] == TYPE_UPCASE && !upcase_found)
        {
            upcase_checksum = fs_get32(entry + 4);
            upcase_first = fs_get32(entry + 20);
            upcase_length = fs_get64(entry + 24);
            upcase_found = 1;
        }
        else if (entry[0] == TYPE_LABEL && volume->label[0] == '\0')
        {
            uint16_t units[11];
            uint8_t count = entry[1];

            if (count > 11)
            {
                count = 11;
            }

            for (uint8_t i = 0; i < count; i++)
            {
                units[i] = fs_get16(entry + 2 + i * 2);
            }

            fs_utf16_to_utf8(units, count, volume->label, VFS_LABEL_SIZE);
        }
    }

    if (!bitmap_found)
    {
        return VFS_ERROR_CORRUPT;
    }

    // Without its up-case table, names are compared in ASCII, which may
    // differ from how the volume compares them: no writing then
    if (!upcase_found || !read_upcase_table(volume, upcase_first, upcase_length, upcase_checksum))
    {
        exfat->upcase_valid = 0;
        volume->read_only |= VFS_READ_ONLY_FEATURE;
    }
    else
    {
        exfat->upcase_valid = 1;
    }

    return VFS_OK;
}

uint8_t exfat_mount(struct vfs_volume * volume, const uint8_t * boot)
{
    uint8_t result = read_boot_sector(volume, boot);

    sector_volume = NULL;

    if (result != VFS_OK)
    {
        return result;
    }

    struct exfat_state * exfat = state(volume);
    uint8_t sector_shift = (uint8_t) (exfat->fat_shift - 9);
    uint8_t valid = 0;

    result = check_boot_region(volume, 0, sector_shift, &valid);

    if (result != VFS_OK)
    {
        return result;
    }

    if (!valid)
    {
        // The main boot region is damaged: the backup one (sectors 12-23)
        // is used to read the volume, which is not written then
        static uint8_t backup[BLOCK_SECTOR_SIZE];

        result = vfs_read_sector(volume, BOOT_REGION_SECTORS << sector_shift, backup);

        if (result != VFS_OK)
        {
            return result;
        }

        result = read_boot_sector(volume, backup);

        if (result == VFS_OK)
        {
            result = check_boot_region(volume, BOOT_REGION_SECTORS << sector_shift, sector_shift, &valid);
        }

        if (result != VFS_OK || !valid)
        {
            return (result == VFS_OK || result == VFS_ERROR_NO_FILE_SYSTEM) ? VFS_ERROR_CORRUPT : result;
        }

        volume->read_only |= VFS_READ_ONLY_DAMAGED;
    }

    if (exfat->volume_flags & (VOLUME_DIRTY | VOLUME_MEDIA_FAILURE))
    {
        volume->read_only |= VFS_READ_ONLY_DIRTY;
    }

    if (exfat->fat_count != 1)
    {
        volume->read_only |= VFS_READ_ONLY_FEATURE;
    }

    volume->fs_type = VFS_FS_EXFAT;
    volume->operations = &exfat_operations;

    result = read_root_entries(volume);

    if (result != VFS_OK)
    {
        volume->operations = NULL;
        return result;
    }

    return VFS_OK;
}
