/* DESCRIPTION: E93 ISO 9660 File System Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "iso9660.h"

#include <stddef.h>

#include "../drivers/cdrom.h"
#include "cd_cache.h"
#include "fs_bytes.h"
#include "fs_name.h"
#include "rock_ridge.h"

// The volume descriptors start at logical block 16
#define ISO9660_FIRST_DESCRIPTOR_LBA  16

// Upper bound for the volume descriptor scan, against broken discs
#define ISO9660_MAX_DESCRIPTORS       64

// The Supplementary Volume Descriptor of Joliet: its escape sequences, which
// name a UCS-2 level, and where its fields are
#define JOLIET_ESCAPE_OFFSET   88
#define VOLUME_ID_OFFSET       40
#define ROOT_RECORD_OFFSET     156

// CD-ROM XA keeps 14 bytes of its own before the System Use entries
#define XA_SYSTEM_USE_BYTES    14

// Bounds against loops in broken discs
#define MAX_CONTINUATIONS      32
#define MAX_LINKS              8

// A path with the targets of the links in it put in
#define WALK_SIZE              2048

static uint8_t volume_mounted = 0;
static uint8_t volume_drive = 0;
static uint32_t volume_blocks = 0;
static uint8_t volume_names = ISO9660_NAMES_PLAIN;
static uint8_t susp_skip = 0;        // Bytes before the System Use entries
static iso9660_file_t root_directory;
static char volume_label[65];

// The record being decoded, copied out of the sector cache because its
// continuation areas are read from the disc too
static uint8_t record_copy[256];
static struct rr_info rock;
static uint16_t units[RR_NAME_SIZE];
static iso9660_dir_entry_t walk_entry;
static char walk_path[2][WALK_SIZE];

static uint32_t sectors_for_bytes(uint32_t size)
{
    return size / CDROM_SECTOR_SIZE + ((size % CDROM_SECTOR_SIZE) != 0);
}

static const uint8_t * get_sector(uint8_t drive, uint32_t lba, uint32_t end_lba)
{
    if (volume_mounted && end_lba > volume_blocks)
    {
        end_lba = volume_blocks;
    }

    return cd_cache_get(drive, lba, end_lba);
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

// Length of a file identifier without its ";version" suffix
static uint32_t without_version(const uint8_t * identifier, uint32_t length, uint32_t unit)
{
    for (uint32_t i = 0; i + unit <= length; i += unit)
    {
        if (identifier[i + unit - 1] == ';' && (unit == 1 || identifier[i] == 0))
        {
            return i;
        }
    }

    return length - length % unit;
}

// Adds the System Use entries of a record to rock, with its continuation
// areas. skip is the number of bytes before them.
static uint8_t parse_system_use(const iso9660_dir_record_t * record, uint32_t skip)
{
    // The field follows the identifier and its padding to an even offset
    uint32_t start = sizeof(iso9660_dir_record_t) + record->file_identifier_length;

    start += start & 1;
    rr_reset(&rock);

    if (start + skip >= record->length)
    {
        return ISO9660_OK;
    }

    rr_parse((const uint8_t *) record + start + skip, record->length - start - skip, &rock);

    for (uint32_t i = 0; i < MAX_CONTINUATIONS && (rock.found & RR_FOUND_CONTINUATION); i++)
    {
        uint32_t block = rock.continuation_block;
        uint32_t offset = rock.continuation_offset;
        uint32_t length = rock.continuation_length;

        if (offset >= CDROM_SECTOR_SIZE || length > CDROM_SECTOR_SIZE - offset)
        {
            return ISO9660_ERROR_CORRUPT;
        }

        const uint8_t * sector = get_sector(volume_drive, block, block + 1);

        if (sector == NULL)
        {
            return ISO9660_ERROR_READ;
        }

        rr_parse(sector + offset, length, &rock);
    }

    return ISO9660_OK;
}

// Copies the next record of the directory into record_copy
static uint8_t copy_record(const iso9660_file_t * directory, uint32_t * position)
{
    const iso9660_dir_record_t * record = NULL;
    uint8_t result = next_record(directory, position, &record);

    if (result == ISO9660_OK)
    {
        fs_copy(record_copy, record, record->length);
    }

    return result;
}

// The directory at an extent, with the size that its "." record gives
static uint8_t directory_at(uint32_t extent, iso9660_file_t * directory)
{
    iso9660_file_t first = { extent, CDROM_SECTOR_SIZE, ISO9660_FILE_FLAG_DIRECTORY };
    uint32_t position = 0;
    const iso9660_dir_record_t * record = NULL;
    uint8_t result = next_record(&first, &position, &record);

    if (result != ISO9660_OK)
    {
        return (result == ISO9660_END) ? ISO9660_ERROR_CORRUPT : result;
    }

    directory->extent = extent;
    directory->size = record->data_length_le;
    directory->flags = ISO9660_FILE_FLAG_DIRECTORY;

    return ISO9660_OK;
}

// The parent of a directory, from its second record, ".."
static uint8_t parent_of(const iso9660_file_t * directory, iso9660_file_t * parent)
{
    uint32_t position = 0;
    uint8_t result = copy_record(directory, &position);

    if (result == ISO9660_OK)
    {
        result = copy_record(directory, &position);
    }

    if (result != ISO9660_OK)
    {
        return (result == ISO9660_END) ? ISO9660_ERROR_CORRUPT : result;
    }

    const iso9660_dir_record_t * record = (const iso9660_dir_record_t *) record_copy;

    *parent = file_from_record(record);

    if (volume_names != ISO9660_NAMES_ROCK_RIDGE)
    {
        return ISO9660_OK;
    }

    result = parse_system_use(record, susp_skip);

    // A moved directory names the parent that it has in the tree of names
    if (result == ISO9660_OK && (rock.found & RR_FOUND_PARENT))
    {
        return directory_at(rock.parent, parent);
    }

    return result;
}

// Bytes that are taken as Latin-1 characters
static void latin1_name(const uint8_t * bytes, uint32_t count, char * name)
{
    uint32_t length = 0;

    name[0] = '\0';

    for (uint32_t i = 0; i < count; i++)
    {
        fs_utf8_append(name, ISO9660_NAME_SIZE, &length, bytes[i]);
    }
}

// The name of a record in the volume's names. ISO 9660 identifiers end with
// ";version", and with a dot if they have no extension.
static void record_name(const iso9660_dir_record_t * record, char * name)
{
    const uint8_t * identifier = record->file_identifier;
    uint32_t length = record->file_identifier_length;

    if (volume_names == ISO9660_NAMES_ROCK_RIDGE && (rock.found & RR_FOUND_NAME))
    {
        // The names are bytes; UTF-8 is kept, and others are Latin-1
        if (fs_utf8_to_utf16(rock.name, rock.name_length, units, RR_NAME_SIZE) != FS_INVALID_UNITS)
        {
            fs_copy(name, rock.name, rock.name_length + 1);
        }
        else
        {
            latin1_name((const uint8_t *) rock.name, rock.name_length, name);
        }
    }
    else if (volume_names == ISO9660_NAMES_JOLIET)
    {
        // UCS-2 (and UTF-16 pairs), big-endian
        uint32_t count = without_version(identifier, length, 2) / 2;

        for (uint32_t i = 0; i < count; i++)
        {
            units[i] = (uint16_t) ((identifier[2 * i] << 8) | identifier[2 * i + 1]);
        }

        fs_utf16_to_utf8(units, count, name, ISO9660_NAME_SIZE);
    }
    else
    {
        length = without_version(identifier, length, 1);

        if (length > 0 && identifier[length - 1] == '.')
        {
            length--;
        }

        latin1_name(identifier, length, name);
    }

    fs_clean_name(name);
}

// Fills the entry from record_copy. *listed is 0 for the records that are
// not files of the directory.
static uint8_t entry_from_record(iso9660_dir_entry_t * entry, uint8_t * listed)
{
    const iso9660_dir_record_t * record = (const iso9660_dir_record_t *) record_copy;

    *listed = 0;

    // "." and ".." and the associated files of other entries
    if (is_self_or_parent(record) || (record->file_flags & ISO9660_FILE_FLAG_ASSOCIATED_FILE))
    {
        return ISO9660_OK;
    }

    entry->file = file_from_record(record);
    entry->is_link = 0;
    entry->link[0] = '\0';
    entry->recorded = record->recording_date_and_time;

    if (volume_names == ISO9660_NAMES_ROCK_RIDGE)
    {
        uint8_t result = parse_system_use(record, susp_skip);

        if (result != ISO9660_OK)
        {
            return result;
        }

        // A moved directory is listed where its CL entry is instead
        if (rock.found & RR_FOUND_RELOCATED)
        {
            return ISO9660_OK;
        }

        if (rock.found & RR_FOUND_TIME)
        {
            fs_copy(&entry->recorded, rock.time, sizeof(rock.time));
        }
    }

    record_name(record, entry->name);

    if (volume_names == ISO9660_NAMES_ROCK_RIDGE)
    {
        if ((rock.found & RR_FOUND_LINK) && (rock.found & RR_FOUND_MODE) &&
            (rock.mode & RR_MODE_TYPE) == RR_MODE_LINK)
        {
            entry->is_link = 1;
            fs_copy(entry->link, rock.link, rock.link_length + 1);
        }

        if (rock.found & RR_FOUND_CHILD)
        {
            uint8_t result = directory_at(rock.child, &entry->file);

            if (result != ISO9660_OK)
            {
                return result;
            }
        }
    }

    entry->size = entry->file.size;
    entry->is_directory = (entry->file.flags & ISO9660_FILE_FLAG_DIRECTORY) != 0;
    *listed = 1;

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

    uint8_t listed = 0;

    while (!listed)
    {
        uint8_t result = copy_record(directory, position);

        if (result == ISO9660_OK)
        {
            result = entry_from_record(entry, &listed);
        }

        if (result != ISO9660_OK)
        {
            return result;
        }
    }

    return ISO9660_OK;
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

// Finds the entry of a name in a directory: the one with the same bytes, or
// else the first one without regard to case
static uint8_t find_entry(const iso9660_file_t * directory, const char * name, uint32_t length,
                          iso9660_dir_entry_t * entry)
{
    uint32_t position = 0;
    uint32_t start = 0;
    uint32_t other_case = 0;
    uint8_t has_other_case = 0;
    uint8_t result = 0;

    while ((result = iso9660_read_directory(directory, &position, entry)) == ISO9660_OK)
    {
        uint32_t entry_length = text_length(entry->name);

        if (entry_length == length && fs_equal(entry->name, name, length))
        {
            return ISO9660_OK;
        }

        if (!has_other_case && fs_names_equal(name, length, entry->name, entry_length))
        {
            other_case = start;
            has_other_case = 1;
        }

        start = position;
    }

    if (result != ISO9660_END)
    {
        return result;
    }

    return has_other_case ? iso9660_read_directory(directory, &other_case, entry) : ISO9660_ERROR_NOT_FOUND;
}

// Follows a path from a directory, through symbolic links
static uint8_t walk(const iso9660_file_t * start, const char * path, iso9660_file_t * file)
{
    iso9660_file_t current = *start;
    uint32_t links = 0;
    uint32_t buffer = 0;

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

        uint8_t result = ISO9660_OK;

        if (length == 1 && path[0] == '.')
        {
            // The same directory
        }
        else if (length == 2 && path[0] == '.' && path[1] == '.')
        {
            iso9660_file_t parent;

            result = parent_of(&current, &parent);
            current = parent;
        }
        else
        {
            result = find_entry(&current, path, length, &walk_entry);

            if (result == ISO9660_OK && walk_entry.is_link)
            {
                // The target, then what is left of the path
                char * joined = walk_path[buffer];
                uint32_t used = 0;
                const char * parts[3] = { walk_entry.link, "/", path + length };

                if (++links > MAX_LINKS)
                {
                    return ISO9660_ERROR_NOT_FOUND;
                }

                for (uint32_t i = 0; i < 3; i++)
                {
                    for (uint32_t j = 0; parts[i][j] != '\0'; j++)
                    {
                        if (used + 1 >= WALK_SIZE)
                        {
                            return ISO9660_ERROR_NOT_FOUND;
                        }

                        joined[used++] = parts[i][j];
                    }
                }

                joined[used] = '\0';
                buffer ^= 1;
                path = joined;

                if (joined[0] == '/')
                {
                    current = root_directory;
                }

                continue;
            }

            if (result == ISO9660_OK)
            {
                // Files split into several extents are not supported yet
                if (walk_entry.file.flags & ISO9660_FILE_FLAG_MULTI_EXTENT)
                {
                    return ISO9660_ERROR_UNSUPPORTED;
                }

                current = walk_entry.file;
            }
        }

        if (result != ISO9660_OK)
        {
            return result;
        }

        path += length;
    }

    *file = current;

    return ISO9660_OK;
}

uint8_t iso9660_lookup(const iso9660_file_t * directory, const char * name, uint32_t length,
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

    uint8_t result = find_entry(directory, name, length, entry);

    if (result != ISO9660_OK || !entry->is_link)
    {
        return result;
    }

    result = walk(directory, entry->link, &entry->file);

    if (result == ISO9660_OK)
    {
        entry->size = entry->file.size;
        entry->is_directory = (entry->file.flags & ISO9660_FILE_FLAG_DIRECTORY) != 0;
    }

    return result;
}

static uint8_t is_cd001(const int8_t id[5])
{
    return id[0] == 'C' && id[1] == 'D' && id[2] == '0' && id[3] == '0' && id[4] == '1';
}

// Joliet's escape sequences "%/@", "%/C" and "%/E": UCS-2 levels 1 to 3
static uint8_t is_joliet(const uint8_t * descriptor)
{
    const uint8_t * escape = descriptor + JOLIET_ESCAPE_OFFSET;

    return escape[0] == '%' && escape[1] == '/' && (escape[2] == '@' || escape[2] == 'C' || escape[2] == 'E');
}

// The volume identifier, padded with spaces: bytes, or UCS-2 for Joliet
static void read_label(const uint8_t * identifier, uint8_t joliet)
{
    uint32_t count = joliet ? 16 : 32;
    uint32_t used = 0;

    for (uint32_t i = 0; i < count; i++)
    {
        units[i] = joliet ? (uint16_t) ((identifier[2 * i] << 8) | identifier[2 * i + 1]) : identifier[i];
    }

    while (count > 0 && (units[count - 1] == ' ' || units[count - 1] == 0))
    {
        count--;
    }

    volume_label[0] = '\0';

    for (uint32_t i = 0; i < count; i++)
    {
        fs_utf8_append(volume_label, sizeof(volume_label), &used, units[i]);
    }
}

// Rock Ridge is used if the "." record of the root directory starts with SP
// and has the PX entry that every record of Rock Ridge has
static uint8_t find_rock_ridge(uint8_t * found)
{
    uint32_t position = 0;
    uint8_t result = copy_record(&root_directory, &position);

    *found = 0;
    susp_skip = 0;

    if (result != ISO9660_OK)
    {
        return (result == ISO9660_END) ? ISO9660_ERROR_CORRUPT : result;
    }

    const iso9660_dir_record_t * record = (const iso9660_dir_record_t *) record_copy;
    uint32_t start = sizeof(iso9660_dir_record_t) + record->file_identifier_length;
    uint32_t offset = 0;
    uint8_t skip = 0;

    start += start & 1;

    if (start >= record->length)
    {
        return ISO9660_OK;
    }

    if (!rr_find_sp(record_copy + start, record->length - start, &skip))
    {
        offset = XA_SYSTEM_USE_BYTES;

        if (start + offset >= record->length ||
            !rr_find_sp(record_copy + start + offset, record->length - start - offset, &skip))
        {
            return ISO9660_OK;
        }
    }

    result = parse_system_use(record, offset);

    if (result == ISO9660_OK && (rock.found & RR_FOUND_MODE))
    {
        susp_skip = skip;
        *found = 1;
    }

    return result;
}

uint8_t iso9660_mount_drive(uint8_t drive)
{
    iso9660_file_t joliet_root = { 0, 0, 0 };
    uint8_t has_primary = 0;
    uint8_t has_joliet = 0;

    iso9660_unmount();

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
            break;
        }

        const iso9660_pvd_t * volume = (const iso9660_pvd_t *) sector;

        if (descriptor->type == ISO9660_VD_PRIMARY && !has_primary)
        {
            if (volume->logical_block_size_le != CDROM_SECTOR_SIZE)
            {
                return ISO9660_ERROR_UNSUPPORTED;
            }

            root_directory = file_from_record((const iso9660_dir_record_t *) volume->root_directory_record);
            volume_blocks = volume->volume_space_size_le;
            read_label(sector + VOLUME_ID_OFFSET, 0);
            has_primary = 1;
        }
        else if (descriptor->type == ISO9660_VD_SUPPLEMENTARY && !has_joliet && is_joliet(sector) &&
                 volume->logical_block_size_le == CDROM_SECTOR_SIZE)
        {
            joliet_root = file_from_record((const iso9660_dir_record_t *) (sector + ROOT_RECORD_OFFSET));
            has_joliet = 1;
        }
    }

    if (!has_primary)
    {
        return ISO9660_ERROR_NO_VOLUME;
    }

    volume_drive = drive;
    volume_mounted = 1;

    uint8_t rock_ridge = 0;
    uint8_t result = find_rock_ridge(&rock_ridge);

    if (result != ISO9660_OK)
    {
        volume_mounted = 0;
        return result;
    }

    if (rock_ridge)
    {
        volume_names = ISO9660_NAMES_ROCK_RIDGE;
    }
    else if (has_joliet)
    {
        volume_names = ISO9660_NAMES_JOLIET;
        root_directory = joliet_root;

        // The Joliet label is read again: it has more characters
        for (uint32_t i = 0; i < ISO9660_MAX_DESCRIPTORS; i++)
        {
            uint32_t lba = ISO9660_FIRST_DESCRIPTOR_LBA + i;
            const uint8_t * sector = get_sector(drive, lba, lba + 1);

            if (sector == NULL || sector[0] == ISO9660_VD_TERMINATOR)
            {
                break;
            }

            if (sector[0] == ISO9660_VD_SUPPLEMENTARY && is_joliet(sector))
            {
                read_label(sector + VOLUME_ID_OFFSET, 1);
                break;
            }
        }
    }

    return ISO9660_OK;
}

void iso9660_unmount(void)
{
    volume_mounted = 0;
    volume_names = ISO9660_NAMES_PLAIN;
    susp_skip = 0;
    cd_cache_reset();
}

uint8_t iso9660_mount(void)
{
    uint8_t result = ISO9660_ERROR_NO_VOLUME;

    iso9660_unmount();

    for (uint8_t drive = 0; drive < CDROM_DRIVE_SLOTS; drive++)
    {
        if (cdrom_is_present(drive))
        {
            result = iso9660_mount_drive(drive);

            if (result == ISO9660_OK)
            {
                break;
            }
        }
    }

    return result;
}

uint8_t iso9660_get_names(void)
{
    return volume_names;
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

    return walk(&root_directory, path, file);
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

        fs_copy((uint8_t *) buffer + done, sector + in_sector, chunk);
        done += chunk;
    }

    *bytes_read = done;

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
