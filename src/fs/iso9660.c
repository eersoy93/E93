/* DESCRIPTION: E93 ISO 9660 File System Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "iso9660.h"

#include <stddef.h>

#include "../drivers/cdrom.h"
#include "../libc/memory.h"

// The volume descriptors start at logical block 16
#define ISO9660_FIRST_DESCRIPTOR_LBA  16

// Upper bound for the volume descriptor scan, against broken discs
#define ISO9660_MAX_DESCRIPTORS       64

// Sectors read ahead with one ATAPI command
#define ISO9660_CACHE_SECTORS         8

static uint8_t volume_mounted = 0;
static uint8_t volume_drive = 0;
static uint32_t volume_blocks = 0;
static iso9660_file_t root_directory;
static char volume_label[33];

// Read-ahead cache of consecutive sectors
static uint8_t cache_data[ISO9660_CACHE_SECTORS * CDROM_SECTOR_SIZE];
static uint8_t cache_valid = 0;
static uint8_t cache_drive = 0;
static uint32_t cache_lba = 0;
static uint32_t cache_count = 0;

static uint32_t sectors_for_bytes(uint32_t size)
{
    return size / CDROM_SECTOR_SIZE + ((size % CDROM_SECTOR_SIZE) != 0);
}

// Returns the data of one sector, or NULL on a read error. On a cache miss
// the following sectors are read too, but never at or after end_lba, so a
// read does not run past the end of the file or of the volume.
// The pointer is valid until the next call.
static const uint8_t * get_sector(uint8_t drive, uint32_t lba, uint32_t end_lba)
{
    if (cache_valid && cache_drive == drive && lba >= cache_lba && lba - cache_lba < cache_count)
    {
        return cache_data + (lba - cache_lba) * CDROM_SECTOR_SIZE;
    }

    if (volume_mounted && end_lba > volume_blocks)
    {
        end_lba = volume_blocks;
    }

    uint32_t count = 1;
    if (end_lba > lba)
    {
        count = end_lba - lba;
        if (count > ISO9660_CACHE_SECTORS)
        {
            count = ISO9660_CACHE_SECTORS;
        }
    }

    cache_valid = 0;
    if (cdrom_read_sectors(drive, lba, (uint8_t) count, cache_data) != 0)
    {
        return NULL;
    }

    cache_valid = 1;
    cache_drive = drive;
    cache_lba = lba;
    cache_count = count;

    return cache_data;
}

static iso9660_file_t file_from_record(const iso9660_dir_record_t * record)
{
    iso9660_file_t file;

    file.extent = record->extent_location_le;
    file.size = record->data_length_le;
    file.flags = record->file_flags;

    return file;
}

// Finds the directory record at or after *position and moves *position past it
static uint8_t next_record(const iso9660_file_t * directory, uint32_t * position,
                           const iso9660_dir_record_t ** record)
{
    uint32_t end_lba = directory->extent + sectors_for_bytes(directory->size);

    while (*position < directory->size)
    {
        uint32_t offset = *position % CDROM_SECTOR_SIZE;
        const uint8_t * sector = get_sector(volume_drive, directory->extent + *position / CDROM_SECTOR_SIZE, end_lba);

        if (sector == NULL)
        {
            return ISO9660_ERROR_READ;
        }

        uint8_t length = sector[offset];

        // Records do not cross sectors; a zero length pads to the next sector
        if (length == 0)
        {
            *position += CDROM_SECTOR_SIZE - offset;
            continue;
        }

        const iso9660_dir_record_t * found = (const iso9660_dir_record_t *) (sector + offset);

        if (length < sizeof(iso9660_dir_record_t) || offset + length > CDROM_SECTOR_SIZE ||
            sizeof(iso9660_dir_record_t) + found->file_identifier_length > length)
        {
            return ISO9660_ERROR_CORRUPT;
        }

        *position += length;
        *record = found;

        return ISO9660_OK;
    }

    return ISO9660_END;
}

// Identifiers 0x00 and 0x01 stand for the directory itself and its parent
static uint8_t is_self_or_parent(const iso9660_dir_record_t * record)
{
    return record->file_identifier_length == 1 && record->file_identifier[0] <= 1;
}

// Length of a file identifier without its ";version" suffix and without
// the dot that ends names that have no extension
static uint32_t name_length(const iso9660_dir_record_t * record)
{
    uint32_t length = record->file_identifier_length;

    for (uint32_t i = 0; i < length; i++)
    {
        if (record->file_identifier[i] == ';')
        {
            length = i;
            break;
        }
    }

    if (length > 0 && record->file_identifier[length - 1] == '.')
    {
        length--;
    }

    return length;
}

static char upper_case(char character)
{
    if (character >= 'a' && character <= 'z')
    {
        return character - 'a' + 'A';
    }

    return character;
}

static uint8_t name_matches(const iso9660_dir_record_t * record, const char * name, uint32_t length)
{
    if (is_self_or_parent(record))
    {
        uint32_t dots = record->file_identifier[0] + 1;  // "." or ".."

        return length == dots && name[0] == '.' && (dots == 1 || name[1] == '.');
    }

    if (name_length(record) != length)
    {
        return 0;
    }

    for (uint32_t i = 0; i < length; i++)
    {
        if (upper_case((char) record->file_identifier[i]) != upper_case(name[i]))
        {
            return 0;
        }
    }

    return 1;
}

static uint8_t is_cd001(const int8_t id[5])
{
    return id[0] == 'C' && id[1] == 'D' && id[2] == '0' && id[3] == '0' && id[4] == '1';
}

static uint8_t mount_drive(uint8_t drive)
{
    for (uint32_t i = 0; i < ISO9660_MAX_DESCRIPTORS; i++)
    {
        uint32_t lba = ISO9660_FIRST_DESCRIPTOR_LBA + i;
        const uint8_t * sector = get_sector(drive, lba, lba + 1);

        if (sector == NULL)
        {
            return ISO9660_ERROR_READ;
        }

        const iso9660_vd_t * descriptor = (const iso9660_vd_t *) sector;

        if (!is_cd001(descriptor->id) || descriptor->type == ISO9660_VD_TERMINATOR)
        {
            return ISO9660_ERROR_NO_VOLUME;
        }

        if (descriptor->type == ISO9660_VD_PRIMARY)
        {
            const iso9660_pvd_t * primary = (const iso9660_pvd_t *) sector;

            if (primary->logical_block_size_le != CDROM_SECTOR_SIZE)
            {
                return ISO9660_ERROR_UNSUPPORTED;
            }

            root_directory = file_from_record((const iso9660_dir_record_t *) primary->root_directory_record);
            volume_blocks = primary->volume_space_size_le;

            // The volume identifier, padded with spaces
            uint32_t length = sizeof(primary->volume_id);

            while (length > 0 && (primary->volume_id[length - 1] == ' ' || primary->volume_id[length - 1] == 0))
            {
                length--;
            }

            for (uint32_t i = 0; i < length; i++)
            {
                volume_label[i] = (char) primary->volume_id[i];
            }
            volume_label[length] = '\0';
            volume_drive = drive;
            volume_mounted = 1;

            return ISO9660_OK;
        }
    }

    return ISO9660_ERROR_NO_VOLUME;
}

uint8_t iso9660_mount(void)
{
    uint8_t result = ISO9660_ERROR_NO_VOLUME;

    volume_mounted = 0;
    cache_valid = 0;

    for (uint8_t drive = 0; drive < CDROM_DRIVE_SLOTS; drive++)
    {
        if (cdrom_is_present(drive))
        {
            result = mount_drive(drive);

            if (result == ISO9660_OK)
            {
                break;
            }
        }
    }

    return result;
}

uint8_t iso9660_is_mounted(void)
{
    return volume_mounted;
}

uint8_t iso9660_get_drive(void)
{
    return volume_drive;
}

uint8_t iso9660_get_root(iso9660_file_t * root)
{
    if (!volume_mounted)
    {
        return ISO9660_ERROR_NOT_MOUNTED;
    }

    *root = root_directory;
    return ISO9660_OK;
}

uint32_t iso9660_get_blocks(void)
{
    return volume_mounted ? volume_blocks : 0;
}

void iso9660_get_label(char * label, uint32_t size)
{
    uint32_t i = 0;

    while (volume_mounted && volume_label[i] != '\0' && i + 1 < size)
    {
        label[i] = volume_label[i];
        i++;
    }

    if (size > 0)
    {
        label[i] = '\0';
    }
}

uint8_t iso9660_open(const char * path, iso9660_file_t * file)
{
    if (!volume_mounted)
    {
        return ISO9660_ERROR_NOT_MOUNTED;
    }

    iso9660_file_t current = root_directory;

    while (1)
    {
        while (*path == '/')
        {
            path++;
        }

        if (*path == '\0')
        {
            break;
        }

        uint32_t length = 0;
        while (path[length] != '\0' && path[length] != '/')
        {
            length++;
        }

        if (!(current.flags & ISO9660_FILE_FLAG_DIRECTORY))
        {
            return ISO9660_ERROR_NOT_DIRECTORY;
        }

        uint32_t position = 0;
        const iso9660_dir_record_t * record = NULL;
        uint8_t result = 0;

        while ((result = next_record(&current, &position, &record)) == ISO9660_OK)
        {
            if (name_matches(record, path, length))
            {
                break;
            }
        }

        if (result == ISO9660_END)
        {
            return ISO9660_ERROR_NOT_FOUND;
        }
        if (result != ISO9660_OK)
        {
            return result;
        }

        // Files split into several extents are not supported yet
        if (record->file_flags & ISO9660_FILE_FLAG_MULTI_EXTENT)
        {
            return ISO9660_ERROR_UNSUPPORTED;
        }

        current = file_from_record(record);
        path += length;
    }

    *file = current;

    return ISO9660_OK;
}

uint8_t iso9660_read(const iso9660_file_t * file, uint32_t offset, void * buffer,
                     uint32_t size, uint32_t * bytes_read)
{
    uint32_t done = 0;

    *bytes_read = 0;

    if (!volume_mounted)
    {
        return ISO9660_ERROR_NOT_MOUNTED;
    }

    if (offset >= file->size)
    {
        return ISO9660_OK;
    }

    if (size > file->size - offset)
    {
        size = file->size - offset;
    }

    uint32_t end_lba = file->extent + sectors_for_bytes(file->size);

    while (done < size)
    {
        uint32_t position = offset + done;
        const uint8_t * sector = get_sector(volume_drive, file->extent + position / CDROM_SECTOR_SIZE, end_lba);

        if (sector == NULL)
        {
            *bytes_read = done;
            return ISO9660_ERROR_READ;
        }

        uint32_t in_sector = position % CDROM_SECTOR_SIZE;
        uint32_t chunk = CDROM_SECTOR_SIZE - in_sector;

        if (chunk > size - done)
        {
            chunk = size - done;
        }

        memory_copy((uint8_t *) sector + in_sector, (uint8_t *) buffer + done, chunk);
        done += chunk;
    }

    *bytes_read = done;

    return ISO9660_OK;
}

uint8_t iso9660_read_directory(const iso9660_file_t * directory, uint32_t * position,
                               iso9660_dir_entry_t * entry)
{
    if (!volume_mounted)
    {
        return ISO9660_ERROR_NOT_MOUNTED;
    }

    if (!(directory->flags & ISO9660_FILE_FLAG_DIRECTORY))
    {
        return ISO9660_ERROR_NOT_DIRECTORY;
    }

    const iso9660_dir_record_t * record = NULL;
    uint8_t result = 0;

    while ((result = next_record(directory, position, &record)) == ISO9660_OK)
    {
        // Skip "." and ".." and the associated files of other entries
        if (!is_self_or_parent(record) && !(record->file_flags & ISO9660_FILE_FLAG_ASSOCIATED_FILE))
        {
            break;
        }
    }

    if (result != ISO9660_OK)
    {
        return result;
    }

    uint32_t length = name_length(record);

    if (length > ISO9660_NAME_SIZE - 1)
    {
        length = ISO9660_NAME_SIZE - 1;
    }

    for (uint32_t i = 0; i < length; i++)
    {
        entry->name[i] = (char) record->file_identifier[i];
    }
    entry->name[length] = '\0';

    entry->size = record->data_length_le;
    entry->is_directory = (record->file_flags & ISO9660_FILE_FLAG_DIRECTORY) != 0;
    entry->file = file_from_record(record);
    entry->recorded = record->recording_date_and_time;

    return ISO9660_OK;
}

const char * iso9660_error_string(uint8_t result)
{
    switch (result)
    {
        case ISO9660_OK:
            return "Success";
        case ISO9660_END:
            return "End of directory";
        case ISO9660_ERROR_NOT_MOUNTED:
            return "No CD-ROM file system is mounted";
        case ISO9660_ERROR_NO_VOLUME:
            return "No ISO 9660 volume was found";
        case ISO9660_ERROR_READ:
            return "The CD-ROM could not be read";
        case ISO9660_ERROR_CORRUPT:
            return "The file system is damaged";
        case ISO9660_ERROR_UNSUPPORTED:
            return "This file system feature is not supported";
        case ISO9660_ERROR_NOT_FOUND:
            return "File not found";
        case ISO9660_ERROR_NOT_DIRECTORY:
            return "Not a directory";
        default:
            return "Unknown error";
    }
}
