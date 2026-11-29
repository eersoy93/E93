/* DESCRIPTION: E93 UDF File System Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// From the ECMA-167 standard (volume and file structure) and the OSTA
// Universal Disk Format specification, revisions 1.02 to 2.60. Block
// numbers are of 2048-byte sectors. A "logical block" is a block of a
// partition map; translate() gives its sector on the disc.

#include "udf.h"

#include <stddef.h>

#include "../drivers/cdrom.h"
#include "cd_cache.h"
#include "fs_bytes.h"
#include "fs_name.h"

#define BLOCK_SIZE            CDROM_SECTOR_SIZE
#define BLOCK_SHIFT           11

// Volume recognition and volume descriptors
#define VRS_FIRST             16
#define VRS_LIMIT             64
#define VDS_LIMIT             64

// The descriptor tags
#define TAG_ANCHOR            2
#define TAG_POINTER           3
#define TAG_PARTITION         5
#define TAG_LOGICAL_VOLUME    6
#define TAG_TERMINATING       8
#define TAG_FILE_SET          256
#define TAG_FILE_IDENTIFIER   257
#define TAG_EXTENT            258    // Allocation Extent Descriptor
#define TAG_INDIRECT          259
#define TAG_FILE_ENTRY        261
#define TAG_EXTENDED_ENTRY    266

// Where the fields of File Entries and Extended File Entries are
#define ENTRY_HEADER          176
#define EXTENDED_HEADER       216

#define TYPE_VAT_150          0
#define TYPE_DIRECTORY        4
#define TYPE_LINK             12
#define TYPE_VAT              248

// The allocation descriptor types of the ICB flags
#define AD_SHORT              0
#define AD_LONG               1
#define AD_EMBEDDED           3

// The extent types, in the high bits of the length of an allocation descriptor
#define EXTENT_RECORDED       0
#define EXTENT_NEXT           3

// File characteristics of a File Identifier Descriptor
#define FID_HIDDEN            0x01
#define FID_DELETED           0x04
#define FID_PARENT            0x08
#define FID_HEADER            38

#define MAP_PHYSICAL          0
#define MAP_VIRTUAL           1
#define MAP_SPARABLE          2
#define MAP_METADATA          3

// Bounds
#define MAX_MAPS              4
#define MAX_PARTITIONS        4
#define MAX_EXTENTS           64       // Of the VAT and of the metadata file
#define MAX_SPARE_ENTRIES     1024
#define MAX_CHAIN             4096     // Allocation and indirect extents
#define MAX_LINKS             8
#define MAX_NAME_UNITS        255
#define LINK_SIZE             1024
#define WALK_SIZE             2048
// A VAT ICB is the last recorded block, which may have run-out blocks after it
#define VAT_SEARCH            160

struct partition_descriptor
{
    uint16_t number;
    uint32_t sequence;
    uint32_t start;
    uint32_t length;
};

struct partition_map
{
    uint8_t kind;              // MAP_
    uint16_t number;           // The partition number
    uint32_t start;
    uint32_t length;
};

// The extents of a file that is kept in memory: the VAT and the metadata file
struct extent_list
{
    uint32_t count;
    uint32_t block[MAX_EXTENTS];    // In the physical partition
    uint32_t blocks[MAX_EXTENTS];
};

// The File Entry that was loaded last
struct file_entry
{
    uint8_t valid;
    uint8_t type;
    uint8_t ad_type;
    uint16_t partition;        // The map that has the entry
    uint32_t block;
    uint64_t size;
    uint32_t ad_offset;        // Of the allocation descriptors in entry_data
    uint32_t ad_length;
    uint8_t modified[12];
};

// Where a block of a file is
struct extent
{
    uint8_t type;              // EXTENT_
    uint16_t partition;
    uint32_t block;
    uint32_t blocks;           // Blocks of the extent from this one on
};

static uint8_t volume_mounted = 0;
static uint8_t volume_drive = 0;
static uint32_t volume_blocks = 0;
static uint16_t volume_revision = 0;
static char volume_label[VFS_LABEL_SIZE];

static struct partition_descriptor partitions[MAX_PARTITIONS];
static uint32_t partition_count = 0;
static struct partition_map maps[MAX_MAPS];
static uint32_t map_count = 0;
static uint16_t root_partition = 0;
static uint32_t root_block = 0;

// Sparable partition
static uint32_t packet_length = 0;
static uint32_t spare_count = 0;
static uint32_t spare_original[MAX_SPARE_ENTRIES];
static uint32_t spare_mapped[MAX_SPARE_ENTRIES];

// Virtual partition
static struct extent_list vat_extents;
static uint8_t vat_embedded = 0;
static uint32_t vat_header = 0;
static uint32_t vat_entries = 0;
static uint8_t vat_data[BLOCK_SIZE];
static uint32_t vat_block_number = 0;   // The block of the VAT file in vat_data
static uint8_t vat_block_valid = 0;

// Metadata partition
static struct extent_list metadata_extents;

static uint8_t descriptor[BLOCK_SIZE];  // The Logical Volume Descriptor at mount
static uint8_t entry_data[BLOCK_SIZE];
static struct file_entry entry_info;
static uint8_t extent_data[BLOCK_SIZE];

static uint16_t units[MAX_NAME_UNITS + 1];
static uint8_t name_bytes[MAX_NAME_UNITS + 1];
static struct vfs_dir_entry walk_entry;
static char walk_path[2][WALK_SIZE];
static char link_target[LINK_SIZE];

static const uint8_t * read_block(uint32_t number)
{
    return cd_cache_get(volume_drive, number, number + 1);
}

// The descriptor tag: its identifier and the checksum of its 16 bytes
static uint8_t has_tag(const uint8_t * data, uint16_t identifier)
{
    uint8_t sum = 0;

    for (uint32_t i = 0; i < 16; i++)
    {
        if (i != 4)
        {
            sum = (uint8_t) (sum + data[i]);
        }
    }

    return fs_get16(data) == identifier && sum == data[4];
}

// Partition maps

static uint32_t spared(uint32_t start, uint32_t block)
{
    uint32_t packet = block & ~(packet_length - 1);

    for (uint32_t i = 0; i < spare_count; i++)
    {
        if (spare_original[i] == packet)
        {
            return spare_mapped[i] + (block - packet);
        }
    }

    return start + block;
}

// The sector of a block of the physical partition under a map
static uint8_t physical_sector(const struct partition_map * map, uint32_t block, uint32_t * sector)
{
    if (block >= map->length)
    {
        return VFS_ERROR_CORRUPT;
    }

    *sector = map->start + block;

    // A virtual or metadata partition may lie on a sparable one
    for (uint32_t i = 0; i < map_count; i++)
    {
        if (maps[i].kind == MAP_SPARABLE && maps[i].number == map->number)
        {
            *sector = spared(map->start, block);
        }
    }

    return VFS_OK;
}

// The block of the physical partition that has a block of a listed file
static uint8_t listed_block(const struct extent_list * list, uint32_t index, uint32_t * block)
{
    for (uint32_t i = 0; i < list->count; i++)
    {
        if (index < list->blocks[i])
        {
            *block = list->block[i] + index;
            return VFS_OK;
        }

        index -= list->blocks[i];
    }

    return VFS_ERROR_CORRUPT;
}

// Makes vat_data hold a block of the VAT file
static uint8_t load_vat_block(const struct partition_map * map, uint32_t index)
{
    if (vat_embedded || (vat_block_valid && vat_block_number == index))
    {
        return (vat_embedded && index != 0) ? VFS_ERROR_CORRUPT : VFS_OK;
    }

    uint32_t block = 0;
    uint32_t sector = 0;
    uint8_t result = listed_block(&vat_extents, index, &block);

    if (result == VFS_OK)
    {
        result = physical_sector(map, block, &sector);
    }

    if (result != VFS_OK)
    {
        return result;
    }

    vat_block_valid = 0;

    const uint8_t * data = read_block(sector);

    if (data == NULL)
    {
        return VFS_ERROR_IO;
    }

    fs_copy(vat_data, data, BLOCK_SIZE);
    vat_block_number = index;
    vat_block_valid = 1;

    return VFS_OK;
}

static uint8_t translate(uint16_t partition, uint32_t block, uint32_t * sector)
{
    if (partition >= map_count)
    {
        return VFS_ERROR_CORRUPT;
    }

    const struct partition_map * map = &maps[partition];
    uint8_t result = VFS_OK;

    if (map->kind == MAP_VIRTUAL)
    {
        if (block >= vat_entries)
        {
            return VFS_ERROR_CORRUPT;
        }

        // The entry may cross two blocks, so its bytes are read one by one
        uint32_t offset = vat_header + block * 4;
        uint8_t bytes[4];

        for (uint32_t i = 0; i < 4; i++)
        {
            result = load_vat_block(map, (offset + i) >> BLOCK_SHIFT);

            if (result != VFS_OK)
            {
                return result;
            }

            bytes[i] = vat_data[(offset + i) & (BLOCK_SIZE - 1)];
        }

        // FFFFFFFFh: the virtual block is not used
        return physical_sector(map, fs_get32(bytes), sector);
    }

    if (map->kind == MAP_METADATA)
    {
        uint32_t real = 0;

        result = listed_block(&metadata_extents, block, &real);

        return (result == VFS_OK) ? physical_sector(map, real, sector) : result;
    }

    return physical_sector(map, block, sector);
}

// File entries and their extents

// Takes the File Entry or Extended File Entry in a sector into entry_data
static uint8_t take_entry(uint32_t sector, uint16_t partition, uint32_t block)
{
    entry_info.valid = 0;

    const uint8_t * data = read_block(sector);

    if (data == NULL)
    {
        return VFS_ERROR_IO;
    }

    uint8_t extended = has_tag(data, TAG_EXTENDED_ENTRY);

    if (!extended && !has_tag(data, TAG_FILE_ENTRY))
    {
        return VFS_ERROR_CORRUPT;
    }

    fs_copy(entry_data, data, BLOCK_SIZE);

    uint32_t header = extended ? EXTENDED_HEADER : ENTRY_HEADER;
    uint32_t attributes = fs_get32(entry_data + (extended ? 208 : 168));
    uint32_t descriptors = fs_get32(entry_data + (extended ? 212 : 172));

    if (attributes > BLOCK_SIZE - header || descriptors > BLOCK_SIZE - header - attributes)
    {
        return VFS_ERROR_CORRUPT;
    }

    entry_info.type = entry_data[16 + 11];
    entry_info.ad_type = entry_data[16 + 18] & 0x07;
    entry_info.size = fs_get64(entry_data + 56);
    entry_info.ad_offset = header + attributes;
    entry_info.ad_length = descriptors;
    fs_copy(entry_info.modified, entry_data + (extended ? 92 : 84), 12);
    entry_info.partition = partition;
    entry_info.block = block;
    entry_info.valid = 1;

    return VFS_OK;
}

static uint8_t load_entry(uint16_t partition, uint32_t block)
{
    if (entry_info.valid && entry_info.partition == partition && entry_info.block == block)
    {
        return VFS_OK;
    }

    uint16_t at_partition = partition;
    uint32_t at_block = block;

    for (uint32_t i = 0; i < MAX_CHAIN; i++)
    {
        uint32_t sector = 0;
        uint8_t result = translate(at_partition, at_block, &sector);

        if (result == VFS_OK)
        {
            result = take_entry(sector, at_partition, at_block);
        }

        if (result != VFS_OK)
        {
            return result;
        }

        // Strategy 4096 (write-once discs): an Indirect Entry after the
        // entry points to the entry that replaces it
        if (fs_get16(entry_data + 16 + 4) != 4096 || translate(at_partition, at_block + 1, &sector) != VFS_OK)
        {
            break;
        }

        const uint8_t * next = read_block(sector);

        if (next == NULL || !has_tag(next, TAG_INDIRECT))
        {
            break;
        }

        at_block = fs_get32(next + 36 + 4);
        at_partition = fs_get16(next + 36 + 8);
    }

    // Kept under the place that was asked for
    entry_info.partition = partition;
    entry_info.block = block;

    return VFS_OK;
}

// Finds the extent of a block of the file of entry_info. VFS_END if the
// allocation descriptors end before it.
static uint8_t find_extent(uint32_t index, struct extent * extent)
{
    const uint8_t * area = entry_data + entry_info.ad_offset;
    uint32_t length = entry_info.ad_length;
    uint32_t size = (entry_info.ad_type == AD_SHORT) ? 8 : 16;
    uint32_t chain = 0;
    uint32_t at = 0;

    if (entry_info.ad_type != AD_SHORT && entry_info.ad_type != AD_LONG)
    {
        return VFS_ERROR_UNSUPPORTED;
    }

    while (at + size <= length)
    {
        uint32_t raw = fs_get32(area + at);
        uint32_t bytes = raw & 0x3FFFFFFF;
        uint32_t block = fs_get32(area + at + 4);
        uint16_t partition = (size == 8) ? entry_info.partition : fs_get16(area + at + 8);
        uint8_t type = (uint8_t) (raw >> 30);

        if (bytes == 0)
        {
            break;
        }

        if (type == EXTENT_NEXT)
        {
            // More descriptors are in an Allocation Extent Descriptor
            uint32_t sector = 0;
            uint8_t result = translate(partition, block, &sector);

            if (result != VFS_OK)
            {
                return result;
            }

            const uint8_t * data = read_block(sector);

            if (data == NULL)
            {
                return VFS_ERROR_IO;
            }

            if (++chain > MAX_CHAIN || !has_tag(data, TAG_EXTENT) || fs_get32(data + 20) > BLOCK_SIZE - 24)
            {
                return VFS_ERROR_CORRUPT;
            }

            fs_copy(extent_data, data, BLOCK_SIZE);
            area = extent_data + 24;
            length = fs_get32(extent_data + 20);
            at = 0;
            continue;
        }

        uint32_t blocks = (bytes + BLOCK_SIZE - 1) >> BLOCK_SHIFT;

        if (index < blocks)
        {
            extent->type = type;
            extent->partition = partition;
            extent->block = block + index;
            extent->blocks = blocks - index;
            return VFS_OK;
        }

        index -= blocks;
        at += size;
    }

    return VFS_END;
}

// Reads bytes of the file of entry_info, which must be inside its size
static uint8_t read_data(uint64_t offset, uint8_t * buffer, uint32_t size, uint32_t * done)
{
    *done = 0;

    if (entry_info.ad_type == AD_EMBEDDED)
    {
        if (offset + size > entry_info.ad_length)
        {
            return VFS_ERROR_CORRUPT;
        }

        fs_copy(buffer, entry_data + entry_info.ad_offset + (uint32_t) offset, size);
        *done = size;
        return VFS_OK;
    }

    while (*done < size)
    {
        uint64_t position = offset + *done;
        uint32_t in_block = (uint32_t) position & (BLOCK_SIZE - 1);
        uint32_t part = BLOCK_SIZE - in_block;
        struct extent extent;

        if (part > size - *done)
        {
            part = size - *done;
        }

        uint8_t result = find_extent((uint32_t) (position >> BLOCK_SHIFT), &extent);

        if (result != VFS_OK)
        {
            return (result == VFS_END) ? VFS_ERROR_CORRUPT : result;
        }

        if (extent.type != EXTENT_RECORDED)
        {
            // Not recorded: zeros
            fs_fill(buffer + *done, 0, part);
        }
        else
        {
            uint32_t sector = 0;

            result = translate(extent.partition, extent.block, &sector);

            if (result != VFS_OK)
            {
                return result;
            }

            // Read ahead only where the blocks of the extent follow each other
            uint32_t ahead = (maps[extent.partition].kind == MAP_PHYSICAL) ? extent.blocks : 1;
            const uint8_t * data = cd_cache_get(volume_drive, sector, sector + ahead);

            if (data == NULL)
            {
                return VFS_ERROR_IO;
            }

            fs_copy(buffer + *done, data + in_block, part);
        }

        *done += part;
    }

    return VFS_OK;
}

// Names

// Converts "OSTA Compressed Unicode": a byte that says whether the
// characters have 8 or 16 bits, then the characters
static void decode_name(const uint8_t * bytes, uint32_t length, char * name, uint32_t size)
{
    uint32_t count = 0;

    if (length > 0 && bytes[0] == 8)
    {
        for (uint32_t i = 1; i < length && count < MAX_NAME_UNITS; i++)
        {
            units[count++] = bytes[i];
        }
    }
    else if (length > 0 && bytes[0] == 16)
    {
        for (uint32_t i = 1; i + 1 < length && count < MAX_NAME_UNITS; i += 2)
        {
            units[count++] = (uint16_t) ((bytes[i] << 8) | bytes[i + 1]);
        }
    }

    fs_utf16_to_utf8(units, count, name, size);
}

// A timestamp: type and time zone, year, month, day, hour, minute, second
static void decode_time(const uint8_t * stamp, struct vfs_time * time)
{
    time->year = fs_get16(stamp + 2);
    time->month = stamp[4];
    time->day = stamp[5];
    time->hour = stamp[6];
    time->minute = stamp[7];
    time->second = stamp[8];

    if (time->month == 0 || time->month > 12)
    {
        time->year = 0;
    }
}

// Directories

// Loads the directory of a node into entry_info
static uint8_t load_directory(const struct vfs_node * node)
{
    if (!volume_mounted)
    {
        return VFS_ERROR_NO_FILE_SYSTEM;
    }

    uint8_t result = load_entry(node->partition, node->first);

    if (result == VFS_OK && entry_info.type != TYPE_DIRECTORY)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    return result;
}

// Reads the File Identifier Descriptor at *position of the directory of
// entry_info and moves *position past it
static uint8_t next_identifier(uint32_t * position, uint8_t header[FID_HEADER], uint32_t * name_length)
{
    uint32_t done = 0;

    if (entry_info.size > 0xFFFFFFFFULL || *position >= (uint32_t) entry_info.size ||
        (uint32_t) entry_info.size - *position < FID_HEADER)
    {
        return VFS_END;
    }

    uint8_t result = read_data(*position, header, FID_HEADER, &done);

    if (result != VFS_OK)
    {
        return result;
    }

    if (!has_tag(header, TAG_FILE_IDENTIFIER))
    {
        return VFS_ERROR_CORRUPT;
    }

    uint32_t length = header[19];
    uint32_t implementation = fs_get16(header + 36);
    uint32_t total = (FID_HEADER + implementation + length + 3) & ~3U;

    if (total > (uint32_t) entry_info.size - *position)
    {
        return VFS_ERROR_CORRUPT;
    }

    result = read_data(*position + FID_HEADER + implementation, name_bytes, length, &done);

    if (result != VFS_OK)
    {
        return result;
    }

    *name_length = length;
    *position += total;

    return VFS_OK;
}

// The node of the entry that an identifier points to; it is left in entry_info
static uint8_t node_of(uint16_t partition, uint32_t block, struct vfs_node * node)
{
    uint8_t result = load_entry(partition, block);

    if (result != VFS_OK)
    {
        return result;
    }

    fs_fill(node, 0, sizeof(struct vfs_node));
    node->is_directory = (entry_info.type == TYPE_DIRECTORY);
    node->partition = partition;
    node->first = block;
    node->size = entry_info.size;
    node->valid_size = entry_info.size;

    return VFS_OK;
}

static uint8_t udf_read_directory(struct vfs_volume * volume, struct vfs_node * directory, uint32_t * position,
                                  struct vfs_dir_entry * entry)
{
    uint8_t header[FID_HEADER];
    uint32_t name_length = 0;
    uint8_t result = load_directory(directory);

    (void) volume;

    do
    {
        if (result == VFS_OK)
        {
            result = next_identifier(position, header, &name_length);
        }

        if (result != VFS_OK)
        {
            return result;
        }
    } while (header[18] & (FID_DELETED | FID_PARENT));

    fs_fill(entry, 0, sizeof(struct vfs_dir_entry));
    decode_name(name_bytes, name_length, entry->name, VFS_NAME_SIZE);
    fs_clean_name(entry->name);

    result = node_of(fs_get16(header + 28), fs_get32(header + 24), &entry->node);

    if (result != VFS_OK)
    {
        return result;
    }

    decode_time(entry_info.modified, &entry->modified);
    entry->is_link = (entry_info.type == TYPE_LINK);
    entry->attributes = entry->node.is_directory ? VFS_ATTRIBUTE_DIRECTORY : 0;

    if (header[18] & FID_HIDDEN)
    {
        entry->attributes |= VFS_ATTRIBUTE_HIDDEN;
    }

    return VFS_OK;
}

static uint8_t parent_of(const struct vfs_node * directory, struct vfs_node * parent)
{
    uint8_t header[FID_HEADER];
    uint32_t name_length = 0;
    uint32_t position = 0;
    uint8_t result = load_directory(directory);

    while (result == VFS_OK)
    {
        result = next_identifier(&position, header, &name_length);

        if (result == VFS_OK && (header[18] & FID_PARENT))
        {
            return node_of(fs_get16(header + 28), fs_get32(header + 24), parent);
        }
    }

    return (result == VFS_END) ? VFS_ERROR_CORRUPT : result;
}

// Finds the entry of a name: the one with the same bytes, or else the first
// one without regard to case
static uint8_t find_entry(struct vfs_node * directory, const char * name, uint32_t length,
                          struct vfs_dir_entry * entry)
{
    uint32_t position = 0;
    uint32_t start = 0;
    uint32_t other_case = 0;
    uint8_t has_other_case = 0;
    uint8_t result = 0;

    while ((result = udf_read_directory(NULL, directory, &position, entry)) == VFS_OK)
    {
        uint32_t entry_length = 0;

        while (entry->name[entry_length] != '\0')
        {
            entry_length++;
        }

        if (entry_length == length && fs_equal(entry->name, name, length))
        {
            return VFS_OK;
        }

        if (!has_other_case && fs_names_equal(name, length, entry->name, entry_length))
        {
            other_case = start;
            has_other_case = 1;
        }

        start = position;
    }

    if (result != VFS_END)
    {
        return result;
    }

    return has_other_case ? udf_read_directory(NULL, directory, &other_case, entry) : VFS_ERROR_NOT_FOUND;
}

// Symbolic links

static void add_to_target(uint32_t * used, const char * text)
{
    for (uint32_t i = 0; text[i] != '\0' && *used + 1 < LINK_SIZE; i++)
    {
        link_target[(*used)++] = text[i];
    }

    link_target[*used] = '\0';
}

// The data of a link is a list of path components; makes link_target from it
static uint8_t read_link(const struct vfs_node * link)
{
    uint8_t result = load_entry(link->partition, link->first);
    uint32_t at = 0;
    uint32_t used = 0;

    link_target[0] = '\0';

    if (result != VFS_OK)
    {
        return result;
    }

    if (entry_info.size > WALK_SIZE)
    {
        return VFS_ERROR_UNSUPPORTED;
    }

    uint32_t size = (uint32_t) entry_info.size;

    // A component: its type, the length of its name, a version, the name
    while (at + 4 <= size)
    {
        uint8_t component[4];
        uint32_t done = 0;

        result = read_data(at, component, 4, &done);

        if (result != VFS_OK)
        {
            return result;
        }

        uint32_t length = component[1];

        if (length > size - at - 4)
        {
            return VFS_ERROR_CORRUPT;
        }

        if (used > 0 && link_target[used - 1] != '/')
        {
            add_to_target(&used, "/");
        }

        if (component[0] == 1 || component[0] == 2)
        {
            add_to_target(&used, "/");
        }
        else if (component[0] == 3)
        {
            add_to_target(&used, "..");
        }
        else if (component[0] == 4)
        {
            add_to_target(&used, ".");
        }
        else if (component[0] == 5)
        {
            static char name[MAX_NAME_UNITS * 3 + 1];

            result = read_data(at + 4, name_bytes, length, &done);

            if (result != VFS_OK)
            {
                return result;
            }

            decode_name(name_bytes, length, name, sizeof(name));
            add_to_target(&used, name);
        }

        at += 4 + length;
    }

    return VFS_OK;
}

// Follows the link of a node, which is in directory: node becomes what the
// link points to
static uint8_t follow_link(const struct vfs_node * directory, struct vfs_node * node)
{
    struct vfs_node current = *directory;
    uint32_t links = 1;
    uint32_t buffer = 0;
    uint8_t result = read_link(node);

    if (result != VFS_OK)
    {
        return result;
    }

    // The target goes into a buffer of walk_path, so link_target is free
    uint32_t length = 0;

    while (link_target[length] != '\0')
    {
        length++;
    }

    fs_copy(walk_path[0], link_target, length + 1);

    const char * path = walk_path[0];

    buffer = 1;

    if (path[0] == '/')
    {
        result = node_of(root_partition, root_block, &current);
    }

    while (result == VFS_OK)
    {
        while (*path == '/')
        {
            path++;
        }

        if (*path == '\0')
        {
            *node = current;
            return VFS_OK;
        }

        length = 0;

        while (path[length] != '\0' && path[length] != '/')
        {
            length++;
        }

        if (!current.is_directory)
        {
            return VFS_ERROR_NOT_DIRECTORY;
        }

        if (length == 2 && path[0] == '.' && path[1] == '.')
        {
            struct vfs_node parent;

            result = parent_of(&current, &parent);
            current = parent;
        }
        else if (!(length == 1 && path[0] == '.'))
        {
            result = find_entry(&current, path, length, &walk_entry);

            if (result == VFS_OK && walk_entry.is_link)
            {
                // The target of this link, then what is left of the path
                char * joined = walk_path[buffer];
                uint32_t used = 0;

                if (++links > MAX_LINKS)
                {
                    return VFS_ERROR_NOT_FOUND;
                }

                result = read_link(&walk_entry.node);

                const char * parts[3] = { link_target, "/", path + length };

                for (uint32_t i = 0; i < 3 && result == VFS_OK; i++)
                {
                    for (uint32_t j = 0; parts[i][j] != '\0'; j++)
                    {
                        if (used + 1 >= WALK_SIZE)
                        {
                            return VFS_ERROR_NOT_FOUND;
                        }

                        joined[used++] = parts[i][j];
                    }
                }

                joined[used] = '\0';
                buffer ^= 1;
                path = joined;

                if (result == VFS_OK && joined[0] == '/')
                {
                    result = node_of(root_partition, root_block, &current);
                }

                continue;
            }

            if (result == VFS_OK)
            {
                current = walk_entry.node;
            }
        }

        path += length;
    }

    return result;
}

static uint8_t udf_root(struct vfs_volume * volume, struct vfs_node * root)
{
    (void) volume;

    if (!volume_mounted)
    {
        return VFS_ERROR_NO_FILE_SYSTEM;
    }

    uint8_t result = node_of(root_partition, root_block, root);

    if (result == VFS_OK)
    {
        root->flags |= VFS_NODE_ROOT;
    }

    return result;
}

static uint8_t udf_lookup(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                          uint32_t length, struct vfs_dir_entry * entry)
{
    uint8_t result = find_entry(directory, name, length, entry);

    (void) volume;

    if (result != VFS_OK || !entry->is_link)
    {
        return result;
    }

    result = follow_link(directory, &entry->node);

    if (result == VFS_OK)
    {
        entry->attributes = entry->node.is_directory ? VFS_ATTRIBUTE_DIRECTORY : 0;
    }

    return result;
}

static uint8_t udf_read(struct vfs_volume * volume, struct vfs_node * file, uint64_t offset, void * buffer,
                        uint32_t size, uint32_t * done)
{
    (void) volume;
    *done = 0;

    if (!volume_mounted)
    {
        return VFS_ERROR_NO_FILE_SYSTEM;
    }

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

    uint8_t result = load_entry(file->partition, file->first);

    return (result == VFS_OK) ? read_data(offset, (uint8_t *) buffer, size, done) : result;
}

static uint8_t udf_space(struct vfs_volume * volume, uint64_t * total, uint64_t * free)
{
    (void) volume;

    *total = (uint64_t) volume_blocks << BLOCK_SHIFT;
    *free = 0;
    return VFS_OK;
}

const struct vfs_operations udf_vfs_operations = {
    .root = udf_root,
    .read_directory = udf_read_directory,
    .lookup = udf_lookup,
    .read = udf_read,
    .make_directory = NULL,
    .remove_directory = NULL,
    .space = udf_space,
};

// Mounting

// The Volume Recognition Sequence of a UDF disc has "NSR02" or "NSR03"
static uint8_t recognize(void)
{
    static const char * const others[] = { "BEA01", "TEA01", "CD001", "BOOT2", "CDW02" };

    for (uint32_t i = 0; i < VRS_LIMIT; i++)
    {
        const uint8_t * data = read_block(VRS_FIRST + i);

        if (data == NULL)
        {
            return VFS_ERROR_IO;
        }

        if (fs_equal(data + 1, "NSR02", 5) || fs_equal(data + 1, "NSR03", 5))
        {
            return VFS_OK;
        }

        uint8_t known = 0;

        for (uint32_t j = 0; j < 5; j++)
        {
            known |= fs_equal(data + 1, others[j], 5);
        }

        if (!known)
        {
            break;
        }
    }

    return VFS_ERROR_NO_FILE_SYSTEM;
}

static void take_partition(const uint8_t * data)
{
    struct partition_descriptor found;
    uint32_t i = 0;

    found.sequence = fs_get32(data + 16);
    found.number = fs_get16(data + 22);
    found.start = fs_get32(data + 188);
    found.length = fs_get32(data + 192);

    while (i < partition_count && partitions[i].number != found.number)
    {
        i++;
    }

    if (i < partition_count && partitions[i].sequence > found.sequence)
    {
        return;
    }

    if (i < MAX_PARTITIONS)
    {
        partitions[i] = found;

        if (i == partition_count)
        {
            partition_count++;
        }
    }
}

// Reads a Volume Descriptor Sequence: the partitions, and the Logical Volume
// Descriptor with the highest number into descriptor
static uint8_t read_sequence(uint32_t start, uint32_t length)
{
    uint32_t sector = start;
    uint32_t left = length >> BLOCK_SHIFT;
    uint32_t sequence = 0;
    uint8_t found = 0;

    partition_count = 0;

    for (uint32_t i = 0; i < VDS_LIMIT && left > 0; i++, sector++, left--)
    {
        const uint8_t * data = read_block(sector);

        if (data == NULL)
        {
            return VFS_ERROR_IO;
        }

        if (has_tag(data, TAG_TERMINATING))
        {
            break;
        }

        if (has_tag(data, TAG_PARTITION))
        {
            take_partition(data);
        }
        else if (has_tag(data, TAG_LOGICAL_VOLUME) && (!found || fs_get32(data + 16) >= sequence))
        {
            fs_copy(descriptor, data, BLOCK_SIZE);
            sequence = fs_get32(data + 16);
            found = 1;
        }
        else if (has_tag(data, TAG_POINTER))
        {
            // The sequence goes on in another extent
            left = (fs_get32(data + 20) >> BLOCK_SHIFT) + 1;
            sector = fs_get32(data + 24) - 1;
        }
    }

    return (found && partition_count > 0) ? VFS_OK : VFS_ERROR_CORRUPT;
}

// The Anchor Volume Descriptor Pointer is at block 256, at the last block or
// 256 blocks before it (and at 512 on some unclosed discs); it points to the
// main and the reserve Volume Descriptor Sequences
static uint8_t read_volume_descriptors(uint32_t last)
{
    uint32_t places[4] = { 256, 512, (last > 256) ? last - 256 : 0, last };

    for (uint32_t i = 0; i < 4; i++)
    {
        if (places[i] == 0)
        {
            continue;
        }

        const uint8_t * data = read_block(places[i]);

        if (data == NULL || !has_tag(data, TAG_ANCHOR))
        {
            continue;
        }

        uint32_t main_length = fs_get32(data + 16);
        uint32_t main_start = fs_get32(data + 20);
        uint32_t reserve_length = fs_get32(data + 24);
        uint32_t reserve_start = fs_get32(data + 28);

        if (read_sequence(main_start, main_length) == VFS_OK)
        {
            return VFS_OK;
        }

        return read_sequence(reserve_start, reserve_length);
    }

    return VFS_ERROR_CORRUPT;
}

// Loads the extents of the file of entry_info, which is in a physical partition
static uint8_t load_extents(struct extent_list * list)
{
    uint32_t index = 0;

    list->count = 0;

    while (1)
    {
        struct extent extent;
        uint8_t result = find_extent(index, &extent);

        if (result == VFS_END)
        {
            return VFS_OK;
        }

        if (result != VFS_OK)
        {
            return result;
        }

        if (list->count >= MAX_EXTENTS || extent.type != EXTENT_RECORDED)
        {
            return VFS_ERROR_UNSUPPORTED;
        }

        list->block[list->count] = extent.block;
        list->blocks[list->count] = extent.blocks;
        list->count++;
        index += extent.blocks;
    }
}

// The sparing table of a sparable partition: the packets that were moved
// away from bad places of a rewritable disc
static uint8_t read_sparing_table(uint32_t start, uint32_t size)
{
    const uint8_t * data = read_block(start);

    if (data == NULL)
    {
        return VFS_ERROR_IO;
    }

    if (!fs_equal(data + 17, "*UDF Sparing Table", 18))
    {
        return VFS_ERROR_CORRUPT;
    }

    uint32_t count = fs_get16(data + 48);

    if (56 + count * 8 > size)
    {
        return VFS_ERROR_CORRUPT;
    }

    spare_count = 0;

    for (uint32_t i = 0; i < count && spare_count < MAX_SPARE_ENTRIES; i++)
    {
        // The entries are aligned, so none crosses two blocks
        uint32_t offset = 56 + i * 8;

        data = read_block(start + (offset >> BLOCK_SHIFT));

        if (data == NULL)
        {
            return VFS_ERROR_IO;
        }

        uint32_t original = fs_get32(data + (offset & (BLOCK_SIZE - 1)));
        uint32_t mapped = fs_get32(data + (offset & (BLOCK_SIZE - 1)) + 4);

        // Original locations from FFFFFFF0h mark free and unusable entries
        if (original < 0xFFFFFFF0)
        {
            spare_original[spare_count] = original;
            spare_mapped[spare_count] = mapped;
            spare_count++;
        }
    }

    return VFS_OK;
}

// One partition map of the Logical Volume Descriptor
static uint8_t read_map(const uint8_t * data, struct partition_map * map)
{
    uint8_t type = data[0];
    uint32_t number_offset = 0;

    if (type == 1 && data[1] >= 6)
    {
        map->kind = MAP_PHYSICAL;
        number_offset = 4;
    }
    else if (type == 2 && data[1] >= 64)
    {
        // The identifier of the kind of the map
        if (fs_equal(data + 5, "*UDF Virtual Partition", 22))
        {
            map->kind = MAP_VIRTUAL;
        }
        else if (fs_equal(data + 5, "*UDF Sparable Partition", 23))
        {
            map->kind = MAP_SPARABLE;
        }
        else if (fs_equal(data + 5, "*UDF Metadata Partition", 23))
        {
            map->kind = MAP_METADATA;
        }
        else
        {
            return VFS_ERROR_UNSUPPORTED;
        }

        number_offset = 38;
    }
    else
    {
        return VFS_ERROR_UNSUPPORTED;
    }

    map->number = fs_get16(data + number_offset);

    for (uint32_t i = 0; i < partition_count; i++)
    {
        if (partitions[i].number == map->number)
        {
            map->start = partitions[i].start;
            map->length = partitions[i].length;
            return VFS_OK;
        }
    }

    return VFS_ERROR_CORRUPT;
}

// The map that the files of a virtual or metadata map are in
static uint16_t map_under(uint16_t number)
{
    for (uint16_t i = 0; i < map_count; i++)
    {
        if (maps[i].number == number && (maps[i].kind == MAP_PHYSICAL || maps[i].kind == MAP_SPARABLE))
        {
            return i;
        }
    }

    return MAX_MAPS;
}

// The Virtual Allocation Table is a file whose File Entry is the last
// recorded block of a disc written a session or a packet at a time
static uint8_t read_vat(const struct partition_map * map, uint16_t under, uint32_t last)
{
    for (uint32_t i = 0; i < VAT_SEARCH && i <= last; i++)
    {
        uint32_t sector = last - i;

        if (sector < map->start || take_entry(sector, under, sector - map->start) != VFS_OK)
        {
            continue;
        }

        // The tag says where the entry was written
        if (fs_get32(entry_data + 12) != sector - map->start ||
            (entry_info.type != TYPE_VAT && entry_info.type != TYPE_VAT_150) || entry_info.size < 36 ||
            entry_info.size > 0x01000000)
        {
            continue;
        }

        uint32_t size = (uint32_t) entry_info.size;
        uint8_t bytes[36];
        uint32_t done = 0;

        if (entry_info.type == TYPE_VAT_150)
        {
            // UDF 1.50: the table ends with an identifier and the place of
            // the previous table
            if (read_data(size - 36, bytes, 36, &done) != VFS_OK ||
                !fs_equal(bytes + 1, "*UDF Virtual Alloc Tbl", 22))
            {
                continue;
            }

            vat_header = 0;
            vat_entries = (size - 36) / 4;
        }
        else
        {
            // UDF 2.00 and later: the table starts with a header
            if (read_data(0, bytes, 2, &done) != VFS_OK)
            {
                continue;
            }

            vat_header = fs_get16(bytes);

            if (vat_header < 152 || vat_header > size)
            {
                continue;
            }

            vat_entries = (size - vat_header) / 4;
        }

        vat_embedded = (entry_info.ad_type == AD_EMBEDDED);
        vat_block_valid = 0;

        if (vat_embedded)
        {
            return read_data(0, vat_data, size, &done);
        }

        return load_extents(&vat_extents);
    }

    return VFS_ERROR_CORRUPT;
}

// The metadata partition is the data of the metadata file, or of its mirror
static uint8_t read_metadata_file(uint16_t under, uint32_t block, uint32_t mirror)
{
    uint8_t result = load_entry(under, block);

    if (result == VFS_OK)
    {
        result = load_extents(&metadata_extents);
    }

    if (result != VFS_OK)
    {
        result = load_entry(under, mirror);

        if (result == VFS_OK)
        {
            result = load_extents(&metadata_extents);
        }
    }

    return result;
}

static uint8_t read_maps(uint32_t last)
{
    uint32_t table_length = fs_get32(descriptor + 264);
    uint32_t count = fs_get32(descriptor + 268);
    uint32_t offsets[MAX_MAPS];
    uint32_t at = 440;

    if (table_length > BLOCK_SIZE - 440 || count == 0 || count > MAX_MAPS)
    {
        return VFS_ERROR_UNSUPPORTED;
    }

    for (uint32_t i = 0; i < count; i++)
    {
        if (at + 2 > 440 + table_length || descriptor[at + 1] < 2 || at + descriptor[at + 1] > 440 + table_length)
        {
            return VFS_ERROR_CORRUPT;
        }

        uint8_t result = read_map(descriptor + at, &maps[i]);

        if (result != VFS_OK)
        {
            return result;
        }

        offsets[i] = at;
        at += descriptor[at + 1];
        map_count = i + 1;
    }

    // The sparing table first, as the others may lie on the sparable partition
    for (uint32_t i = 0; i < count; i++)
    {
        const uint8_t * data = descriptor + offsets[i];

        if (maps[i].kind != MAP_SPARABLE)
        {
            continue;
        }

        packet_length = fs_get16(data + 40);

        if (fs_log2(packet_length) == 0xFF || data[42] == 0 || data[42] > 4)
        {
            return VFS_ERROR_CORRUPT;
        }

        uint8_t result = VFS_ERROR_CORRUPT;

        // The copies of the table, until one can be read
        for (uint32_t copy = 0; copy < data[42] && result != VFS_OK; copy++)
        {
            result = read_sparing_table(fs_get32(data + 48 + copy * 4), fs_get32(data + 44));
        }

        if (result != VFS_OK)
        {
            return result;
        }
    }

    for (uint32_t i = 0; i < count; i++)
    {
        const uint8_t * data = descriptor + offsets[i];
        uint16_t under = map_under(maps[i].number);
        uint8_t result = VFS_OK;

        if (maps[i].kind == MAP_VIRTUAL)
        {
            // A virtual partition has the type 1 map of its partition with it
            result = (under < MAX_MAPS) ? read_vat(&maps[i], under, last) : VFS_ERROR_CORRUPT;
        }
        else if (maps[i].kind == MAP_METADATA)
        {
            result = (under < MAX_MAPS) ? read_metadata_file(under, fs_get32(data + 40), fs_get32(data + 44))
                                        : VFS_ERROR_CORRUPT;
        }

        if (result != VFS_OK)
        {
            return result;
        }
    }

    return VFS_OK;
}

// The File Set Descriptor, where the Logical Volume Descriptor says, has the
// root directory
static uint8_t read_file_set(void)
{
    uint32_t block = fs_get32(descriptor + 248 + 4);
    uint16_t partition = fs_get16(descriptor + 248 + 8);
    uint32_t sector = 0;
    uint8_t result = translate(partition, block, &sector);

    if (result != VFS_OK)
    {
        return result;
    }

    const uint8_t * data = read_block(sector);

    if (data == NULL)
    {
        return VFS_ERROR_IO;
    }

    if (!has_tag(data, TAG_FILE_SET))
    {
        return VFS_ERROR_CORRUPT;
    }

    root_block = fs_get32(data + 400 + 4);
    root_partition = fs_get16(data + 400 + 8);

    result = load_entry(root_partition, root_block);

    if (result == VFS_OK && entry_info.type != TYPE_DIRECTORY)
    {
        return VFS_ERROR_CORRUPT;
    }

    return result;
}

// The volume identifier of the Logical Volume Descriptor: a dstring, whose
// last byte is the length that is used
static void read_label(void)
{
    uint32_t length = descriptor[84 + 127];

    decode_name(descriptor + 84, (length < 128) ? length : 0, volume_label, sizeof(volume_label));
}

void udf_unmount(void)
{
    volume_mounted = 0;
    volume_revision = 0;
    volume_blocks = 0;
    volume_label[0] = '\0';
    partition_count = 0;
    map_count = 0;
    spare_count = 0;
    packet_length = 0;
    vat_entries = 0;
    vat_block_valid = 0;
    metadata_extents.count = 0;
    entry_info.valid = 0;
}

uint8_t udf_mount(uint8_t drive)
{
    uint32_t last = 0;

    udf_unmount();
    volume_drive = drive;

    uint8_t result = recognize();

    if (result != VFS_OK)
    {
        return result;
    }

    // Without the capacity, only the anchors near the start can be found
    if (cdrom_get_last_block(drive, &last) != 0)
    {
        last = 0;
    }

    result = read_volume_descriptors(last);

    if (result == VFS_OK && fs_get32(descriptor + 212) != BLOCK_SIZE)
    {
        result = VFS_ERROR_UNSUPPORTED;
    }

    if (result == VFS_OK)
    {
        result = read_maps(last);
    }

    if (result == VFS_OK)
    {
        result = read_file_set();
    }

    if (result != VFS_OK)
    {
        udf_unmount();
        return result;
    }

    volume_blocks = (last != 0) ? last + 1 : maps[0].start + maps[0].length;
    // The revision is in the suffix of the domain identifier
    volume_revision = fs_get16(descriptor + 216 + 24);
    read_label();
    volume_mounted = 1;

    return VFS_OK;
}

uint8_t udf_is_mounted(void)
{
    return volume_mounted;
}

uint8_t udf_get_drive(void)
{
    return volume_drive;
}

uint32_t udf_get_blocks(void)
{
    return volume_blocks;
}

uint16_t udf_get_revision(void)
{
    return volume_revision;
}

void udf_get_label(char * label, uint32_t size)
{
    uint32_t length = 0;

    if (size == 0)
    {
        return;
    }

    while (volume_label[length] != '\0' && length + 1 < size)
    {
        label[length] = volume_label[length];
        length++;
    }

    label[length] = '\0';
}
