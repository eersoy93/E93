/* DESCRIPTION: E93 FAT12, FAT16 and FAT32 File System Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The FAT file systems, from Microsoft's FAT specification ("Microsoft
// Extensible Firmware Initiative FAT32 File System Specification", 2000):
// the type is chosen by the count of clusters, long names (VFAT) are read
// and written, and MKDIR and RMDIR change the volume. All sector numbers
// here are of 512-byte device sectors, relative to the start of the volume.

#include "vfs.h"

#include <stddef.h>

#include "../drivers/block.h"
#include "fs_bytes.h"
#include "fs_name.h"

#define ENTRY_SIZE            32
#define SECTOR_SHIFT          9
#define MAX_DIRECTORY_BYTES   (65536 * ENTRY_SIZE)   // 65536 entries at most
#define LFN_MAX_ENTRIES       20
#define LFN_UNITS_PER_ENTRY   13
#define LFN_MAX_UNITS         255
#define ATTRIBUTE_LFN         0x0F
#define ATTRIBUTE_LFN_MASK    0x3F

// NT byte (12) of a short entry: the base or the extension is shown in lower case
#define NT_LOWER_BASE         0x08
#define NT_LOWER_EXTENSION    0x10

// FAT[1]: the volume was unmounted cleanly, and had no I/O errors
#define FAT16_CLEAN           0x8000
#define FAT16_NO_ERRORS       0x4000
#define FAT32_CLEAN           0x08000000
#define FAT32_NO_ERRORS       0x04000000

// FSInfo signatures
#define FSINFO_LEAD           0x41615252
#define FSINFO_STRUCTURE      0x61417272
#define FSINFO_TRAIL          0xAA550000

// Above this many clusters, a plausible free count of FSInfo is used
// instead of counting the free clusters, which would take long
#define COUNT_LIMIT           (1UL << 20)

// Numeric tails ~1 to ~MAX_TAIL are tried for a short name
#define MAX_TAIL              9999

static const struct vfs_operations fat_operations;

// The sector of a directory last read, kept until a write changes it
static uint8_t directory_data[BLOCK_SECTOR_SIZE];
static struct vfs_volume * directory_volume = NULL;
static uint32_t directory_sector_number = 0;

// Two sectors of the FAT, so that a FAT12 entry across sectors can be read
static uint8_t window[2 * BLOCK_SECTOR_SIZE];
static struct vfs_volume * window_volume = NULL;
static uint32_t window_sector = 0;
static uint8_t window_count = 0;

// For read-modify-write of sectors
static uint8_t work[BLOCK_SECTOR_SIZE];

// The raw 11-byte name of the short entry that next_entry() returned
static uint8_t raw_short_name[11];

// A long name being read, and one being written
static uint16_t lfn_units[LFN_MAX_ENTRIES * LFN_UNITS_PER_ENTRY];
static uint16_t new_units[LFN_MAX_UNITS + 1];
static uint8_t new_entries[(LFN_MAX_ENTRIES + 1) * ENTRY_SIZE];

// The numeric tails in use in a directory, one bit each
static uint8_t tails_used[(MAX_TAIL + 8) / 8];

static struct vfs_dir_entry scratch_entry;

static struct fat_state * state(struct vfs_volume * volume)
{
    return &volume->fs.fat;
}

static void forget_buffers(void)
{
    directory_volume = NULL;
    window_volume = NULL;
}

static uint8_t read_sector(struct vfs_volume * volume, uint32_t number, uint8_t * buffer)
{
    return vfs_read_sector(volume, number, buffer);
}

// All writes of this file go through here, so the buffers stay right
static uint8_t write_sector(struct vfs_volume * volume, uint32_t number, const uint8_t * buffer)
{
    if (directory_volume == volume && directory_sector_number == number)
    {
        directory_volume = NULL;
    }

    // The window keeps FAT sectors by their number in the FAT, so any
    // write drops it
    window_volume = NULL;

    return vfs_write_sector(volume, number, buffer);
}

static const uint8_t * get_directory_sector(struct vfs_volume * volume, uint32_t number, uint8_t * result)
{
    if (directory_volume != volume || directory_sector_number != number)
    {
        directory_volume = NULL;
        *result = read_sector(volume, number, directory_data);

        if (*result != VFS_OK)
        {
            return NULL;
        }

        directory_volume = volume;
        directory_sector_number = number;
    }

    *result = VFS_OK;
    return directory_data;
}

static uint8_t damaged(struct vfs_volume * volume)
{
    // Do not make a damaged volume worse
    volume->read_only |= VFS_READ_ONLY_DAMAGED;
    return VFS_ERROR_CORRUPT;
}

// FAT entries

static uint32_t entry_offset(struct fat_state * fat, uint32_t cluster)
{
    switch (fat->bits)
    {
        case 12:
            return cluster + cluster / 2;
        case 16:
            return cluster * 2;
        default:
            return cluster * 4;
    }
}

static uint32_t end_of_chain_minimum(struct fat_state * fat)
{
    return (fat->bits == 12) ? 0xFF8 : (fat->bits == 16) ? 0xFFF8 : 0x0FFFFFF8;
}

static uint32_t end_of_chain(struct fat_state * fat)
{
    return (fat->bits == 12) ? 0xFFF : (fat->bits == 16) ? 0xFFFF : 0x0FFFFFFF;
}

static uint8_t is_cluster(struct fat_state * fat, uint32_t value)
{
    return value >= 2 && value - 2 < fat->cluster_count;
}

// The FAT that is read: the active one when mirroring is off
static uint32_t read_fat_start(struct fat_state * fat)
{
    uint32_t copy = (fat->active_fat == 0xFF) ? 0 : fat->active_fat;

    return fat->fat_start + copy * fat->fat_sectors;
}

static uint8_t read_entry(struct vfs_volume * volume, uint32_t cluster, uint32_t * value)
{
    struct fat_state * fat = state(volume);

    if (cluster >= fat->cluster_count + 2)
    {
        return damaged(volume);
    }

    uint32_t offset = entry_offset(fat, cluster);
    uint32_t number = offset >> SECTOR_SHIFT;
    uint32_t in_sector = offset & (BLOCK_SECTOR_SIZE - 1);
    uint32_t bytes = (fat->bits == 32) ? 4 : 2;

    if (window_volume != volume || number < window_sector || number - window_sector >= window_count ||
        (number - window_sector) * BLOCK_SECTOR_SIZE + in_sector + bytes > window_count * BLOCK_SECTOR_SIZE)
    {
        window_volume = NULL;

        uint32_t start = read_fat_start(fat);
        uint8_t result = read_sector(volume, start + number, window);

        if (result != VFS_OK)
        {
            return result;
        }

        window_count = 1;

        if (number + 1 < fat->fat_sectors)
        {
            result = read_sector(volume, start + number + 1, window + BLOCK_SECTOR_SIZE);

            if (result != VFS_OK)
            {
                return result;
            }

            window_count = 2;
        }

        window_volume = volume;
        window_sector = number;
    }

    const uint8_t * data = window + (number - window_sector) * BLOCK_SECTOR_SIZE + in_sector;

    if (fat->bits == 12)
    {
        uint16_t word = fs_get16(data);
        *value = (cluster & 1) ? (uint32_t) (word >> 4) : (uint32_t) (word & 0x0FFF);
    }
    else if (fat->bits == 16)
    {
        *value = fs_get16(data);
    }
    else
    {
        *value = fs_get32(data) & 0x0FFFFFFF;
    }

    return VFS_OK;
}

// Changes count bytes (at most 4) at offset of one FAT copy
static uint8_t write_fat_bytes(struct vfs_volume * volume, uint32_t start, uint32_t offset, const uint8_t * bytes,
                               const uint8_t * masks, uint32_t count)
{
    uint32_t done = 0;

    while (done < count)
    {
        uint32_t number = (offset + done) >> SECTOR_SHIFT;
        uint8_t result = read_sector(volume, start + number, work);

        if (result != VFS_OK)
        {
            return result;
        }

        while (done < count && ((offset + done) >> SECTOR_SHIFT) == number)
        {
            uint32_t at = (offset + done) & (BLOCK_SECTOR_SIZE - 1);

            work[at] = (uint8_t) ((work[at] & ~masks[done]) | (bytes[done] & masks[done]));
            done++;
        }

        result = write_sector(volume, start + number, work);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    return VFS_OK;
}

// Writes the entry into each FAT copy (or only the active one)
static uint8_t write_entry(struct vfs_volume * volume, uint32_t cluster, uint32_t value)
{
    struct fat_state * fat = state(volume);
    uint8_t bytes[4];
    uint8_t masks[4];
    uint32_t count = 0;
    uint32_t offset = entry_offset(fat, cluster);

    if (cluster >= fat->cluster_count + 2)
    {
        return damaged(volume);
    }

    if (fat->bits == 12)
    {
        // An odd cluster has the high 12 bits of its two bytes
        uint16_t word = (uint16_t) ((cluster & 1) ? (value << 4) : (value & 0x0FFF));
        uint16_t mask = (uint16_t) ((cluster & 1) ? 0xFFF0 : 0x0FFF);

        fs_put16(bytes, word);
        fs_put16(masks, mask);
        count = 2;
    }
    else if (fat->bits == 16)
    {
        fs_put16(bytes, (uint16_t) value);
        fs_put16(masks, 0xFFFF);
        count = 2;
    }
    else
    {
        // The high 4 bits of a FAT32 entry are kept
        fs_put32(bytes, value & 0x0FFFFFFF);
        fs_put32(masks, 0x0FFFFFFF);
        count = 4;
    }

    for (uint8_t copy = 0; copy < fat->fat_count; copy++)
    {
        if (fat->active_fat != 0xFF && copy != fat->active_fat)
        {
            continue;
        }

        uint8_t result = write_fat_bytes(volume, fat->fat_start + copy * fat->fat_sectors, offset, bytes, masks,
                                         count);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    return VFS_OK;
}

// The cluster after this one; 0 at the end of the chain
static uint8_t next_cluster(struct vfs_volume * volume, uint32_t cluster, uint32_t * next)
{
    struct fat_state * fat = state(volume);
    uint32_t value = 0;
    uint8_t result = read_entry(volume, cluster, &value);

    if (result != VFS_OK)
    {
        return result;
    }

    if (value >= end_of_chain_minimum(fat))
    {
        *next = 0;
        return VFS_OK;
    }

    // Free, reserved, bad (FF7h, FFF7h, 0FFFFFF7h) or outside the volume
    if (!is_cluster(fat, value))
    {
        return damaged(volume);
    }

    *next = value;
    return VFS_OK;
}

static uint32_t cluster_sector(struct fat_state * fat, uint32_t cluster)
{
    return fat->data_start + ((cluster - 2) << fat->cluster_shift);
}

// Finds the cluster with the index in the chain of the node, going on from
// the node's cursor when it can. VFS_END if the chain is shorter.
static uint8_t cluster_at(struct vfs_volume * volume, struct vfs_node * node, uint32_t index, uint32_t * cluster)
{
    struct fat_state * fat = state(volume);
    uint32_t current = node->first;
    uint32_t at = 0;

    if (index >= fat->cluster_count)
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

    if (!is_cluster(fat, current))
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

// The sector that has the byte at position of a directory
static uint8_t directory_sector(struct vfs_volume * volume, struct vfs_node * directory, uint32_t position,
                                uint32_t * number)
{
    struct fat_state * fat = state(volume);

    if (directory->flags & VFS_NODE_FIXED_ROOT)
    {
        if ((position >> SECTOR_SHIFT) >= fat->root_sectors)
        {
            return VFS_END;
        }

        *number = fat->root_start + (position >> SECTOR_SHIFT);
        return VFS_OK;
    }

    if (position >= MAX_DIRECTORY_BYTES)
    {
        return VFS_END;
    }

    uint32_t cluster = 0;
    uint8_t result = cluster_at(volume, directory, position >> (fat->cluster_shift + SECTOR_SHIFT), &cluster);

    if (result != VFS_OK)
    {
        return result;
    }

    *number = cluster_sector(fat, cluster) + ((position >> SECTOR_SHIFT) & ((1U << fat->cluster_shift) - 1));
    return VFS_OK;
}

// Names and times

static uint8_t short_name_checksum(const uint8_t * name)
{
    uint8_t sum = 0;

    for (uint8_t i = 0; i < 11; i++)
    {
        sum = (uint8_t) (((sum & 1) << 7) + (sum >> 1) + name[i]);
    }

    return sum;
}

static void decode_time(uint16_t date, uint16_t time, struct vfs_time * result)
{
    if (date == 0)
    {
        result->year = 0;
        return;
    }

    result->year = (uint16_t) (1980 + (date >> 9));
    result->month = (uint8_t) ((date >> 5) & 0x0F);
    result->day = (uint8_t) (date & 0x1F);
    result->hour = (uint8_t) (time >> 11);
    result->minute = (uint8_t) ((time >> 5) & 0x3F);
    result->second = (uint8_t) ((time & 0x1F) * 2);
}

static uint16_t encode_date(const struct vfs_time * now)
{
    return (uint16_t) (((now->year - 1980) << 9) | (now->month << 5) | now->day);
}

static uint16_t encode_time(const struct vfs_time * now)
{
    return (uint16_t) ((now->hour << 11) | (now->minute << 5) | (now->second / 2));
}

// Writes the short name as text: "NAME.EXT" in UTF-8, in lower case where
// the NT flags say so (lower) or as stored (for short_name)
static void short_name_text(const uint8_t * raw, uint8_t nt_flags, char * text, uint32_t size)
{
    uint32_t length = 0;
    uint32_t base = 8;
    uint32_t extension = 3;

    text[0] = '\0';

    while (base > 0 && raw[base - 1] == ' ')
    {
        base--;
    }

    while (extension > 0 && raw[8 + extension - 1] == ' ')
    {
        extension--;
    }

    for (uint32_t i = 0; i < base + extension; i++)
    {
        uint32_t index = (i < base) ? i : 8 + (i - base);
        uint8_t byte = raw[index];
        uint8_t lower = (i < base) ? (nt_flags & NT_LOWER_BASE) : (nt_flags & NT_LOWER_EXTENSION);

        if (i == base && !fs_utf8_append(text, size, &length, '.'))
        {
            return;
        }

        // 05h stands for E5h in the first byte
        if (index == 0 && byte == 0x05)
        {
            byte = 0xE5;
        }

        uint16_t character = (byte < 0x20) ? '?' : fs_cp437_to_unicode(byte);

        // As other systems do, the NT flags make all letters lower case
        if (lower)
        {
            character = fs_downcase(character);
        }

        if (!fs_utf8_append(text, size, &length, character))
        {
            return;
        }
    }
}

// Reading directories

struct lfn_state
{
    uint8_t active;
    uint8_t total;       // Entries of the long name
    uint8_t expected;    // The sequence number that the next entry must have
    uint8_t checksum;
    uint32_t start;      // Position of its first entry
};

static void read_lfn_entry(const uint8_t * data, uint32_t position, struct lfn_state * lfn)
{
    uint8_t order = data[0];
    uint8_t sequence = order & 0x1F;

    if (order & 0x40)
    {
        if (sequence == 0 || sequence > LFN_MAX_ENTRIES)
        {
            lfn->active = 0;
            return;
        }

        lfn->active = 1;
        lfn->total = sequence;
        lfn->expected = sequence;
        lfn->checksum = data[13];
        lfn->start = position;
    }

    // An entry that does not go on from the one before it, as an
    // orphaned entry of a deleted name, ends the long name
    if (!lfn->active || sequence != lfn->expected || data[13] != lfn->checksum || data[12] != 0 ||
        fs_get16(data + 26) != 0)
    {
        lfn->active = 0;
        return;
    }

    static const uint8_t offsets[LFN_UNITS_PER_ENTRY] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    uint16_t * units = lfn_units + (sequence - 1) * LFN_UNITS_PER_ENTRY;

    for (uint8_t i = 0; i < LFN_UNITS_PER_ENTRY; i++)
    {
        units[i] = fs_get16(data + offsets[i]);
    }

    lfn->expected--;
}

// The length of the long name read, or 0 if it is not usable
static uint32_t lfn_length(const struct lfn_state * lfn)
{
    uint32_t total = lfn->total * LFN_UNITS_PER_ENTRY;
    uint32_t length = 0;

    while (length < total && lfn_units[length] != 0x0000)
    {
        length++;
    }

    if (length == 0 || length > LFN_MAX_UNITS)
    {
        return 0;
    }

    return length;
}

static uint8_t is_dot_entry(const uint8_t * data)
{
    return fs_equal(data, ".          ", 11) || fs_equal(data, "..         ", 11);
}

// Returns the next entry of the directory from *position: VFS_OK, VFS_END
// or an error. With dots, "." and ".." are returned too.
static uint8_t next_entry(struct vfs_volume * volume, struct vfs_node * directory, uint32_t * position,
                          struct vfs_dir_entry * entry, uint8_t dots)
{
    struct fat_state * fat = state(volume);
    struct lfn_state lfn = { 0 };

    while (1)
    {
        uint32_t at = *position;
        uint32_t number = 0;
        uint8_t result = directory_sector(volume, directory, at, &number);

        if (result != VFS_OK)
        {
            return result;
        }

        const uint8_t * sector_data = get_directory_sector(volume, number, &result);

        if (sector_data == NULL)
        {
            return result;
        }

        const uint8_t * data = sector_data + (at & (BLOCK_SECTOR_SIZE - 1));

        if (data[0] == 0x00)
        {
            // The end of the directory; *position stays at the end marker
            return VFS_END;
        }

        *position = at + ENTRY_SIZE;

        if (data[0] == 0xE5)
        {
            lfn.active = 0;
            continue;
        }

        uint8_t attributes = data[11];

        if ((attributes & ATTRIBUTE_LFN_MASK) == ATTRIBUTE_LFN)
        {
            read_lfn_entry(data, at, &lfn);
            continue;
        }

        // The volume label
        if (attributes & VFS_ATTRIBUTE_VOLUME_ID)
        {
            lfn.active = 0;
            continue;
        }

        if (is_dot_entry(data) && !dots)
        {
            lfn.active = 0;
            continue;
        }

        fs_copy(raw_short_name, data, 11);
        fs_fill(entry, 0, sizeof(struct vfs_dir_entry));

        short_name_text(data, 0, entry->short_name, VFS_SHORT_NAME_SIZE);

        uint32_t length = 0;

        if (lfn.active && lfn.expected == 0 && lfn.checksum == short_name_checksum(data))
        {
            length = lfn_length(&lfn);
        }

        if (length > 0)
        {
            fs_utf16_to_utf8(lfn_units, length, entry->name, VFS_NAME_SIZE);
            entry->node.entry_position = lfn.start;
            entry->node.entry_count = (uint8_t) (lfn.total + 1);
        }
        else
        {
            short_name_text(data, data[12], entry->name, VFS_NAME_SIZE);
            entry->node.entry_position = at;
            entry->node.entry_count = 1;
        }

        entry->attributes = attributes;
        decode_time(fs_get16(data + 24), fs_get16(data + 22), &entry->modified);

        uint32_t first = fs_get16(data + 26);

        if (fat->bits == 32)
        {
            first |= (uint32_t) fs_get16(data + 20) << 16;
        }

        entry->node.is_directory = (attributes & VFS_ATTRIBUTE_DIRECTORY) != 0;
        entry->node.first = first;
        entry->node.size = entry->node.is_directory ? 0 : fs_get32(data + 28);
        entry->node.valid_size = entry->node.size;
        entry->node.parent_first = directory->first;
        entry->node.parent_flags = directory->flags;

        return VFS_OK;
    }
}

static uint8_t fat_root(struct vfs_volume * volume, struct vfs_node * root)
{
    struct fat_state * fat = state(volume);

    fs_fill(root, 0, sizeof(struct vfs_node));
    root->is_directory = 1;
    root->flags = VFS_NODE_ROOT;

    if (fat->bits == 32)
    {
        root->first = fat->root_cluster;
    }
    else
    {
        root->flags |= VFS_NODE_FIXED_ROOT;
    }

    return VFS_OK;
}

static uint8_t fat_read_directory(struct vfs_volume * volume, struct vfs_node * directory, uint32_t * position,
                                  struct vfs_dir_entry * entry)
{
    if (!directory->is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    return next_entry(volume, directory, position, entry, 0);
}

static uint8_t fat_lookup(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                          uint32_t length, struct vfs_dir_entry * entry)
{
    uint32_t position = 0;
    uint8_t result = 0;

    while ((result = next_entry(volume, directory, &position, entry, 0)) == VFS_OK)
    {
        uint32_t name_length = 0;
        uint32_t short_length = 0;

        while (entry->name[name_length] != '\0')
        {
            name_length++;
        }

        while (entry->short_name[short_length] != '\0')
        {
            short_length++;
        }

        if (fs_names_equal(name, length, entry->name, name_length) ||
            fs_names_equal(name, length, entry->short_name, short_length))
        {
            return VFS_OK;
        }
    }

    return (result == VFS_END) ? VFS_ERROR_NOT_FOUND : result;
}

static uint8_t fat_read(struct vfs_volume * volume, struct vfs_node * file, uint64_t offset, void * buffer,
                        uint32_t size, uint32_t * done)
{
    struct fat_state * fat = state(volume);
    uint8_t * to = (uint8_t *) buffer;
    uint32_t cluster_bits = fat->cluster_shift + SECTOR_SHIFT;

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

    // A file cannot have more clusters than the volume
    if (((file->size - 1) >> cluster_bits) >= fat->cluster_count)
    {
        return damaged(volume);
    }

    uint32_t position = (uint32_t) offset;

    while (*done < size)
    {
        uint32_t cluster = 0;
        uint8_t result = cluster_at(volume, file, position >> cluster_bits, &cluster);

        if (result == VFS_END)
        {
            // The chain is shorter than the size says
            return damaged(volume);
        }

        if (result != VFS_OK)
        {
            return result;
        }

        uint32_t in_cluster = (position >> SECTOR_SHIFT) & ((1U << fat->cluster_shift) - 1);
        uint32_t number = cluster_sector(fat, cluster) + in_cluster;
        uint32_t in_sector = position & (BLOCK_SECTOR_SIZE - 1);
        uint32_t left = size - *done;

        if (in_sector == 0 && left >= BLOCK_SECTOR_SIZE)
        {
            // Whole sectors go straight into the buffer
            uint32_t count = left >> SECTOR_SHIFT;
            uint32_t in_cluster_left = (1U << fat->cluster_shift) - in_cluster;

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
            position += count << SECTOR_SHIFT;
            continue;
        }

        result = read_sector(volume, number, work);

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
        position += part;
    }

    return VFS_OK;
}

// Free space

static uint8_t count_free(struct vfs_volume * volume)
{
    struct fat_state * fat = state(volume);
    uint32_t count = 0;

    for (uint32_t cluster = 2; cluster - 2 < fat->cluster_count; cluster++)
    {
        uint32_t value = 0;
        uint8_t result = read_entry(volume, cluster, &value);

        if (result != VFS_OK)
        {
            return result;
        }

        if (value == 0)
        {
            count++;
        }
    }

    fat->free_count = count;
    return VFS_OK;
}

static uint8_t fat_space(struct vfs_volume * volume, uint64_t * total, uint64_t * free)
{
    struct fat_state * fat = state(volume);
    uint32_t cluster_bits = fat->cluster_shift + SECTOR_SHIFT;

    if (fat->free_count == FS_UNKNOWN_COUNT)
    {
        uint8_t result = count_free(volume);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    *total = (uint64_t) fat->cluster_count << cluster_bits;
    *free = (uint64_t) fat->free_count << cluster_bits;

    return VFS_OK;
}

// Writing

// Clears (dirty) or sets (clean) the clean bit of FAT[1] of FAT16 and
// FAT32, around each change of the volume
static uint8_t mark_clean(struct vfs_volume * volume, uint8_t clean)
{
    struct fat_state * fat = state(volume);

    if (fat->bits == 12 || !fat->clean_bits)
    {
        return VFS_OK;
    }

    uint32_t value = 0;
    uint32_t bit = (fat->bits == 16) ? FAT16_CLEAN : FAT32_CLEAN;
    uint8_t result = read_entry(volume, 1, &value);

    if (result != VFS_OK)
    {
        return result;
    }

    return write_entry(volume, 1, clean ? (value | bit) : (value & ~bit));
}

static uint8_t update_fsinfo(struct vfs_volume * volume)
{
    struct fat_state * fat = state(volume);

    if (fat->fsinfo_sector == 0)
    {
        return VFS_OK;
    }

    // FSInfo gets a right count, never the "unknown" one
    uint8_t result = (fat->free_count == FS_UNKNOWN_COUNT) ? count_free(volume) : VFS_OK;

    if (result != VFS_OK)
    {
        return result;
    }

    result = read_sector(volume, fat->fsinfo_sector, work);

    if (result != VFS_OK)
    {
        return result;
    }

    if (fs_get32(work) != FSINFO_LEAD || fs_get32(work + 484) != FSINFO_STRUCTURE ||
        fs_get32(work + 508) != FSINFO_TRAIL)
    {
        return VFS_OK;
    }

    fs_put32(work + 488, fat->free_count);
    fs_put32(work + 492, fat->next_free);

    return write_sector(volume, fat->fsinfo_sector, work);
}

// Finds a free cluster from the search start, other than the ones of
// skip. VFS_ERROR_DISK_FULL if there is none.
static uint8_t find_free_cluster(struct vfs_volume * volume, const uint32_t * skip, uint32_t skip_count,
                                 uint32_t * found)
{
    struct fat_state * fat = state(volume);
    uint32_t start = is_cluster(fat, fat->next_free) ? fat->next_free : 2;

    for (uint32_t i = 0; i < fat->cluster_count; i++)
    {
        uint32_t cluster = 2 + (start - 2 + i) % fat->cluster_count;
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

        uint8_t result = read_entry(volume, cluster, &value);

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

    // The whole FAT was searched: only the skipped clusters are free, so
    // a free count from FSInfo that said more was wrong
    fat->free_count = skip_count;
    return VFS_ERROR_DISK_FULL;
}

static uint8_t zero_cluster(struct vfs_volume * volume, uint32_t cluster)
{
    struct fat_state * fat = state(volume);
    uint32_t first = cluster_sector(fat, cluster);

    fs_fill(work, 0, BLOCK_SECTOR_SIZE);

    for (uint32_t i = 0; i < (1U << fat->cluster_shift); i++)
    {
        uint8_t result = write_sector(volume, first + i, work);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    return VFS_OK;
}

// Writes count entries from position of the directory, a sector at a time
static uint8_t write_entries(struct vfs_volume * volume, struct vfs_node * directory, uint32_t position,
                             const uint8_t * entries, uint32_t count)
{
    uint32_t done = 0;

    while (done < count)
    {
        uint32_t number = 0;
        uint8_t result = directory_sector(volume, directory, position + done * ENTRY_SIZE, &number);

        if (result == VFS_END)
        {
            return damaged(volume);
        }

        if (result != VFS_OK)
        {
            return result;
        }

        result = read_sector(volume, number, work);

        if (result != VFS_OK)
        {
            return result;
        }

        do
        {
            uint32_t at = (position + done * ENTRY_SIZE) & (BLOCK_SECTOR_SIZE - 1);

            fs_copy(work + at, entries + done * ENTRY_SIZE, ENTRY_SIZE);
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

// Marks count entries from position as deleted
static uint8_t delete_entries(struct vfs_volume * volume, struct vfs_node * directory, uint32_t position,
                              uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t number = 0;
        uint32_t at = position + i * ENTRY_SIZE;
        uint8_t result = directory_sector(volume, directory, at, &number);

        if (result == VFS_END)
        {
            return damaged(volume);
        }

        if (result != VFS_OK)
        {
            return result;
        }

        result = read_sector(volume, number, work);

        if (result != VFS_OK)
        {
            return result;
        }

        work[at & (BLOCK_SECTOR_SIZE - 1)] = 0xE5;

        result = write_sector(volume, number, work);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    return VFS_OK;
}

// Characters that long names cannot have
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

// Characters that long names may have but short names may not
static uint8_t is_long_only_character(uint16_t character)
{
    switch (character)
    {
        case '+':
        case ',':
        case ';':
        case '=':
        case '[':
        case ']':
            return 1;
        default:
            return 0;
    }
}

// What a new name needs: its short name, its NT flags, whether it needs a
// long name and whether the short name needs a numeric tail
struct short_plan
{
    uint8_t name[11];
    uint8_t base_length;   // Characters of the base before a tail
    uint8_t nt_flags;
    uint8_t needs_lfn;
    uint8_t needs_tail;
};

// Adds the case of a character to *lower and *upper; returns 1 if it has a
// case that the NT flags cannot show (a letter other than A-Z)
static uint8_t note_case(uint16_t character, uint8_t * lower, uint8_t * upper)
{
    if (character >= 'a' && character <= 'z')
    {
        *lower = 1;
    }
    else if (character >= 'A' && character <= 'Z')
    {
        *upper = 1;
    }
    else if (character >= 0x80 && fs_upcase(character) != character)
    {
        return 1;
    }

    return 0;
}

// The basis-name algorithm of the FAT specification
static void plan_short_name(const uint16_t * units, uint32_t count, struct short_plan * plan)
{
    uint32_t start = 0;
    uint32_t last_dot = count;
    uint8_t lossy = 0;
    uint8_t base_lower = 0;
    uint8_t base_upper = 0;
    uint8_t extension_lower = 0;
    uint8_t extension_upper = 0;
    uint8_t other_case = 0;
    uint32_t base = 0;
    uint32_t extension = 0;

    fs_fill(plan->name, ' ', 11);
    plan->nt_flags = 0;
    plan->needs_lfn = 0;
    plan->needs_tail = 0;

    // Leading dots are left out
    while (start < count && units[start] == '.')
    {
        start++;
        lossy = 1;
    }

    for (uint32_t i = start; i < count; i++)
    {
        if (units[i] == '.')
        {
            last_dot = i;
        }
    }

    for (uint32_t i = start; i < count; i++)
    {
        uint16_t character = units[i];
        uint8_t in_extension = (last_dot < count && i > last_dot);

        if (i == last_dot)
        {
            continue;
        }

        if (character == ' ' || (character == '.' && !in_extension))
        {
            // Spaces, and dots other than the last one, are left out
            lossy = 1;
            continue;
        }

        if (in_extension)
        {
            other_case |= note_case(character, &extension_lower, &extension_upper);
        }
        else
        {
            other_case |= note_case(character, &base_lower, &base_upper);
        }

        uint8_t byte = fs_unicode_to_cp437(fs_upcase(character));

        if (byte == 0 || is_long_only_character(character) || character >= 0xD800)
        {
            byte = '_';
            lossy = 1;
        }

        if (in_extension)
        {
            if (extension < 3)
            {
                plan->name[8 + extension] = byte;
            }
            else
            {
                lossy = 1;
            }
            extension++;
        }
        else
        {
            if (base < 8)
            {
                plan->name[base] = byte;
            }
            else
            {
                lossy = 1;
            }
            base++;
        }
    }

    if (base == 0)
    {
        // Nothing was left for the base, such as with "+.txt" made lossy
        // above: it becomes "_"
        plan->name[0] = '_';
        base = 1;
        lossy = 1;
    }

    // E5h in the first byte would mean "deleted"
    if (plan->name[0] == 0xE5)
    {
        plan->name[0] = 0x05;
    }

    plan->base_length = (uint8_t) ((base > 8) ? 8 : base);

    if (lossy)
    {
        plan->needs_lfn = 1;
        plan->needs_tail = 1;
        return;
    }

    // A name that fits 8.3: its case can be kept with the NT flags if each
    // part has only one case
    if (other_case || (base_lower && base_upper) || (extension_lower && extension_upper))
    {
        plan->needs_lfn = 1;
        return;
    }

    if (base_lower)
    {
        plan->nt_flags |= NT_LOWER_BASE;
    }

    if (extension_lower)
    {
        plan->nt_flags |= NT_LOWER_EXTENSION;
    }
}

static uint32_t tail_digits(uint32_t number)
{
    uint32_t digits = 1;

    while (number >= 10)
    {
        number /= 10;
        digits++;
    }

    return digits;
}

// Writes the short name with the numeric tail "~number"
static void apply_tail(const struct short_plan * plan, uint32_t number, uint8_t * name)
{
    uint32_t digits = tail_digits(number);
    uint32_t keep = plan->base_length;

    if (keep > 8 - 1 - digits)
    {
        keep = 8 - 1 - digits;
    }

    fs_copy(name, plan->name, 11);

    for (uint32_t i = keep; i < 8; i++)
    {
        name[i] = ' ';
    }

    name[keep] = '~';

    for (uint32_t i = 0; i < digits; i++)
    {
        name[keep + digits - i] = (uint8_t) ('0' + number % 10);
        number /= 10;
    }
}

// If the short name of a directory entry is the basis name with a numeric
// tail, returns the number of the tail, or else 0
static uint32_t tail_of(const struct short_plan * plan, const uint8_t * existing)
{
    if (!fs_equal(existing + 8, plan->name + 8, 3))
    {
        return 0;
    }

    // The last '~': the basis name may have one of its own
    for (uint32_t back = 0; back < 8; back++)
    {
        uint32_t keep = 7 - back;

        if (existing[keep] != '~')
        {
            continue;
        }

        uint32_t number = 0;
        uint32_t digits = 0;
        uint32_t i = keep + 1;

        while (i < 8 && existing[i] >= '0' && existing[i] <= '9')
        {
            number = number * 10 + (existing[i] - '0');
            digits++;
            i++;
        }

        while (i < 8 && existing[i] == ' ')
        {
            i++;
        }

        if (digits == 0 || i != 8 || number == 0 || number > MAX_TAIL)
        {
            return 0;
        }

        uint32_t expected_keep = plan->base_length;

        if (expected_keep > 8 - 1 - digits)
        {
            expected_keep = 8 - 1 - digits;
        }

        if (keep == expected_keep && fs_equal(existing, plan->name, keep))
        {
            return number;
        }

        return 0;
    }

    return 0;
}

// Chooses the short name: the basis name if no other entry has it, or the
// basis name with the first free numeric tail
static uint8_t choose_short_name(struct vfs_volume * volume, struct vfs_node * parent, struct short_plan * plan)
{
    uint32_t position = 0;
    uint8_t basis_taken = 0;
    uint8_t result = 0;

    fs_fill(tails_used, 0, sizeof(tails_used));

    while ((result = next_entry(volume, parent, &position, &scratch_entry, 1)) == VFS_OK)
    {
        if (fs_equal(raw_short_name, plan->name, 11))
        {
            basis_taken = 1;
        }

        uint32_t number = tail_of(plan, raw_short_name);

        if (number != 0)
        {
            tails_used[number / 8] |= (uint8_t) (1 << (number % 8));
        }
    }

    if (result != VFS_END)
    {
        return result;
    }

    if (!plan->needs_tail && !basis_taken)
    {
        return VFS_OK;
    }

    for (uint32_t number = 1; number <= MAX_TAIL; number++)
    {
        if (!(tails_used[number / 8] & (1 << (number % 8))))
        {
            apply_tail(plan, number, plan->name);
            plan->needs_lfn = 1;
            plan->nt_flags = 0;
            return VFS_OK;
        }
    }

    return VFS_ERROR_EXISTS;
}

// Finds count free entries one after another in the directory. Sets
// *position to the first of them and *grow to the clusters to add for
// them at the end of the directory.
static uint8_t find_free_entries(struct vfs_volume * volume, struct vfs_node * directory, uint32_t count,
                                 uint32_t * position, uint32_t * grow)
{
    struct fat_state * fat = state(volume);
    uint32_t at = 0;
    uint32_t run_start = 0;
    uint32_t run = 0;

    while (1)
    {
        uint32_t number = 0;
        uint8_t result = directory_sector(volume, directory, at, &number);

        if (result == VFS_END)
        {
            break;
        }

        if (result != VFS_OK)
        {
            return result;
        }

        const uint8_t * data = get_directory_sector(volume, number, &result);

        if (data == NULL)
        {
            return result;
        }

        uint8_t first = data[at & (BLOCK_SECTOR_SIZE - 1)];

        if (first == 0x00 || first == 0xE5)
        {
            if (run == 0)
            {
                run_start = at;
            }

            run++;

            if (run == count)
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

    if (directory->flags & VFS_NODE_FIXED_ROOT)
    {
        return VFS_ERROR_ROOT_FULL;
    }

    uint32_t cluster_bytes = 1U << (fat->cluster_shift + SECTOR_SHIFT);
    uint32_t needed = (count - run) * ENTRY_SIZE;
    uint32_t clusters = (needed + cluster_bytes - 1) / cluster_bytes;

    if (at + clusters * cluster_bytes > MAX_DIRECTORY_BYTES)
    {
        return VFS_ERROR_DIRECTORY_FULL;
    }

    *position = (run > 0) ? run_start : at;
    *grow = clusters;

    return VFS_OK;
}

// The last cluster of the chain of a directory
static uint8_t last_cluster(struct vfs_volume * volume, uint32_t first, uint32_t * last)
{
    struct fat_state * fat = state(volume);
    uint32_t current = first;

    if (!is_cluster(fat, current))
    {
        return damaged(volume);
    }

    for (uint32_t steps = 0; steps <= fat->cluster_count; steps++)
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
            return VFS_OK;
        }

        current = next;
    }

    // Longer than the volume: the chain loops
    return damaged(volume);
}

static void make_short_entry(uint8_t * data, const uint8_t * name, uint8_t nt_flags, uint32_t cluster,
                             const struct vfs_time * now, uint8_t bits)
{
    uint16_t date = encode_date(now);
    uint16_t time = encode_time(now);

    fs_fill(data, 0, ENTRY_SIZE);
    fs_copy(data, name, 11);
    data[11] = VFS_ATTRIBUTE_DIRECTORY;
    data[12] = nt_flags;
    data[13] = (uint8_t) ((now->second & 1) * 100);  // Tenths of seconds of the creation time
    fs_put16(data + 14, time);
    fs_put16(data + 16, date);
    fs_put16(data + 18, date);
    fs_put16(data + 20, (bits == 32) ? (uint16_t) (cluster >> 16) : 0);
    fs_put16(data + 22, time);
    fs_put16(data + 24, date);
    fs_put16(data + 26, (uint16_t) cluster);
}

// Checks the name and converts it to UTF-16 units in new_units
static uint8_t check_new_name(const char * name, uint32_t length, uint32_t * count)
{
    *count = fs_utf8_to_utf16(name, length, new_units, LFN_MAX_UNITS);

    if (*count == FS_INVALID_UNITS || *count == 0)
    {
        return VFS_ERROR_INVALID_NAME;
    }

    for (uint32_t i = 0; i < *count; i++)
    {
        if (is_invalid_character(new_units[i]))
        {
            return VFS_ERROR_INVALID_NAME;
        }
    }

    // Names cannot end with a dot or a space, nor start with a space
    if (new_units[*count - 1] == '.' || new_units[*count - 1] == ' ' || new_units[0] == ' ')
    {
        return VFS_ERROR_INVALID_NAME;
    }

    return VFS_OK;
}

static uint8_t fat_make_directory(struct vfs_volume * volume, struct vfs_node * parent, const char * name,
                                  uint32_t length)
{
    struct fat_state * fat = state(volume);
    struct short_plan plan;
    uint32_t unit_count = 0;
    uint8_t result = check_new_name(name, length, &unit_count);

    if (result != VFS_OK)
    {
        return result;
    }

    result = fat_lookup(volume, parent, name, length, &scratch_entry);

    if (result == VFS_OK)
    {
        return VFS_ERROR_EXISTS;
    }

    if (result != VFS_ERROR_NOT_FOUND)
    {
        return result;
    }

    plan_short_name(new_units, unit_count, &plan);
    result = choose_short_name(volume, parent, &plan);

    if (result != VFS_OK)
    {
        return result;
    }

    uint32_t lfn_entries = plan.needs_lfn ? (unit_count + LFN_UNITS_PER_ENTRY - 1) / LFN_UNITS_PER_ENTRY : 0;
    uint32_t entry_count = lfn_entries + 1;
    uint32_t position = 0;
    uint32_t grow = 0;

    result = find_free_entries(volume, parent, entry_count, &position, &grow);

    if (result != VFS_OK)
    {
        return result;
    }

    // The clusters: the new directory's, and those that the parent grows by
    uint32_t clusters[3] = { 0, 0, 0 };

    for (uint32_t i = 0; i < 1 + grow; i++)
    {
        result = find_free_cluster(volume, clusters, i, &clusters[i]);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    uint32_t parent_last = 0;

    // The parent's chain must be sound before it is written to, even if
    // only its first cluster changes
    if (!(parent->flags & VFS_NODE_FIXED_ROOT))
    {
        result = last_cluster(volume, parent->first, &parent_last);

        if (result != VFS_OK)
        {
            return result;
        }
    }

    struct vfs_time now;
    vfs_now(&now);

    // All checks are done; from here on the volume is changed. The new
    // clusters are written and marked as used before anything points to
    // them, so an interruption leaves at worst lost clusters.
    result = mark_clean(volume, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    // The new directory with "." and ".."
    uint32_t directory_cluster = clusters[0];

    result = zero_cluster(volume, directory_cluster);

    if (result == VFS_OK)
    {
        uint8_t * dots = new_entries;
        uint32_t parent_cluster = (parent->flags & VFS_NODE_ROOT) ? 0 : parent->first;

        make_short_entry(dots, (const uint8_t *) ".          ", 0, directory_cluster, &now, fat->bits);
        make_short_entry(dots + ENTRY_SIZE, (const uint8_t *) "..         ", 0, parent_cluster, &now, fat->bits);
        fs_fill(work, 0, BLOCK_SECTOR_SIZE);
        fs_copy(work, dots, 2 * ENTRY_SIZE);
        result = write_sector(volume, cluster_sector(fat, directory_cluster), work);
    }

    if (result == VFS_OK)
    {
        result = write_entry(volume, directory_cluster, end_of_chain(fat));
    }

    // The clusters that the parent grows by, linked to its end last
    for (uint32_t i = 0; i < grow && result == VFS_OK; i++)
    {
        uint32_t cluster = clusters[1 + i];

        result = zero_cluster(volume, cluster);

        if (result == VFS_OK)
        {
            result = write_entry(volume, cluster, (i + 1 < grow) ? clusters[2 + i] : end_of_chain(fat));
        }
    }

    if (grow > 0 && result == VFS_OK)
    {
        result = write_entry(volume, parent_last, clusters[1]);
    }

    // The entries: the long name entries, in reverse order, then the short one
    if (result == VFS_OK)
    {
        uint8_t checksum = short_name_checksum(plan.name);
        static const uint8_t offsets[LFN_UNITS_PER_ENTRY] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

        for (uint32_t i = 0; i < lfn_entries; i++)
        {
            uint32_t sequence = lfn_entries - i;
            uint8_t * data = new_entries + i * ENTRY_SIZE;

            fs_fill(data, 0, ENTRY_SIZE);
            data[0] = (uint8_t) (sequence | ((i == 0) ? 0x40 : 0));
            data[11] = ATTRIBUTE_LFN;
            data[13] = checksum;

            for (uint32_t j = 0; j < LFN_UNITS_PER_ENTRY; j++)
            {
                uint32_t index = (sequence - 1) * LFN_UNITS_PER_ENTRY + j;
                uint16_t unit = (index < unit_count) ? new_units[index] : (index == unit_count) ? 0x0000 : 0xFFFF;

                fs_put16(data + offsets[j], unit);
            }
        }

        make_short_entry(new_entries + lfn_entries * ENTRY_SIZE, plan.name, plan.nt_flags, directory_cluster, &now,
                         fat->bits);

        // The parent's cursor may not know the clusters it grew by
        parent->cursor_cluster = 0;
        result = write_entries(volume, parent, position, new_entries, entry_count);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    if (fat->free_count != FS_UNKNOWN_COUNT)
    {
        fat->free_count -= 1 + grow;
    }

    fat->next_free = clusters[grow];
    result = update_fsinfo(volume);

    if (result != VFS_OK)
    {
        return result;
    }

    return mark_clean(volume, 1);
}

static uint8_t fat_remove_directory(struct vfs_volume * volume, struct vfs_node * parent,
                                    struct vfs_dir_entry * entry)
{
    struct fat_state * fat = state(volume);
    struct vfs_node directory = entry->node;
    uint32_t position = 0;
    uint8_t result = 0;

    if (!is_cluster(fat, directory.first))
    {
        return damaged(volume);
    }

    // Empty: nothing but "." and ".."
    while ((result = next_entry(volume, &directory, &position, &scratch_entry, 1)) == VFS_OK)
    {
        if (!is_dot_entry(raw_short_name))
        {
            return VFS_ERROR_NOT_EMPTY;
        }
    }

    if (result != VFS_END)
    {
        return result;
    }

    // The chain must end properly before any of it is freed
    uint32_t last = 0;
    uint32_t chain_length = 0;
    uint32_t cluster = directory.first;

    result = last_cluster(volume, directory.first, &last);

    if (result == VFS_OK && !(parent->flags & VFS_NODE_FIXED_ROOT))
    {
        uint32_t parent_last = 0;

        result = last_cluster(volume, parent->first, &parent_last);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    result = mark_clean(volume, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    // The short entry first, then its long name entries, so that an
    // interruption leaves at worst orphaned long name entries
    uint32_t short_position = directory.entry_position + (directory.entry_count - 1) * ENTRY_SIZE;

    result = delete_entries(volume, parent, short_position, 1);

    if (result == VFS_OK && directory.entry_count > 1)
    {
        result = delete_entries(volume, parent, directory.entry_position, directory.entry_count - 1u);
    }

    // Then the clusters are freed: they are lost clusters until then
    while (result == VFS_OK && cluster != 0)
    {
        uint32_t next = 0;

        result = next_cluster(volume, cluster, &next);

        if (result == VFS_OK)
        {
            result = write_entry(volume, cluster, 0);
        }

        chain_length++;
        cluster = next;
    }

    if (result != VFS_OK)
    {
        return result;
    }

    if (fat->free_count != FS_UNKNOWN_COUNT)
    {
        fat->free_count += chain_length;
    }

    result = update_fsinfo(volume);

    if (result != VFS_OK)
    {
        return result;
    }

    return mark_clean(volume, 1);
}

static const struct vfs_operations fat_operations = {
    .root = fat_root,
    .read_directory = fat_read_directory,
    .lookup = fat_lookup,
    .read = fat_read,
    .make_directory = fat_make_directory,
    .remove_directory = fat_remove_directory,
    .space = fat_space,
};

// Mounting

static void copy_label(const uint8_t * raw, char * label)
{
    uint32_t length = 11;
    uint32_t used = 0;

    while (length > 0 && (raw[length - 1] == ' ' || raw[length - 1] == 0))
    {
        length--;
    }

    label[0] = '\0';

    if (length == 7 && fs_equal(raw, "NO NAME", 7))
    {
        return;
    }

    for (uint32_t i = 0; i < length; i++)
    {
        uint16_t character = (raw[i] < 0x20) ? '?' : fs_cp437_to_unicode(raw[i]);

        if (!fs_utf8_append(label, VFS_LABEL_SIZE, &used, character))
        {
            return;
        }
    }
}

// The volume label entry of the root directory, which comes before the
// label of the boot sector
static void read_label_entry(struct vfs_volume * volume)
{
    struct vfs_node root;
    uint32_t position = 0;

    fat_root(volume, &root);

    for (uint32_t i = 0; i < 4096; i++)
    {
        uint32_t number = 0;
        uint8_t result = directory_sector(volume, &root, position, &number);

        if (result != VFS_OK)
        {
            return;
        }

        const uint8_t * data = get_directory_sector(volume, number, &result);

        if (data == NULL)
        {
            return;
        }

        data += position & (BLOCK_SECTOR_SIZE - 1);

        if (data[0] == 0x00)
        {
            return;
        }

        if (data[0] != 0xE5 && (data[11] & ATTRIBUTE_LFN_MASK) != ATTRIBUTE_LFN &&
            (data[11] & (VFS_ATTRIBUTE_VOLUME_ID | VFS_ATTRIBUTE_DIRECTORY)) == VFS_ATTRIBUTE_VOLUME_ID)
        {
            copy_label(data, volume->label);
            return;
        }

        position += ENTRY_SIZE;
    }
}

uint8_t fat_mount(struct vfs_volume * volume, const uint8_t * boot)
{
    struct fat_state * fat = state(volume);

    forget_buffers();

    // A jump instruction and the signature of a boot sector
    if ((boot[0] != 0xEB && boot[0] != 0xE9) || boot[510] != 0x55 || boot[511] != 0xAA)
    {
        return VFS_ERROR_NO_FILE_SYSTEM;
    }

    uint32_t bytes_per_sector = fs_get16(boot + 11);
    uint32_t sectors_per_cluster = boot[13];
    uint32_t reserved = fs_get16(boot + 14);
    uint32_t fat_count = boot[16];
    uint32_t root_entries = fs_get16(boot + 17);
    uint32_t total = fs_get16(boot + 19);
    uint8_t media = boot[21];
    uint32_t fat_size = fs_get16(boot + 22);
    uint8_t byte_shift = fs_log2(bytes_per_sector);
    uint8_t cluster_log = fs_log2(sectors_per_cluster);

    if (byte_shift < 9 || byte_shift > 12 || cluster_log > 7 || reserved == 0 || fat_count == 0 ||
        fat_count > 4 || (media != 0xF0 && media < 0xF8))
    {
        return VFS_ERROR_NO_FILE_SYSTEM;
    }

    if (total == 0)
    {
        total = fs_get32(boot + 32);
    }

    if (fat_size == 0)
    {
        fat_size = fs_get32(boot + 36);
    }

    if (total == 0 || fat_size == 0)
    {
        return VFS_ERROR_NO_FILE_SYSTEM;
    }

    // The counts of the specification, in file system sectors
    uint32_t root_sectors = (root_entries * ENTRY_SIZE + bytes_per_sector - 1) >> byte_shift;
    uint64_t metadata = (uint64_t) reserved + (uint64_t) fat_count * fat_size + root_sectors;

    if (metadata >= total)
    {
        return VFS_ERROR_CORRUPT;
    }

    uint32_t clusters = (uint32_t) ((total - metadata) >> cluster_log);
    uint8_t bits = (clusters < 4085) ? 12 : (clusters < 65525) ? 16 : 32;
    uint8_t sector_shift = (uint8_t) (byte_shift - 9);

    if (clusters == 0)
    {
        return VFS_ERROR_CORRUPT;
    }

    // The BPB must agree with the type
    if (bits == 32)
    {
        if (fs_get16(boot + 22) != 0 || root_entries != 0 || fs_get16(boot + 42) != 0)
        {
            return VFS_ERROR_CORRUPT;
        }
    }
    else if (fs_get16(boot + 22) == 0 || root_entries == 0)
    {
        return VFS_ERROR_CORRUPT;
    }

    // The volume must be in its partition
    if (((uint64_t) total << sector_shift) > volume->partition.count)
    {
        return VFS_ERROR_CORRUPT;
    }

    // The FAT must have an entry for each cluster
    uint64_t entries = (uint64_t) clusters + 2;
    uint64_t needed = (bits == 12) ? (entries * 3 + 1) / 2 : entries * (bits / 8);

    if (((uint64_t) fat_size << byte_shift) < needed)
    {
        return VFS_ERROR_CORRUPT;
    }

    fs_fill(fat, 0, sizeof(struct fat_state));
    fat->bits = bits;
    fat->fat_count = (uint8_t) fat_count;
    fat->active_fat = 0xFF;
    fat->sector_shift = sector_shift;
    fat->cluster_shift = (uint8_t) (sector_shift + cluster_log);
    fat->fat_start = reserved << sector_shift;
    fat->fat_sectors = fat_size << sector_shift;
    fat->root_start = (uint32_t) ((reserved + fat_count * fat_size) << sector_shift);
    fat->root_sectors = root_sectors << sector_shift;
    fat->data_start = (uint32_t) (metadata << sector_shift);
    fat->cluster_count = clusters;
    fat->free_count = FS_UNKNOWN_COUNT;
    fat->next_free = 2;

    uint32_t label_offset = 43;
    uint8_t nt_byte = boot[37];
    uint8_t extended_signature = boot[38];

    if (bits == 32)
    {
        uint16_t flags = fs_get16(boot + 40);
        uint32_t fsinfo = fs_get16(boot + 48);

        fat->root_cluster = fs_get32(boot + 44);

        if (!is_cluster(fat, fat->root_cluster))
        {
            return VFS_ERROR_CORRUPT;
        }

        // Bit 7: only the FAT of bits 0-3 is in use
        if (flags & 0x80)
        {
            fat->active_fat = (uint8_t) (flags & 0x0F);

            if (fat->active_fat >= fat_count)
            {
                return VFS_ERROR_CORRUPT;
            }
        }

        if (fsinfo != 0 && fsinfo != 0xFFFF && fsinfo < reserved)
        {
            uint8_t result = read_sector(volume, fsinfo << sector_shift, work);

            if (result != VFS_OK)
            {
                return result;
            }

            if (fs_get32(work) == FSINFO_LEAD && fs_get32(work + 484) == FSINFO_STRUCTURE &&
                fs_get32(work + 508) == FSINFO_TRAIL)
            {
                uint32_t free_hint = fs_get32(work + 488);
                uint32_t next_hint = fs_get32(work + 492);

                fat->fsinfo_sector = fsinfo << sector_shift;

                // Hints only: a free count is used without counting only
                // on large volumes, and only if it is possible
                if (clusters > COUNT_LIMIT && free_hint <= clusters)
                {
                    fat->free_count = free_hint;
                }

                if (is_cluster(fat, next_hint))
                {
                    fat->next_free = next_hint;
                }
            }
        }

        label_offset = 71;
        nt_byte = boot[65];
        extended_signature = boot[66];
    }

    volume->fs_type = (bits == 12) ? VFS_FS_FAT12 : (bits == 16) ? VFS_FS_FAT16 : VFS_FS_FAT32;
    volume->operations = &fat_operations;

    // The dirty bits: of FAT[1] (FAT16, FAT32) and of the boot sector
    if (bits != 12)
    {
        uint32_t value = 0;
        uint32_t clean = (bits == 16) ? FAT16_CLEAN : FAT32_CLEAN;
        uint32_t no_errors = (bits == 16) ? FAT16_NO_ERRORS : FAT32_NO_ERRORS;
        uint8_t result = read_entry(volume, 1, &value);

        if (result != VFS_OK)
        {
            return result;
        }

        if ((value & clean) && (value & no_errors))
        {
            fat->clean_bits = 1;
        }
        else
        {
            volume->read_only |= VFS_READ_ONLY_DIRTY;
        }
    }

    if (nt_byte & 0x01)
    {
        volume->read_only |= VFS_READ_ONLY_DIRTY;
    }

    if (extended_signature == 0x29)
    {
        copy_label(boot + label_offset, volume->label);
    }

    read_label_entry(volume);

    return VFS_OK;
}
