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

static uint8_t write_fat(struct vfs_volume * volume, uint32_t cluster, uint32_t value)
{
    struct fatx_state * fatx = state(volume);
    uint32_t offset = cluster * fatx->entry_bytes;
    uint32_t number = fatx->fat_start + (offset >> SECTOR_SHIFT);
    uint8_t result = vfs_read_sector(volume, number, work);

    if (result != VFS_OK)
    {
        return result;
    }

    if (fatx->entry_bytes == 2)
    {
        put16(fatx, work + (offset & (BLOCK_SECTOR_SIZE - 1)), (uint16_t) value);
    }
    else
    {
        put32(fatx, work + (offset & (BLOCK_SECTOR_SIZE - 1)), value);
    }

    return write_sector(volume, number, work);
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

static uint8_t find_free_cluster(struct vfs_volume * volume, uint32_t skip, uint32_t * found)
{
    struct fatx_state * fatx = state(volume);
    uint32_t start = is_cluster(fatx, fatx->next_free) ? fatx->next_free : 1;

    for (uint32_t i = 0; i < fatx->cluster_count; i++)
    {
        uint32_t cluster = 1 + (start - 1 + i) % fatx->cluster_count;
        uint32_t value = 0;

        if (cluster == skip)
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

static uint8_t fatx_make_directory(struct vfs_volume * volume, struct vfs_node * parent, const char * name,
                                   uint32_t length)
{
    struct fatx_state * fatx = state(volume);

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

    uint8_t result = fatx_lookup(volume, parent, name, length, &scratch_entry);

    if (result == VFS_OK)
    {
        return VFS_ERROR_EXISTS;
    }

    if (result != VFS_ERROR_NOT_FOUND)
    {
        return result;
    }

    // A free entry: a deleted one, or the end marker and what follows it
    uint32_t position = 0;
    uint8_t grow = 1;

    while (1)
    {
        const uint8_t * data = NULL;

        result = read_entry(volume, parent, position, &data);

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
            grow = 0;
            break;
        }

        position += ENTRY_SIZE;
    }

    if (grow && position + (1U << (fatx->cluster_shift + SECTOR_SHIFT)) > MAX_DIRECTORY_BYTES)
    {
        return VFS_ERROR_DIRECTORY_FULL;
    }

    uint32_t directory_cluster = 0;
    uint32_t grow_cluster = 0;
    uint32_t parent_last = 0;
    uint32_t parent_count = 0;

    // The parent's chain must be sound before it is written to
    result = last_cluster(volume, parent->first, &parent_last, &parent_count);

    if (result == VFS_OK)
    {
        result = find_free_cluster(volume, 0, &directory_cluster);
    }

    if (result == VFS_OK && grow)
    {
        result = find_free_cluster(volume, directory_cluster, &grow_cluster);
    }

    if (result == VFS_OK && fatx->free_count == FS_UNKNOWN_COUNT)
    {
        result = count_free(volume);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    struct vfs_time now;
    vfs_now(&now);

    uint32_t base = year_base(fatx);

    if (now.year < base)
    {
        now.year = (uint16_t) base;
    }

    // The new clusters are written and marked as used before anything
    // points to them
    result = clear_cluster(volume, directory_cluster);

    if (result == VFS_OK)
    {
        result = write_fat(volume, directory_cluster, end_of_chain(fatx));
    }

    if (result == VFS_OK && grow)
    {
        result = clear_cluster(volume, grow_cluster);

        if (result == VFS_OK)
        {
            result = write_fat(volume, grow_cluster, end_of_chain(fatx));
        }

        if (result == VFS_OK)
        {
            result = write_fat(volume, parent_last, grow_cluster);
        }

        parent->cursor_cluster = 0;
    }

    if (result != VFS_OK)
    {
        return result;
    }

    uint8_t entry[ENTRY_SIZE];
    uint16_t date = (uint16_t) (((now.year - base) << 9) | (now.month << 5) | now.day);
    uint16_t time = (uint16_t) ((now.hour << 11) | (now.minute << 5) | (now.second / 2));

    fs_fill(entry, 0xFF, ENTRY_SIZE);
    entry[0] = (uint8_t) length;
    entry[1] = VFS_ATTRIBUTE_DIRECTORY;
    fs_copy(entry + 2, name, length);
    put32(fatx, entry + 44, directory_cluster);
    put32(fatx, entry + 48, 0);

    for (uint32_t i = 0; i < 3; i++)
    {
        put16(fatx, entry + 52 + i * 4, fatx->big_endian ? date : time);
        put16(fatx, entry + 54 + i * 4, fatx->big_endian ? time : date);
    }

    result = write_entry(volume, parent, position, entry);

    if (result != VFS_OK)
    {
        return result;
    }

    fatx->free_count -= grow ? 2 : 1;
    fatx->next_free = grow ? grow_cluster : directory_cluster;

    return VFS_OK;
}

static uint8_t fatx_remove_directory(struct vfs_volume * volume, struct vfs_node * parent,
                                     struct vfs_dir_entry * entry)
{
    struct fatx_state * fatx = state(volume);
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

    uint32_t last = 0;
    uint32_t count = 0;

    result = last_cluster(volume, directory.first, &last, &count);

    if (result == VFS_OK)
    {
        uint32_t parent_last = 0;
        uint32_t parent_count = 0;

        result = last_cluster(volume, parent->first, &parent_last, &parent_count);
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

    result = read_entry(volume, parent, directory.entry_position, &data);

    if (result != VFS_OK)
    {
        return (result == VFS_END) ? damaged(volume) : result;
    }

    fs_copy(copy, data, ENTRY_SIZE);
    copy[0] = FATX_DELETED;
    result = write_entry(volume, parent, directory.entry_position, copy);

    uint32_t cluster = directory.first;

    for (uint32_t i = 0; i < count && result == VFS_OK; i++)
    {
        uint32_t next = 0;

        result = next_cluster(volume, cluster, &next);

        if (result == VFS_OK)
        {
            result = write_fat(volume, cluster, 0);
        }

        cluster = next;
    }

    if (result != VFS_OK)
    {
        return result;
    }

    fatx->free_count += count;
    return VFS_OK;
}

static const struct vfs_operations fatx_operations = {
    .root = fatx_root,
    .read_directory = fatx_read_directory,
    .lookup = fatx_lookup,
    .read = fatx_read,
    .make_directory = fatx_make_directory,
    .remove_directory = fatx_remove_directory,
    .space = fatx_space,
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
