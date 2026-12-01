/* DESCRIPTION: E93 FATX and XTAF File System Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// FATX, the file system of the original Xbox, from the descriptions of
// its format by the Xbox homebrew projects. Its layout, as E93 reads and
// writes it (little-endian):
//
// - A 4 KB superblock: "FATX", the volume ID (32 bits), the sectors (512
//   bytes) per cluster (32 bits), then 16 bits that are always 1 (the
//   number of FATs; the root directory is always cluster 1).
// - The FAT from 4 KB: an entry for each cluster that would fit in the
//   whole partition, and one before them; 16-bit entries if there are
//   fewer than 65525 clusters, or else 32-bit ones. Its size is rounded up
//   to 4 KB. 0 is a free cluster, FFF8h-FFFFh (FFFFFFF8h-FFFFFFFFh) ends a
//   chain, FFF7h (FFFFFFF7h) is a bad cluster.
// - The clusters, numbered from 1, after the FAT. Cluster 1 is the first
//   cluster of the root directory.
// - Directories of 64-byte entries: the name length (1-42; E5h for a
//   deleted entry, 00h or FFh after the last entry), the FAT attributes,
//   42 bytes of name (padded with FFh), the first cluster, the file size,
//   and the creation, modification and access times and dates in the FAT
//   format, with years from 2000. There are no "." and ".." entries.
//
// Sector numbers are of 512-byte device sectors, relative to the start of
// the volume.
//
// XTAF is the FATX of the Xbox 360. It differs from the above as follows:
//
// - The magic is "XTAF", and all numbers are big-endian.
// - The superblock has the first cluster of the root directory (32 bits)
//   after the sectors per cluster, instead of the number of FATs.
// - The FAT has 16-bit entries if it has fewer than 65520 of them.
// - A time stamp has the date before the time, and years from 1980.
//
// Names have at most 42 characters in both: neither has long names.

#include "vfs.h"

#include <stddef.h>

#include "../drivers/block.h"
#include "fs_bytes.h"
#include "fs_name.h"

#define ENTRY_SIZE            64
#define SECTOR_SHIFT          9
#define SUPERBLOCK_BYTES      4096
#define MAX_NAME_LENGTH       42
#define MAX_DIRECTORY_BYTES   (4096UL * ENTRY_SIZE)   // E93's limit
#define FATX_DELETED          0xE5
#define FATX_YEAR_BASE        2000
#define XTAF_YEAR_BASE        1980
#define FATX_SMALL_CLUSTERS   65525    // Fewer clusters: 16-bit entries
#define XTAF_SMALL_ENTRIES    0xFFF0   // Fewer FAT entries: 16-bit ones

static const struct vfs_operations fatx_operations;

static uint8_t sector_data[BLOCK_SECTOR_SIZE];
static struct vfs_volume * sector_volume = NULL;
static uint32_t sector_number = 0;
static uint8_t work[BLOCK_SECTOR_SIZE];
static struct vfs_dir_entry scratch_entry;

static struct fatx_state * state(struct vfs_volume * volume)
{
    return &volume->fs.fatx;
}

// Numbers are little-endian in FATX and big-endian in XTAF

static uint16_t get16(const struct fatx_state * fatx, const uint8_t * p)
{
    return fatx->big_endian ? (uint16_t) ((p[0] << 8) | p[1]) : fs_get16(p);
}

static uint32_t get32(const struct fatx_state * fatx, const uint8_t * p)
{
    return fatx->big_endian ? fs_get32_be(p) : fs_get32(p);
}

static void put16(const struct fatx_state * fatx, uint8_t * p, uint16_t value)
{
    if (fatx->big_endian)
    {
        p[0] = (uint8_t) (value >> 8);
        p[1] = (uint8_t) value;
    }
    else
    {
        fs_put16(p, value);
    }
}

static void put32(const struct fatx_state * fatx, uint8_t * p, uint32_t value)
{
    if (fatx->big_endian)
    {
        put16(fatx, p, (uint16_t) (value >> 16));
        put16(fatx, p + 2, (uint16_t) value);
    }
    else
    {
        fs_put32(p, value);
    }
}

static uint32_t year_base(const struct fatx_state * fatx)
{
    return fatx->big_endian ? XTAF_YEAR_BASE : FATX_YEAR_BASE;
}

static uint8_t damaged(struct vfs_volume * volume)
{
    volume->read_only |= VFS_READ_ONLY_DAMAGED;
    return VFS_ERROR_CORRUPT;
}

static uint8_t is_cluster(struct fatx_state * fatx, uint32_t value)
{
    return value >= 1 && value <= fatx->cluster_count;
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

static uint32_t cluster_sector(struct fatx_state * fatx, uint32_t cluster)
{
    return fatx->data_start + ((cluster - 1) << fatx->cluster_shift);
}

// The FAT

static uint32_t end_of_chain_minimum(struct fatx_state * fatx)
{
    return (fatx->entry_bytes == 2) ? 0xFFF8 : 0xFFFFFFF8;
}

static uint32_t end_of_chain(struct fatx_state * fatx)
{
    return (fatx->entry_bytes == 2) ? 0xFFFF : 0xFFFFFFFF;
}

static uint8_t read_fat(struct vfs_volume * volume, uint32_t cluster, uint32_t * value)
{
    struct fatx_state * fatx = state(volume);
    uint32_t offset = cluster * fatx->entry_bytes;
    uint8_t result = 0;

    if (cluster > fatx->cluster_count)
    {
        return damaged(volume);
    }

    const uint8_t * data = get_sector(volume, fatx->fat_start + (offset >> SECTOR_SHIFT), &result);

    if (data == NULL)
    {
        return result;
    }

    data += offset & (BLOCK_SECTOR_SIZE - 1);
    *value = (fatx->entry_bytes == 2) ? get16(fatx, data) : get32(fatx, data);

    return VFS_OK;
}

// The cluster after this one; 0 at the end of the chain
static uint8_t next_cluster(struct vfs_volume * volume, uint32_t cluster, uint32_t * next)
{
    struct fatx_state * fatx = state(volume);
    uint32_t value = 0;
    uint8_t result = read_fat(volume, cluster, &value);

    if (result != VFS_OK)
    {
        return result;
    }

    if (value >= end_of_chain_minimum(fatx))
    {
        *next = 0;
        return VFS_OK;
    }

    if (!is_cluster(fatx, value))
    {
        return damaged(volume);
    }

    *next = value;
    return VFS_OK;
}

static uint8_t cluster_at(struct vfs_volume * volume, struct vfs_node * node, uint32_t index, uint32_t * cluster)
{
    struct fatx_state * fatx = state(volume);
    uint32_t current = node->first;
    uint32_t at = 0;

    if (index >= fatx->cluster_count)
    {
        return damaged(volume);
    }

    if (node->cursor_cluster != 0 && index >= node->cursor_index)
    {
        current = node->cursor_cluster;
        at = node->cursor_index;
    }
    else
    {
        node->loop_power = 0;
    }

    if (!is_cluster(fatx, current))
    {
        return damaged(volume);
    }

    while (at < index)
    {
        uint32_t next = 0;
        uint8_t result = next_cluster(volume, current, &next);

        if (result != VFS_OK)
        {
            return result;
        }

        if (next == 0)
        {
            return VFS_END;
        }

        if (vfs_chain_loops(node, next))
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

static uint8_t data_sector(struct vfs_volume * volume, struct vfs_node * node, uint32_t position, uint32_t * number)
{
    struct fatx_state * fatx = state(volume);
    uint32_t cluster = 0;
    uint8_t result = cluster_at(volume, node, position >> (fatx->cluster_shift + SECTOR_SHIFT), &cluster);

    if (result != VFS_OK)
    {
        return result;
    }

    *number = cluster_sector(fatx, cluster) + ((position >> SECTOR_SHIFT) & ((1U << fatx->cluster_shift) - 1));
    return VFS_OK;
}

// Reads the 64-byte entry at position of the directory
static uint8_t read_entry(struct vfs_volume * volume, struct vfs_node * directory, uint32_t position,
                          const uint8_t ** entry)
{
    uint32_t number = 0;

    if (position >= MAX_DIRECTORY_BYTES)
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

    *entry = data + (position & (BLOCK_SECTOR_SIZE - 1));
    return VFS_OK;
}

static uint8_t write_entry(struct vfs_volume * volume, struct vfs_node * directory, uint32_t position,
                           const uint8_t * entry)
{
    uint32_t number = 0;
    uint8_t result = data_sector(volume, directory, position, &number);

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

    fs_copy(work + (position & (BLOCK_SECTOR_SIZE - 1)), entry, ENTRY_SIZE);
    return write_sector(volume, number, work);
}

// Names and times

static uint8_t is_end(uint8_t length)
{
    return length == 0x00 || length == 0xFF;
}

static void decode_time(uint32_t base, uint16_t date, uint16_t time, struct vfs_time * result)
{
    if (date == 0)
    {
        result->year = 0;
        return;
    }

    result->year = (uint16_t) (base + (date >> 9));
    result->month = (uint8_t) ((date >> 5) & 0x0F);
    result->day = (uint8_t) (date & 0x1F);
    result->hour = (uint8_t) (time >> 11);
    result->minute = (uint8_t) ((time >> 5) & 0x3F);
    result->second = (uint8_t) ((time & 0x1F) * 2);
}

static uint8_t upper(uint8_t character)
{
    return (character >= 'a' && character <= 'z') ? (uint8_t) (character - 'a' + 'A') : character;
}

// Directories

static uint8_t next_entry(struct vfs_volume * volume, struct vfs_node * directory, uint32_t * position,
                          struct vfs_dir_entry * entry)
{
    while (1)
    {
        const uint8_t * data = NULL;
        uint32_t at = *position;
        uint8_t result = read_entry(volume, directory, at, &data);

        if (result != VFS_OK)
        {
            return result;
        }

        uint8_t length = data[0];

        if (is_end(length))
        {
            return VFS_END;
        }

        *position = at + ENTRY_SIZE;

        // Deleted entries, and names that are too long
        if (length == FATX_DELETED || length > MAX_NAME_LENGTH)
        {
            continue;
        }

        fs_fill(entry, 0, sizeof(struct vfs_dir_entry));

        uint32_t used = 0;

        for (uint8_t i = 0; i < length; i++)
        {
            // Names are ASCII; other bytes are shown as Latin-1
            uint8_t character = data[2 + i];

            fs_utf8_append(entry->name, VFS_NAME_SIZE, &used, (character < 0x20) ? '?' : character);
        }

        entry->attributes = data[1];
        // The modification stamp at 56: time then date, or date then time
        struct fatx_state * fatx = state(volume);
        uint32_t date_at = fatx->big_endian ? 56 : 58;

        decode_time(year_base(fatx), get16(fatx, data + date_at), get16(fatx, data + 114 - date_at),
                    &entry->modified);
        entry->node.is_directory = (data[1] & VFS_ATTRIBUTE_DIRECTORY) != 0;
        entry->node.first = get32(state(volume), data + 44);
        entry->node.size = entry->node.is_directory ? 0 : get32(state(volume), data + 48);
        entry->node.valid_size = entry->node.size;
        entry->node.parent_first = directory->first;
        entry->node.parent_flags = directory->flags;
        entry->node.entry_position = at;
        entry->node.entry_count = 1;

        return VFS_OK;
    }
}

static uint8_t fatx_root(struct vfs_volume * volume, struct vfs_node * root)
{
    fs_fill(root, 0, sizeof(struct vfs_node));
    root->is_directory = 1;
    root->flags = VFS_NODE_ROOT;
    root->first = state(volume)->root_cluster;

    return VFS_OK;
}

static uint8_t fatx_read_directory(struct vfs_volume * volume, struct vfs_node * directory, uint32_t * position,
                                   struct vfs_dir_entry * entry)
{
    if (!directory->is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    return next_entry(volume, directory, position, entry);
}

// FATX compares names without regard to the case of ASCII letters
static uint8_t names_equal(const char * name_1, uint32_t length_1, const char * name_2)
{
    uint32_t i = 0;

    for (; i < length_1; i++)
    {
        if (name_2[i] == '\0' || upper((uint8_t) name_1[i]) != upper((uint8_t) name_2[i]))
        {
            return 0;
        }
    }

    return name_2[i] == '\0';
}

static uint8_t fatx_lookup(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                           uint32_t length, struct vfs_dir_entry * entry)
{
    uint32_t position = 0;
    uint8_t result = 0;

    while ((result = next_entry(volume, directory, &position, entry)) == VFS_OK)
    {
        if (names_equal(name, length, entry->name))
        {
            return VFS_OK;
        }
    }

    return (result == VFS_END) ? VFS_ERROR_NOT_FOUND : result;
}

static uint8_t fatx_read(struct vfs_volume * volume, struct vfs_node * file, uint64_t offset, void * buffer,
                         uint32_t size, uint32_t * done)
{
    struct fatx_state * fatx = state(volume);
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

    if (((file->size - 1) >> (fatx->cluster_shift + SECTOR_SHIFT)) >= fatx->cluster_count)
    {
        return damaged(volume);
    }

    while (*done < size)
    {
        uint32_t position = (uint32_t) offset + *done;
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

        result = vfs_read_sector(volume, number, work);

        if (result != VFS_OK)
        {
            return result;
        }

        uint32_t in_sector = position & (BLOCK_SECTOR_SIZE - 1);
        uint32_t part = BLOCK_SECTOR_SIZE - in_sector;

        if (part > size - *done)
        {
            part = size - *done;
        }

        fs_copy(to + *done, work + in_sector, part);
        *done += part;
    }

    return VFS_OK;
}

static uint8_t count_free(struct vfs_volume * volume)
{
    struct fatx_state * fatx = state(volume);
    uint32_t free = 0;

    for (uint32_t cluster = 1; cluster <= fatx->cluster_count; cluster++)
    {
        uint32_t value = 0;
        uint8_t result = read_fat(volume, cluster, &value);

        if (result != VFS_OK)
        {
            return result;
        }

        if (value == 0)
        {
            free++;
        }
    }

    fatx->free_count = free;
    return VFS_OK;
}

static uint8_t fatx_space(struct vfs_volume * volume, uint64_t * total, uint64_t * free)
{
    struct fatx_state * fatx = state(volume);

    if (fatx->free_count == FS_UNKNOWN_COUNT)
    {
        uint8_t result = count_free(volume);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    *total = (uint64_t) fatx->cluster_count << (fatx->cluster_shift + SECTOR_SHIFT);
    *free = (uint64_t) fatx->free_count << (fatx->cluster_shift + SECTOR_SHIFT);

    return VFS_OK;
}

// Writing

// Clusters, and the values of their FAT entries, that are written together
#define BATCH_CLUSTERS 32
static uint32_t batch[BATCH_CLUSTERS + 1];
static uint32_t batch_values[BATCH_CLUSTERS + 1];

// Writes values[i] into the FAT entry of clusters[i], for count entries; a
// FAT sector is read and written once for the entries in it that come one
// after another in the list
static uint8_t write_fat_entries(struct vfs_volume * volume, const uint32_t * clusters, const uint32_t * values,
                                 uint32_t count)
{
    struct fatx_state * fatx = state(volume);
    uint32_t loaded = 0xFFFFFFFF;   // The sector in work
    uint8_t result = VFS_OK;

    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t offset = clusters[i] * fatx->entry_bytes;
        uint32_t number = fatx->fat_start + (offset >> SECTOR_SHIFT);

        if (clusters[i] > fatx->cluster_count)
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

        if (fatx->entry_bytes == 2)
        {
            put16(fatx, work + (offset & (BLOCK_SECTOR_SIZE - 1)), (uint16_t) values[i]);
        }
        else
        {
            put32(fatx, work + (offset & (BLOCK_SECTOR_SIZE - 1)), values[i]);
        }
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

// Finds a free cluster from the search start, other than the ones of skip
static uint8_t find_free_cluster(struct vfs_volume * volume, const uint32_t * skip, uint32_t skip_count,
                                 uint32_t * found)
{
    struct fatx_state * fatx = state(volume);
    uint32_t start = is_cluster(fatx, fatx->next_free) ? fatx->next_free : 1;

    for (uint32_t i = 0; i < fatx->cluster_count; i++)
    {
        uint32_t cluster = 1 + (start - 1 + i) % fatx->cluster_count;
        uint32_t value = 0;
        uint8_t taken = 0;

        for (uint32_t j = 0; j < skip_count; j++)
        {
            taken |= (skip[j] == cluster);
        }

        if (taken)
        {
            continue;
        }

        uint8_t result = read_fat(volume, cluster, &value);

        if (result != VFS_OK)
        {
            return result;
        }

        if (value == 0)
        {
            *found = cluster;
            return VFS_OK;
        }
    }

    return VFS_ERROR_DISK_FULL;
}

// New directory clusters are filled with FFh: each entry is an end marker
static uint8_t clear_cluster(struct vfs_volume * volume, uint32_t cluster)
{
    struct fatx_state * fatx = state(volume);
    uint32_t first = cluster_sector(fatx, cluster);

    fs_fill(work, 0xFF, BLOCK_SECTOR_SIZE);

    for (uint32_t i = 0; i < (1U << fatx->cluster_shift); i++)
    {
        uint8_t result = write_sector(volume, first + i, work);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    return VFS_OK;
}

static uint8_t last_cluster(struct vfs_volume * volume, uint32_t first, uint32_t * last, uint32_t * count)
{
    struct fatx_state * fatx = state(volume);
    uint32_t current = first;

    if (!is_cluster(fatx, current))
    {
        return damaged(volume);
    }

    for (uint32_t steps = 1; steps <= fatx->cluster_count; steps++)
    {
        uint32_t next = 0;
        uint8_t result = next_cluster(volume, current, &next);

        if (result != VFS_OK)
        {
            return result;
        }

        if (next == 0)
        {
            *last = current;
            *count = steps;
            return VFS_OK;
        }

        current = next;
    }

    return damaged(volume);
}

static uint8_t is_valid_character(uint8_t character)
{
    if (character < 0x20 || character >= 0x7F)
    {
        return 0;
    }

    switch (character)
    {
        case '"':
        case '*':
        case '+':
        case ',':
        case '/':
        case ':':
        case ';':
        case '<':
        case '=':
        case '>':
        case '?':
        case '\\':
        case '|':
            return 0;
        default:
            return 1;
    }
}

// Names have 1 to 42 ASCII characters, and do not start with a space or
// end with a space or a dot
static uint8_t check_name(const char * name, uint32_t length)
{
    if (length == 0 || length > MAX_NAME_LENGTH || name[0] == ' ' || name[length - 1] == ' ' ||
        name[length - 1] == '.')
    {
        return VFS_ERROR_INVALID_NAME;
    }

    for (uint32_t i = 0; i < length; i++)
    {
        if (!is_valid_character((uint8_t) name[i]))
        {
            return VFS_ERROR_INVALID_NAME;
        }
    }

    return VFS_OK;
}

// Writes the name into an entry: its length, then the name padded with FFh
static void put_name(uint8_t * entry, const char * name, uint32_t length)
{
    entry[0] = (uint8_t) length;
    fs_fill(entry + 2, 0xFF, MAX_NAME_LENGTH);
    fs_copy(entry + 2, name, length);
}

// Writes the time into the stamps of an entry from the one of which on:
// 0 creation, 1 modification, 2 access
static void put_times(struct fatx_state * fatx, uint8_t * entry, const struct vfs_time * now, uint32_t which)
{
    uint32_t base = year_base(fatx);
    uint32_t year = (now->year < base) ? base : now->year;
    uint16_t date = (uint16_t) (((year - base) << 9) | (now->month << 5) | now->day);
    uint16_t time = (uint16_t) ((now->hour << 11) | (now->minute << 5) | (now->second / 2));

    for (uint32_t i = which; i < 3; i++)
    {
        put16(fatx, entry + 52 + i * 4, fatx->big_endian ? date : time);
        put16(fatx, entry + 54 + i * 4, fatx->big_endian ? time : date);
    }
}

// Where a new entry goes in a directory
struct slot_place
{
    uint32_t position;
    uint8_t grow;              // The directory grows by a cluster
    uint32_t grow_cluster;
    uint32_t last;             // The last cluster of the directory
};

// Finds a free entry in the directory, a deleted one or the end marker,
// or else a cluster that it grows by (other than those of skip). Checks
// the directory's chain, and makes sure that the free count is known.
// Nothing is written.
static uint8_t plan_slot(struct vfs_volume * volume, struct vfs_node * directory, const uint32_t * skip,
                         uint32_t skip_count, struct slot_place * place)
{
    struct fatx_state * fatx = state(volume);
    uint32_t count = 0;
    uint8_t result = VFS_OK;

    place->position = 0;
    place->grow = 1;

    while (1)
    {
        const uint8_t * data = NULL;

        result = read_entry(volume, directory, place->position, &data);

        if (result == VFS_END)
        {
            break;
        }

        if (result != VFS_OK)
        {
            return result;
        }

        if (data[0] == FATX_DELETED || is_end(data[0]))
        {
            place->grow = 0;
            break;
        }

        place->position += ENTRY_SIZE;
    }

    if (place->grow && place->position + (1U << (fatx->cluster_shift + SECTOR_SHIFT)) > MAX_DIRECTORY_BYTES)
    {
        return VFS_ERROR_DIRECTORY_FULL;
    }

    // The directory's chain must be sound before it is written to
    result = last_cluster(volume, directory->first, &place->last, &count);

    if (result == VFS_OK && place->grow)
    {
        result = find_free_cluster(volume, skip, skip_count, &place->grow_cluster);
    }

    if (result == VFS_OK && fatx->free_count == FS_UNKNOWN_COUNT)
    {
        result = count_free(volume);
    }

    return result;
}

// Grows the directory as planned, then writes the entry
static uint8_t write_slot(struct vfs_volume * volume, struct vfs_node * directory, struct slot_place * place,
                          const uint8_t * entry)
{
    struct fatx_state * fatx = state(volume);

    // The new cluster is cleared and marked as used before it is linked
    if (place->grow)
    {
        uint8_t result = clear_cluster(volume, place->grow_cluster);

        if (result == VFS_OK)
        {
            result = write_fat(volume, place->grow_cluster, end_of_chain(fatx));
        }

        if (result == VFS_OK)
        {
            result = write_fat(volume, place->last, place->grow_cluster);
        }

        directory->cursor_cluster = 0;

        if (result != VFS_OK)
        {
            return result;
        }

        fatx->free_count--;
        fatx->next_free = place->grow_cluster;
    }

    return write_entry(volume, directory, place->position, entry);
}

static uint8_t fatx_make_directory(struct vfs_volume * volume, struct vfs_node * parent, const char * name,
                                   uint32_t length)
{
    struct fatx_state * fatx = state(volume);
    struct slot_place place;
    uint8_t result = check_name(name, length);

    if (result != VFS_OK)
    {
        return result;
    }

    result = fatx_lookup(volume, parent, name, length, &scratch_entry);

    if (result == VFS_OK)
    {
        return VFS_ERROR_EXISTS;
    }

    if (result != VFS_ERROR_NOT_FOUND)
    {
        return result;
    }

    // The cluster that the parent may grow by, then the new directory's
    uint32_t directory_cluster = 0;

    result = plan_slot(volume, parent, NULL, 0, &place);

    if (result == VFS_OK)
    {
        result = find_free_cluster(volume, &place.grow_cluster, place.grow, &directory_cluster);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    struct vfs_time now;
    vfs_now(&now);

    // The new clusters are written and marked as used before anything
    // points to them
    result = clear_cluster(volume, directory_cluster);

    if (result == VFS_OK)
    {
        result = write_fat(volume, directory_cluster, end_of_chain(fatx));
    }

    if (result != VFS_OK)
    {
        return result;
    }

    uint8_t entry[ENTRY_SIZE];

    fatx->free_count--;
    fs_fill(entry, 0xFF, ENTRY_SIZE);
    put_name(entry, name, length);
    entry[1] = VFS_ATTRIBUTE_DIRECTORY;
    put32(fatx, entry + 44, directory_cluster);
    put32(fatx, entry + 48, 0);
    put_times(fatx, entry, &now, 0);

    result = write_slot(volume, parent, &place, entry);

    if (result != VFS_OK)
    {
        return result;
    }

    fatx->next_free = place.grow ? place.grow_cluster : directory_cluster;
    return VFS_OK;
}

// Frees the clusters of the chain from cluster, count of them at most,
// and adds them to the free count
static uint8_t free_chain(struct vfs_volume * volume, uint32_t cluster, uint32_t count)
{
    struct fatx_state * fatx = state(volume);
    uint32_t done = 0;

    while (done < count && cluster != 0)
    {
        uint32_t taken = 0;

        // Each cluster's next one is read before it is freed
        while (done + taken < count && cluster != 0 && taken < BATCH_CLUSTERS)
        {
            batch[taken] = cluster;
            batch_values[taken] = 0;
            taken++;

            uint8_t result = next_cluster(volume, cluster, &cluster);

            if (result != VFS_OK)
            {
                return result;
            }
        }

        uint8_t result = write_fat_entries(volume, batch, batch_values, taken);

        if (result != VFS_OK)
        {
            return result;
        }

        done += taken;
        fatx->free_count += taken;
    }

    return VFS_OK;
}

// Marks the entry of the node in the parent as deleted, then frees its
// clusters
static uint8_t remove_entry(struct vfs_volume * volume, struct vfs_node * parent, struct vfs_node * node)
{
    struct fatx_state * fatx = state(volume);
    uint32_t last = 0;
    uint32_t count = 0;
    uint32_t parent_count = 0;
    uint8_t result = VFS_OK;

    // The chains must end properly before any of them is changed
    if (node->first != 0)
    {
        result = last_cluster(volume, node->first, &last, &count);
    }

    if (result == VFS_OK)
    {
        result = last_cluster(volume, parent->first, &last, &parent_count);
    }

    if (result == VFS_OK && fatx->free_count == FS_UNKNOWN_COUNT)
    {
        result = count_free(volume);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    // The entry first, then the clusters
    const uint8_t * data = NULL;
    uint8_t copy[ENTRY_SIZE];

    result = read_entry(volume, parent, node->entry_position, &data);

    if (result != VFS_OK)
    {
        return (result == VFS_END) ? damaged(volume) : result;
    }

    fs_copy(copy, data, ENTRY_SIZE);
    copy[0] = FATX_DELETED;
    result = write_entry(volume, parent, node->entry_position, copy);

    if (result == VFS_OK && count > 0)
    {
        result = free_chain(volume, node->first, count);
    }

    return result;
}

static uint8_t fatx_remove_directory(struct vfs_volume * volume, struct vfs_node * parent,
                                     struct vfs_dir_entry * entry)
{
    struct vfs_node directory = entry->node;
    uint32_t position = 0;
    uint8_t result = next_entry(volume, &directory, &position, &scratch_entry);

    if (result == VFS_OK)
    {
        return VFS_ERROR_NOT_EMPTY;
    }

    if (result != VFS_END)
    {
        return result;
    }

    return remove_entry(volume, parent, &directory);
}

// Files

// Copies the entry of the node into copy, and checks that it is still the
// node's, with first as its first cluster
static uint8_t read_node_entry(struct vfs_volume * volume, struct vfs_node * node, uint32_t first, uint8_t * copy)
{
    struct fatx_state * fatx = state(volume);
    struct vfs_node parent;
    const uint8_t * data = NULL;

    fs_fill(&parent, 0, sizeof(struct vfs_node));
    parent.is_directory = 1;
    parent.first = node->parent_first;
    parent.flags = node->parent_flags;

    uint8_t result = read_entry(volume, &parent, node->entry_position, &data);

    if (result == VFS_END)
    {
        return damaged(volume);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    if (data[0] == 0 || data[0] > MAX_NAME_LENGTH || get32(fatx, data + 44) != first ||
        ((data[1] & VFS_ATTRIBUTE_DIRECTORY) != 0) != (node->is_directory != 0))
    {
        return damaged(volume);
    }

    fs_copy(copy, data, ENTRY_SIZE);
    return VFS_OK;
}

static uint8_t fatx_create_file(struct vfs_volume * volume, struct vfs_node * parent, const char * name,
                                uint32_t length, struct vfs_dir_entry * entry)
{
    struct fatx_state * fatx = state(volume);
    struct slot_place place;
    uint8_t result = check_name(name, length);

    if (result != VFS_OK)
    {
        return result;
    }

    result = fatx_lookup(volume, parent, name, length, &scratch_entry);

    if (result == VFS_OK)
    {
        return VFS_ERROR_EXISTS;
    }

    if (result != VFS_ERROR_NOT_FOUND)
    {
        return result;
    }

    result = plan_slot(volume, parent, NULL, 0, &place);

    if (result != VFS_OK)
    {
        return result;
    }

    struct vfs_time now;
    uint8_t data[ENTRY_SIZE];

    vfs_now(&now);

    // No clusters yet: an empty file has cluster 0
    fs_fill(data, 0xFF, ENTRY_SIZE);
    put_name(data, name, length);
    data[1] = 0;
    put32(fatx, data + 44, 0);
    put32(fatx, data + 48, 0);
    put_times(fatx, data, &now, 0);

    result = write_slot(volume, parent, &place, data);

    if (result != VFS_OK)
    {
        return result;
    }

    fs_fill(entry, 0, sizeof(struct vfs_dir_entry));
    fs_copy(entry->name, name, length);
    entry->name[length] = '\0';
    entry->modified = now;
    entry->node.parent_first = parent->first;
    entry->node.parent_flags = parent->flags;
    entry->node.entry_position = place.position;
    entry->node.entry_count = 1;

    return VFS_OK;
}

static uint8_t fatx_write(struct vfs_volume * volume, struct vfs_node * file, const void * buffer, uint32_t size)
{
    struct fatx_state * fatx = state(volume);
    const uint8_t * from = (const uint8_t *) buffer;
    uint32_t cluster_bits = fatx->cluster_shift + SECTOR_SHIFT;
    uint32_t cluster_size = 1U << cluster_bits;
    uint8_t data[ENTRY_SIZE];

    if (file->is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    if (size == 0)
    {
        return VFS_OK;
    }

    // File sizes are 32-bit
    if (file->size + size > 0xFFFFFFFFULL)
    {
        return VFS_ERROR_TOO_LARGE;
    }

    uint32_t old_size = (uint32_t) file->size;
    uint32_t old_first = file->first;
    uint32_t allocated = (old_size == 0) ? 0 : ((old_size - 1) >> cluster_bits) + 1;
    uint32_t last = 0;
    uint8_t result = read_node_entry(volume, file, old_first, data);

    if (result != VFS_OK)
    {
        return result;
    }

    // The chain must have as many clusters as the size needs
    if ((allocated == 0 && file->first != 0) || allocated > fatx->cluster_count)
    {
        return damaged(volume);
    }

    if (allocated > 0)
    {
        uint32_t next = 0;

        result = cluster_at(volume, file, allocated - 1, &last);

        if (result == VFS_OK)
        {
            result = next_cluster(volume, last, &next);
        }

        if (result == VFS_END || (result == VFS_OK && next != 0))
        {
            return damaged(volume);
        }
    }

    if (result == VFS_OK && fatx->free_count == FS_UNKNOWN_COUNT)
    {
        result = count_free(volume);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    uint32_t done = 0;

    while (result == VFS_OK && done < size)
    {
        uint32_t position = old_size + done;
        uint32_t index = position >> cluster_bits;

        if (index >= allocated)
        {
            // New clusters for the rest, as many as one batch takes: each
            // is marked as the next one's, the last ends the chain, and
            // the file's last cluster gets the first
            uint32_t needed = ((old_size + size - 1) >> cluster_bits) + 1 - allocated;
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

                fatx->next_free = batch[count] + 1;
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
                batch_values[i] = (i + 1 < count) ? batch[i + 1] : end_of_chain(fatx);
            }

            if (allocated > 0)
            {
                batch[links] = last;
                batch_values[links] = batch[0];
                links++;
            }

            result = write_fat_entries(volume, batch, batch_values, links);

            if (result != VFS_OK)
            {
                break;
            }

            if (allocated == 0)
            {
                file->first = batch[0];
                file->cursor_cluster = 0;
            }

            fatx->free_count = (fatx->free_count > count) ? fatx->free_count - count : 0;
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

        uint32_t in_cluster = position & (cluster_size - 1);
        uint32_t in_sector = position & (BLOCK_SECTOR_SIZE - 1);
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
                final = next_cluster(volume, end, &cut);
            }

            if (final == VFS_OK)
            {
                final = write_fat(volume, end, end_of_chain(fatx));
            }
        }

        if (final == VFS_OK)
        {
            final = free_chain(volume, cut, allocated - keep);
        }
    }

    // The entry gets the first cluster, the size and the time
    if (final == VFS_OK)
    {
        final = read_node_entry(volume, file, old_first, data);
    }

    if (final == VFS_OK)
    {
        struct vfs_time now;
        struct vfs_node parent;

        fs_fill(&parent, 0, sizeof(struct vfs_node));
        parent.is_directory = 1;
        parent.first = file->parent_first;
        parent.flags = file->parent_flags;

        vfs_now(&now);
        put32(fatx, data + 44, file->first);
        put32(fatx, data + 48, (uint32_t) file->size);
        put_times(fatx, data, &now, 1);
        final = write_entry(volume, &parent, file->entry_position, data);
    }

    return (result != VFS_OK) ? result : final;
}

static uint8_t fatx_remove_file(struct vfs_volume * volume, struct vfs_node * parent, struct vfs_dir_entry * entry)
{
    struct vfs_node file = entry->node;
    uint8_t data[ENTRY_SIZE];

    if (file.is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    // The entry must still be the file's
    uint8_t result = read_node_entry(volume, &file, file.first, data);

    if (result != VFS_OK)
    {
        return result;
    }

    if (file.first == 0 && file.size != 0)
    {
        return damaged(volume);
    }

    return remove_entry(volume, parent, &file);
}

static uint8_t fatx_rename(struct vfs_volume * volume, struct vfs_node * parent, struct vfs_dir_entry * entry,
                           struct vfs_node * new_parent, const char * name, uint32_t length)
{
    struct vfs_node node = entry->node;
    struct slot_place place;
    uint8_t data[ENTRY_SIZE];
    uint32_t last = 0;
    uint32_t count = 0;
    uint8_t result = check_name(name, length);

    // The new entry is a copy of the old one with the new name
    if (result == VFS_OK)
    {
        result = read_node_entry(volume, &node, node.first, data);
    }

    if (result == VFS_OK)
    {
        result = plan_slot(volume, new_parent, NULL, 0, &place);
    }

    if (result == VFS_OK && new_parent != parent)
    {
        result = last_cluster(volume, parent->first, &last, &count);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    put_name(data, name, length);

    // The new entry first, then the old one is deleted
    result = write_slot(volume, new_parent, &place, data);

    if (result == VFS_OK)
    {
        result = read_node_entry(volume, &node, node.first, data);
    }

    if (result == VFS_OK)
    {
        data[0] = FATX_DELETED;
        result = write_entry(volume, parent, node.entry_position, data);
    }

    return result;
}

static const struct vfs_operations fatx_operations = {
    .root = fatx_root,
    .read_directory = fatx_read_directory,
    .lookup = fatx_lookup,
    .read = fatx_read,
    .make_directory = fatx_make_directory,
    .remove_directory = fatx_remove_directory,
    .space = fatx_space,
    .create_file = fatx_create_file,
    .write = fatx_write,
    .remove_file = fatx_remove_file,
    .rename = fatx_rename,
};

uint8_t fatx_mount(struct vfs_volume * volume, const uint8_t * superblock)
{
    struct fatx_state * fatx = state(volume);

    sector_volume = NULL;

    uint8_t big_endian = fs_equal(superblock, "XTAF", 4);

    if (!big_endian && !fs_equal(superblock, "FATX", 4))
    {
        return VFS_ERROR_NO_FILE_SYSTEM;
    }

    fs_fill(fatx, 0, sizeof(struct fatx_state));
    fatx->big_endian = big_endian;

    uint32_t sectors_per_cluster = get32(fatx, superblock + 8);
    uint8_t cluster_shift = fs_log2(sectors_per_cluster);

    // FATX: the number of FATs, which is 1; XTAF: the root directory
    if (cluster_shift > 10 || (!big_endian && fs_get16(superblock + 12) != 1))
    {
        return VFS_ERROR_CORRUPT;
    }

    uint64_t sectors = volume->partition.count;
    uint32_t clusters = (uint32_t) (sectors >> cluster_shift);
    uint8_t small = big_endian ? (clusters + 1 < XTAF_SMALL_ENTRIES) : (clusters < FATX_SMALL_CLUSTERS);
    uint8_t entry_bytes = small ? 2 : 4;
    uint64_t fat_bytes = ((uint64_t) clusters + 1) * entry_bytes;

    fat_bytes = (fat_bytes + SUPERBLOCK_BYTES - 1) & ~((uint64_t) SUPERBLOCK_BYTES - 1);

    uint64_t data_start = (SUPERBLOCK_BYTES + fat_bytes) >> SECTOR_SHIFT;

    if (data_start + ((uint64_t) 1 << cluster_shift) > sectors)
    {
        return VFS_ERROR_CORRUPT;
    }

    fatx->entry_bytes = entry_bytes;
    fatx->cluster_shift = cluster_shift;
    fatx->volume_id = get32(fatx, superblock + 4);
    fatx->fat_start = SUPERBLOCK_BYTES >> SECTOR_SHIFT;
    fatx->fat_sectors = (uint32_t) (fat_bytes >> SECTOR_SHIFT);
    fatx->data_start = (uint32_t) data_start;
    fatx->cluster_count = (uint32_t) ((sectors - data_start) >> cluster_shift);
    fatx->root_cluster = big_endian ? get32(fatx, superblock + 12) : 1;
    fatx->free_count = FS_UNKNOWN_COUNT;
    fatx->next_free = 2;

    if (!is_cluster(fatx, fatx->root_cluster))
    {
        return VFS_ERROR_CORRUPT;
    }

    volume->fs_type = big_endian ? VFS_FS_XTAF : (entry_bytes == 2) ? VFS_FS_FATX16 : VFS_FS_FATX32;
    volume->operations = &fatx_operations;

    return VFS_OK;
}
