/* DESCRIPTION: E93 Partition Table Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "partition.h"

#include <stddef.h>

#include "../drivers/block.h"
#include "fs_bytes.h"

// The MBR: four 16-byte entries from offset 446, then 55h AAh
#define MBR_ENTRIES_OFFSET   446
#define MBR_ENTRY_SIZE       16
#define MBR_SIGNATURE_OFFSET 510

// The GPT header: at LBA 1, and its backup at the last LBA
#define GPT_HEADER_MIN_SIZE  92
#define GPT_ENTRY_MIN_SIZE   128

// The original Xbox hard disk: the offsets and sizes (in bytes) of its
// partitions, which no partition table describes. F, if the disk has it,
// takes the rest of the disk after E.
struct xbox_partition
{
    char letter;
    uint64_t offset;
    uint64_t size;   // 0: up to the end of the disk
};

static const struct xbox_partition xbox_partitions[] = {
    { 'X', 0x00080000ULL, 0x2EE00000ULL },
    { 'Y', 0x2EE80000ULL, 0x2EE00000ULL },
    { 'Z', 0x5DC80000ULL, 0x2EE00000ULL },
    { 'C', 0x8CA80000ULL, 0x1F400000ULL },
    { 'E', 0xABE80000ULL, 0x1312D6000ULL },
    { 'F', 0x1DD156000ULL, 0 },
};

#define XBOX_PARTITION_COUNT (sizeof(xbox_partitions) / sizeof(xbox_partitions[0]))

// The retail hard disk of the Xbox 360: the offsets and sizes (in bytes) of
// its partitions that have XTAF, 0 for the size of the last one, which goes
// to the end of the disk (from the Free60 wiki)
struct xbox360_partition
{
    uint8_t number;      // XBOX360_
    uint64_t offset;
    uint64_t size;
};

static const struct xbox360_partition xbox360_partitions[] = {
    { XBOX360_SYSEXT, 0x10C080000ULL, 0x0CE30000ULL },
    { XBOX360_SYSEXT2, 0x118EB0000ULL, 0x08000000ULL },
    { XBOX360_COMPATIBILITY, 0x120EB0000ULL, 0x10000000ULL },
    { XBOX360_DATA, 0x130EB0000ULL, 0 },
};

#define XBOX360_PARTITION_COUNT (sizeof(xbox360_partitions) / sizeof(xbox360_partitions[0]))

static uint8_t sector[BLOCK_SECTOR_SIZE];

uint32_t partition_crc32(uint32_t crc, const uint8_t * data, uint32_t length)
{
    // The reflected polynomial 04C11DB7h, one bit at a time
    crc = ~crc;

    for (uint32_t i = 0; i < length; i++)
    {
        crc ^= data[i];

        for (uint8_t bit = 0; bit < 8; bit++)
        {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320 : 0);
        }
    }

    return ~crc;
}

static uint8_t is_extended(uint8_t type)
{
    return type == PARTITION_TYPE_EXTENDED_CHS || type == PARTITION_TYPE_EXTENDED_LBA ||
           type == PARTITION_TYPE_EXTENDED_LINUX;
}

// Adds an entry if it is on the disk and overlaps no other entry
static void add_entry(struct partition_table * table, uint64_t disk_sectors, uint64_t start, uint64_t count,
                      uint8_t kind, uint8_t number, uint8_t type)
{
    if (count == 0 || start >= disk_sectors || count > disk_sectors - start)
    {
        table->problems |= PARTITION_PROBLEM_OUTSIDE;
        return;
    }

    for (uint32_t i = 0; i < table->count; i++)
    {
        const struct partition * other = &table->entries[i];

        if (start < other->start + other->count && other->start < start + count)
        {
            table->problems |= PARTITION_PROBLEM_OVERLAP;
            return;
        }
    }

    if (table->count >= PARTITION_MAX_ENTRIES)
    {
        table->problems |= PARTITION_PROBLEM_TOO_MANY;
        return;
    }

    struct partition * entry = &table->entries[table->count++];

    entry->start = start;
    entry->count = count;
    entry->kind = kind;
    entry->number = number;
    entry->type = type;
}

static void add_whole_disk(struct partition_table * table, uint64_t disk_sectors)
{
    table->scheme = PARTITION_SCHEME_NONE;
    add_entry(table, disk_sectors, 0, disk_sectors, PARTITION_KIND_WHOLE, 0, 0);
}

// The boot sector of a file system that is on the whole disk: a FAT BPB
// that makes sense, exFAT or NTFS, or a FATX or XTAF superblock
static uint8_t is_volume_boot_sector(const uint8_t * data)
{
    if (fs_equal(data, "FATX", 4) || fs_equal(data, "XTAF", 4))
    {
        return 1;
    }

    if (fs_equal(data + 3, "EXFAT   ", 8) || fs_equal(data + 3, "NTFS    ", 8))
    {
        return 1;
    }

    // A jump instruction, then the BPB
    if (data[0] != 0xEB && data[0] != 0xE9)
    {
        return 0;
    }

    uint16_t bytes_per_sector = fs_get16(data + 11);
    uint8_t sectors_per_cluster = data[13];
    uint16_t reserved = fs_get16(data + 14);
    uint8_t fats = data[16];
    uint8_t media = data[21];

    return bytes_per_sector >= 512 && bytes_per_sector <= 4096 && fs_log2(bytes_per_sector) != 0xFF &&
           sectors_per_cluster != 0 && fs_log2(sectors_per_cluster) != 0xFF && reserved != 0 &&
           fats >= 1 && fats <= 4 && (media == 0xF0 || media >= 0xF8);
}

// Follows the chain of extended boot records of the extended partition
static void read_logical_drives(uint8_t device, struct partition_table * table, uint64_t disk_sectors,
                                uint64_t extended_start, uint64_t extended_count)
{
    uint64_t seen[PARTITION_MAX_CHAIN];
    uint32_t seen_count = 0;
    uint64_t record = extended_start;
    uint8_t number = 5;

    while (1)
    {
        for (uint32_t i = 0; i < seen_count; i++)
        {
            if (seen[i] == record)
            {
                table->problems |= PARTITION_PROBLEM_LOOP;
                return;
            }
        }

        if (seen_count >= PARTITION_MAX_CHAIN)
        {
            table->problems |= PARTITION_PROBLEM_LOOP;
            return;
        }

        seen[seen_count++] = record;

        if (block_read_sector(device, record, sector) != BLOCK_OK)
        {
            table->problems |= PARTITION_PROBLEM_READ;
            return;
        }

        if (sector[MBR_SIGNATURE_OFFSET] != 0x55 || sector[MBR_SIGNATURE_OFFSET + 1] != 0xAA)
        {
            table->problems |= PARTITION_PROBLEM_BAD_EBR;
            return;
        }

        const uint8_t * logical = sector + MBR_ENTRIES_OFFSET;
        const uint8_t * link = logical + MBR_ENTRY_SIZE;
        uint8_t type = logical[4];
        uint32_t relative = fs_get32(logical + 8);
        uint32_t count = fs_get32(logical + 12);
        uint8_t link_type = link[4];
        uint32_t link_start = fs_get32(link + 8);

        // The logical drive is relative to its record and must be in the
        // extended partition, after the record
        if (type != PARTITION_TYPE_EMPTY && !is_extended(type))
        {
            uint64_t start = record + relative;

            if (relative == 0 || start + count > extended_start + extended_count)
            {
                table->problems |= PARTITION_PROBLEM_OUTSIDE;
            }
            else
            {
                add_entry(table, disk_sectors, start, count, PARTITION_KIND_LOGICAL, number, type);
            }

            if (number < 255)
            {
                number++;
            }
        }

        // The next record is relative to the start of the extended partition
        if (!is_extended(link_type) || link_start == 0)
        {
            return;
        }

        if (link_start >= extended_count)
        {
            table->problems |= PARTITION_PROBLEM_OUTSIDE;
            return;
        }

        record = extended_start + link_start;
    }
}

// Checks a GPT header and the CRC32 of its entry array. Returns 1 if both
// are good, and the position and the size of the entries.
static uint8_t read_gpt_header(uint8_t device, uint64_t lba, uint64_t disk_sectors, uint64_t * entries_lba,
                               uint32_t * entry_count, uint32_t * entry_size, uint64_t * first_usable,
                               uint64_t * last_usable, uint64_t * alternate)
{
    if (block_read_sector(device, lba, sector) != BLOCK_OK || !fs_equal(sector, "EFI PART", 8))
    {
        return 0;
    }

    uint32_t header_size = fs_get32(sector + 12);
    uint32_t header_crc = fs_get32(sector + 16);

    if (header_size < GPT_HEADER_MIN_SIZE || header_size > BLOCK_SECTOR_SIZE)
    {
        return 0;
    }

    // The CRC32 of the header is computed with its own field as 0
    fs_put32(sector + 16, 0);
    if (partition_crc32(0, sector, header_size) != header_crc)
    {
        return 0;
    }

    uint64_t my_lba = fs_get64(sector + 24);
    *alternate = fs_get64(sector + 32);
    *first_usable = fs_get64(sector + 40);
    *last_usable = fs_get64(sector + 48);
    *entries_lba = fs_get64(sector + 72);
    *entry_count = fs_get32(sector + 80);
    *entry_size = fs_get32(sector + 84);
    uint32_t entries_crc = fs_get32(sector + 88);

    // The entry size is 128 times a power of 2
    if (my_lba != lba || *first_usable > *last_usable || *last_usable >= disk_sectors ||
        *entry_size < GPT_ENTRY_MIN_SIZE || *entry_size > 4096 || fs_log2(*entry_size) == 0xFF ||
        *entry_count == 0 || *entry_count > PARTITION_GPT_MAX_ENTRIES)
    {
        return 0;
    }

    uint32_t bytes = *entry_count * *entry_size;
    uint32_t sectors = (bytes + BLOCK_SECTOR_SIZE - 1) / BLOCK_SECTOR_SIZE;

    if (*entries_lba < 2 || *entries_lba >= disk_sectors || sectors > disk_sectors - *entries_lba)
    {
        return 0;
    }

    uint32_t crc = 0;

    for (uint32_t i = 0; i < sectors; i++)
    {
        if (block_read_sector(device, *entries_lba + i, sector) != BLOCK_OK)
        {
            return 0;
        }

        uint32_t length = (bytes > BLOCK_SECTOR_SIZE) ? BLOCK_SECTOR_SIZE : bytes;
        crc = partition_crc32(crc, sector, length);
        bytes -= length;
    }

    return crc == entries_crc;
}

static void read_gpt(uint8_t device, struct partition_table * table, uint64_t disk_sectors)
{
    uint64_t entries_lba = 0;
    uint64_t first_usable = 0;
    uint64_t last_usable = 0;
    uint64_t alternate = 0;
    uint32_t entry_count = 0;
    uint32_t entry_size = 0;

    table->scheme = PARTITION_SCHEME_GPT;

    if (!read_gpt_header(device, 1, disk_sectors, &entries_lba, &entry_count, &entry_size, &first_usable,
                         &last_usable, &alternate))
    {
        table->problems |= PARTITION_PROBLEM_GPT_PRIMARY;

        if (!read_gpt_header(device, disk_sectors - 1, disk_sectors, &entries_lba, &entry_count, &entry_size,
                             &first_usable, &last_usable, &alternate))
        {
            table->problems |= PARTITION_PROBLEM_GPT_BAD;
            return;
        }
    }

    for (uint32_t i = 0; i < entry_count; i++)
    {
        // An entry's first 128 bytes are in one sector: the entry size is
        // 128 times a power of 2
        uint32_t offset = i * entry_size;

        if (block_read_sector(device, entries_lba + offset / BLOCK_SECTOR_SIZE, sector) != BLOCK_OK)
        {
            table->problems |= PARTITION_PROBLEM_READ;
            return;
        }

        const uint8_t * entry = sector + offset % BLOCK_SECTOR_SIZE;
        uint8_t used = 0;

        for (uint8_t j = 0; j < 16; j++)
        {
            used |= entry[j];
        }

        if (!used)
        {
            continue;
        }

        uint64_t first = fs_get64(entry + 32);
        uint64_t last = fs_get64(entry + 40);

        if (first < first_usable || last > last_usable || first > last)
        {
            table->problems |= PARTITION_PROBLEM_OUTSIDE;
            continue;
        }

        add_entry(table, disk_sectors, first, last - first + 1, PARTITION_KIND_GPT,
                  (uint8_t) ((i < 255) ? i + 1 : 255), 0);
    }
}

static uint8_t has_fatx_superblock(uint8_t device, uint64_t lba)
{
    return block_read_sector(device, lba, sector) == BLOCK_OK && fs_equal(sector, "FATX", 4);
}

// The fixed partitions of an original Xbox disk, if the X partition is there
static uint8_t read_xbox(uint8_t device, struct partition_table * table, uint64_t disk_sectors)
{
    uint64_t first = xbox_partitions[0].offset / BLOCK_SECTOR_SIZE;

    if (first >= disk_sectors || !has_fatx_superblock(device, first))
    {
        return 0;
    }

    table->scheme = PARTITION_SCHEME_XBOX;

    for (uint32_t i = 0; i < XBOX_PARTITION_COUNT; i++)
    {
        const struct xbox_partition * xbox = &xbox_partitions[i];
        uint64_t start = xbox->offset / BLOCK_SECTOR_SIZE;

        if (start >= disk_sectors || !has_fatx_superblock(device, start))
        {
            continue;
        }

        uint64_t count = (xbox->size == 0) ? disk_sectors - start : xbox->size / BLOCK_SECTOR_SIZE;

        add_entry(table, disk_sectors, start, count, PARTITION_KIND_XBOX, (uint8_t) xbox->letter, 0);
    }

    return 1;
}

static uint8_t has_xtaf_superblock(uint8_t device, uint64_t lba)
{
    return block_read_sector(device, lba, sector) == BLOCK_OK && fs_equal(sector, "XTAF", 4);
}

// The fixed partitions of an Xbox 360 disk, if the Data partition is there
static uint8_t read_xbox360(uint8_t device, struct partition_table * table, uint64_t disk_sectors)
{
    uint64_t data = xbox360_partitions[XBOX360_PARTITION_COUNT - 1].offset / BLOCK_SECTOR_SIZE;

    if (data >= disk_sectors || !has_xtaf_superblock(device, data))
    {
        return 0;
    }

    table->scheme = PARTITION_SCHEME_XBOX360;

    for (uint32_t i = 0; i < XBOX360_PARTITION_COUNT; i++)
    {
        const struct xbox360_partition * xbox = &xbox360_partitions[i];
        uint64_t start = xbox->offset / BLOCK_SECTOR_SIZE;

        if (!has_xtaf_superblock(device, start))
        {
            continue;
        }

        uint64_t count = (xbox->size == 0) ? disk_sectors - start : xbox->size / BLOCK_SECTOR_SIZE;

        add_entry(table, disk_sectors, start, count, PARTITION_KIND_XBOX360, xbox->number, 0);
    }

    return 1;
}

uint8_t partition_scan(uint8_t device, struct partition_table * table)
{
    table->scheme = PARTITION_SCHEME_NONE;
    table->problems = 0;
    table->count = 0;

    struct block_device * block = block_get(device);

    if (block == NULL)
    {
        return BLOCK_ERROR_NO_DEVICE;
    }

    if (block->sector_size != BLOCK_SECTOR_SIZE)
    {
        return BLOCK_ERROR_UNSUPPORTED;
    }

    uint64_t disk_sectors = block->sector_count;

    if (disk_sectors == 0)
    {
        return BLOCK_OK;
    }

    if (block->flags & BLOCK_FLAG_NO_PARTITIONS)
    {
        add_whole_disk(table, disk_sectors);
        return BLOCK_OK;
    }

    uint8_t result = block_read_sector(device, 0, sector);

    if (result != BLOCK_OK)
    {
        table->problems |= PARTITION_PROBLEM_READ;
        return result;
    }

    if (is_volume_boot_sector(sector))
    {
        add_whole_disk(table, disk_sectors);
        return BLOCK_OK;
    }

    if (sector[MBR_SIGNATURE_OFFSET] != 0x55 || sector[MBR_SIGNATURE_OFFSET + 1] != 0xAA)
    {
        if (!read_xbox(device, table, disk_sectors) && !read_xbox360(device, table, disk_sectors))
        {
            add_whole_disk(table, disk_sectors);
        }
        return BLOCK_OK;
    }

    // Copy the entries: the sector buffer is used again below
    uint8_t entries[4][MBR_ENTRY_SIZE];
    uint8_t protective = 0;

    for (uint8_t i = 0; i < 4; i++)
    {
        fs_copy(entries[i], sector + MBR_ENTRIES_OFFSET + i * MBR_ENTRY_SIZE, MBR_ENTRY_SIZE);

        if (entries[i][0] != 0x00 && entries[i][0] != 0x80)
        {
            // Not an MBR, such as the boot sector of an unknown file system
            table->problems |= PARTITION_PROBLEM_BAD_STATUS;
            add_whole_disk(table, disk_sectors);
            return BLOCK_OK;
        }

        if (entries[i][4] == PARTITION_TYPE_GPT_PROTECTIVE)
        {
            protective = 1;
        }
    }

    if (protective)
    {
        read_gpt(device, table, disk_sectors);
        return BLOCK_OK;
    }

    table->scheme = PARTITION_SCHEME_MBR;

    uint8_t extended_found = 0;
    uint64_t extended_start = 0;
    uint64_t extended_count = 0;

    for (uint8_t i = 0; i < 4; i++)
    {
        uint8_t type = entries[i][4];
        uint32_t start = fs_get32(entries[i] + 8);
        uint32_t count = fs_get32(entries[i] + 12);

        if (type == PARTITION_TYPE_EMPTY)
        {
            continue;
        }

        if (is_extended(type))
        {
            if (extended_found)
            {
                table->problems |= PARTITION_PROBLEM_EXTENDED;
                continue;
            }

            if (start == 0 || count == 0 || start >= disk_sectors || count > disk_sectors - start)
            {
                table->problems |= PARTITION_PROBLEM_OUTSIDE;
                continue;
            }

            extended_found = 1;
            extended_start = start;
            extended_count = count;
            continue;
        }

        // Sector 0 is the MBR itself
        if (start == 0)
        {
            table->problems |= PARTITION_PROBLEM_OUTSIDE;
            continue;
        }

        add_entry(table, disk_sectors, start, count, PARTITION_KIND_PRIMARY, (uint8_t) (i + 1), type);
    }

    if (extended_found)
    {
        // The primary partitions must not be in the extended one
        for (uint32_t i = 0; i < table->count; i++)
        {
            const struct partition * other = &table->entries[i];

            if (extended_start < other->start + other->count && other->start < extended_start + extended_count)
            {
                table->problems |= PARTITION_PROBLEM_OVERLAP;
                return BLOCK_OK;
            }
        }

        read_logical_drives(device, table, disk_sectors, extended_start, extended_count);
    }

    return BLOCK_OK;
}

static void append_text(char * text, uint32_t * length, const char * part)
{
    while (*part != '\0' && *length < 15)
    {
        text[(*length)++] = *part++;
    }

    text[*length] = '\0';
}

static void append_number(char * text, uint32_t * length, uint32_t value)
{
    char digits[4];
    uint32_t count = 0;

    do
    {
        digits[count++] = (char) ('0' + value % 10);
        value /= 10;
    } while (value != 0 && count < 3);

    while (count > 0 && *length < 15)
    {
        text[(*length)++] = digits[--count];
    }

    text[*length] = '\0';
}

void partition_describe(const struct partition * entry, char text[16])
{
    uint32_t length = 0;
    char letter[2] = { (char) entry->number, '\0' };

    text[0] = '\0';

    switch (entry->kind)
    {
        case PARTITION_KIND_PRIMARY:
        case PARTITION_KIND_LOGICAL:
            append_text(text, &length, "MBR ");
            append_number(text, &length, entry->number);
            break;
        case PARTITION_KIND_GPT:
            append_text(text, &length, "GPT ");
            append_number(text, &length, entry->number);
            break;
        case PARTITION_KIND_XBOX:
            append_text(text, &length, "Xbox ");
            append_text(text, &length, letter);
            break;
        case PARTITION_KIND_XBOX360:
        {
            static const char * const names[] = { "360 SysExt", "360 SysExt2", "360 Compat", "360 Data" };

            append_text(text, &length, (entry->number < 4) ? names[entry->number] : "Xbox 360");
            break;
        }
        default:
            append_text(text, &length, "whole disk");
            break;
    }
}
