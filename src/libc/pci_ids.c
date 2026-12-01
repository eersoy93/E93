/* DESCRIPTION: E93 C Library PCI ID Database Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The database is a text file. The lines used here look like this:
//
//   8086  Intel Corporation             <- vendor ID and name
//   <TAB>1237  440FX - 82441FX PMC      <- device ID and name of that vendor
//   <TAB><TAB>1af4 1100  Qemu virtual machine  <- subsystem of that device
//
// The list of device classes at the end of the file looks like this:
//
//   C 01  Mass storage controller       <- class ID and name
//   <TAB>01  IDE interface              <- subclass of that class
//   <TAB><TAB>80  ISA Compatibility ... <- programming interface
//
// Lines that start with '#' are comments. pci_ids_lookup() skips the
// subsystems and the classes.

#include "pci_ids.h"

#include "../drivers/cdrom.h"
#include "../fs/iso9660.h"
#include "../fs/vfs.h"

#include <stddef.h>

#define PCI_IDS_LINE_SIZE  256

// Reads a file line by line, one CD-ROM sector at a time: from the
// CD-ROM, or through the volume table from a hard disk volume (when E93 is
// started from a hard disk or a USB stick image without a CD)
struct line_reader
{
    struct vfs_volume * volume;   // NULL: the file is on the CD-ROM
    struct vfs_dir_entry entry;   // The file on the volume
    iso9660_file_t file;
    uint32_t offset;     // File offset of the next chunk
    uint32_t position;   // Next unread byte in buffer
    uint32_t length;     // Bytes in buffer
    uint8_t result;      // ISO9660_* code of the last read
    uint8_t buffer[CDROM_SECTOR_SIZE];
};

static struct line_reader reader;
static char line[PCI_IDS_LINE_SIZE];

// Stores the next line, without the line break, into text (cut to size - 1
// characters). Returns 0 at the end of the file or on a read error.
static uint8_t read_line(struct line_reader * source, char * text, uint32_t size)
{
    uint32_t length = 0;
    uint8_t got_data = 0;

    while (1)
    {
        if (source->position == source->length)
        {
            uint32_t bytes_read = 0;

            if (source->volume == NULL)
            {
                source->result = iso9660_read(&source->file, source->offset, source->buffer,
                                              sizeof(source->buffer), &bytes_read);
            }
            else
            {
                uint8_t vfs_result = source->volume->operations->read(source->volume, &source->entry.node,
                                                                      source->offset, source->buffer,
                                                                      sizeof(source->buffer), &bytes_read);

                source->result = (vfs_result == VFS_OK) ? ISO9660_OK : ISO9660_ERROR_READ;
            }
            if (source->result != ISO9660_OK || bytes_read == 0)
            {
                break;
            }

            source->offset += bytes_read;
            source->position = 0;
            source->length = bytes_read;
        }

        char character = (char) source->buffer[source->position++];
        got_data = 1;

        if (character == '\n')
        {
            break;
        }

        if (character != '\r' && length < size - 1)
        {
            text[length++] = character;
        }
    }

    text[length] = '\0';

    return got_data && source->result == ISO9660_OK;
}

static int hex_digit_value(char character)
{
    if (character >= '0' && character <= '9')
    {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f')
    {
        return character - 'a' + 10;
    }
    if (character >= 'A' && character <= 'F')
    {
        return character - 'A' + 10;
    }

    return -1;
}

// Reads an ID of exactly four hex digits that is followed by a space
static uint8_t parse_id(const char * text, uint16_t * id)
{
    uint16_t value = 0;

    for (int i = 0; i < 4; i++)
    {
        int digit = hex_digit_value(text[i]);

        if (digit < 0)
        {
            return 0;
        }

        value = (uint16_t) ((value << 4) | digit);
    }

    if (text[4] != ' ')
    {
        return 0;
    }

    *id = value;

    return 1;
}

// Returns how many bytes the UTF-8 character starting with the byte has
static uint32_t utf8_length(uint8_t first_byte)
{
    if (first_byte >= 0xF0)
    {
        return 4;
    }

    if (first_byte >= 0xE0)
    {
        return 3;
    }

    if (first_byte >= 0xC0)
    {
        return 2;
    }

    return 1;
}

// Copies a UTF-8 name after skipping the spaces in front of it. A name that
// does not fit is cut before a whole character.
static void copy_name(char * destination, const char * source)
{
    uint32_t length = 0;

    while (*source == ' ')
    {
        source++;
    }

    while (*source != '\0')
    {
        uint32_t character_length = utf8_length((uint8_t) *source);

        if (length + character_length > PCI_IDS_NAME_SIZE - 1)
        {
            break;
        }

        // Copy the character; stop early at the end of a broken one
        for (uint32_t i = 0; i < character_length && *source != '\0'; i++)
        {
            destination[length++] = *source++;
        }
    }

    destination[length] = '\0';
}

// Reads an ID of exactly two hex digits that is followed by a space
static uint8_t parse_class_id(const char * text, uint8_t * id)
{
    int high = hex_digit_value(text[0]);
    int low = (high < 0) ? -1 : hex_digit_value(text[1]);

    if (low < 0 || text[2] != ' ')
    {
        return 0;
    }

    *id = (uint8_t) ((high << 4) | low);

    return 1;
}

// What the line being read belongs to
#define SECTION_NONE     0
#define SECTION_VENDOR   1   // A vendor and its devices
#define SECTION_CLASS    2   // A device class and its subclasses

static void clear_details(struct pci_ids_details * details)
{
    details->subsystem_vendor_name[0] = '\0';
    details->subsystem_name[0] = '\0';
    details->class_name[0] = '\0';
    details->subclass_name[0] = '\0';
    details->prog_if_name[0] = '\0';
}

// The lines of a vendor (no TAB), of one of its devices (one TAB) and of
// a subsystem of that device (two TABs)
static void match_vendor_line(struct pci_ids_entry * entries, struct pci_ids_details * details, uint32_t count,
                              uint16_t vendor_id)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (entries[i].vendor_id == vendor_id)
        {
            copy_name(entries[i].vendor_name, line + 4);
        }

        if (details != NULL && details[i].subsystem_vendor_id == vendor_id)
        {
            copy_name(details[i].subsystem_vendor_name, line + 4);
        }
    }
}

static void match_device_line(struct pci_ids_entry * entries, uint32_t count, uint16_t vendor_id,
                              uint16_t device_id)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (entries[i].vendor_id == vendor_id && entries[i].device_id == device_id)
        {
            copy_name(entries[i].device_name, line + 5);
        }
    }
}

static void match_subsystem_line(struct pci_ids_entry * entries, struct pci_ids_details * details, uint32_t count,
                                 uint16_t vendor_id, uint16_t device_id)
{
    uint16_t subsystem_vendor_id = 0;
    uint16_t subsystem_id = 0;

    if (!parse_id(line + 2, &subsystem_vendor_id) || !parse_id(line + 7, &subsystem_id))
    {
        return;
    }

    for (uint32_t i = 0; i < count; i++)
    {
        if (entries[i].vendor_id == vendor_id && entries[i].device_id == device_id
            && details[i].subsystem_vendor_id == subsystem_vendor_id && details[i].subsystem_id == subsystem_id)
        {
            copy_name(details[i].subsystem_name, line + 11);
        }
    }
}

// The lines of a class ("C" and the ID), of a subclass (one TAB) and of a
// programming interface (two TABs). level is 0, 1 or 2 for them.
static void match_class_line(struct pci_ids_details * details, uint32_t count, uint8_t level, uint8_t class_id,
                             uint8_t subclass_id, uint8_t prog_if, const char * name)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (details[i].class_id != class_id)
        {
            continue;
        }

        if (level == 0)
        {
            copy_name(details[i].class_name, name);
        }
        else if (details[i].subclass_id == subclass_id)
        {
            if (level == 1)
            {
                copy_name(details[i].subclass_name, name);
            }
            else if (details[i].prog_if == prog_if)
            {
                copy_name(details[i].prog_if_name, name);
            }
        }
    }
}

// Finds the database on the volumes of the hard disks: "C:/ETC/PCI.IDS",
// "D:/ETC/PCI.IDS", ... The floppy drives are not tried, as they are slow
// and the database does not fit on most floppy disks.
static uint8_t open_on_volumes(struct line_reader * source)
{
    char path[sizeof(PCI_IDS_PATH) + 2];

    for (uint32_t i = 0; i < vfs_volume_count(); i++)
    {
        struct vfs_volume * volume = vfs_volume_at(i);

        if (volume == NULL || volume->letter < 'C' || volume->state != VFS_STATE_MOUNTED)
        {
            continue;
        }

        path[0] = volume->letter;
        path[1] = ':';

        for (uint32_t c = 0; c < sizeof(PCI_IDS_PATH); c++)
        {
            path[c + 2] = PCI_IDS_PATH[c];
        }

        struct vfs_volume * found = NULL;

        if (vfs_open(path, &found, &source->entry, NULL, 0) == VFS_OK && !source->entry.node.is_directory)
        {
            source->volume = found;
            return 1;
        }
    }

    return 0;
}

// Looks up the names; details is NULL for pci_ids_lookup()
static uint8_t lookup(struct pci_ids_entry * entries, struct pci_ids_details * details, uint32_t count)
{
    uint16_t highest_vendor_id = 0;

    for (uint32_t i = 0; i < count; i++)
    {
        entries[i].vendor_name[0] = '\0';
        entries[i].device_name[0] = '\0';

        if (entries[i].vendor_id > highest_vendor_id)
        {
            highest_vendor_id = entries[i].vendor_id;
        }

        if (details != NULL)
        {
            clear_details(&details[i]);
        }
    }

    reader.volume = NULL;

    uint8_t result = iso9660_open(PCI_IDS_PATH, &reader.file);

    // Without the file on the CD-ROM, the hard disk volumes are tried
    if (result != ISO9660_OK && !open_on_volumes(&reader))
    {
        return result;
    }

    reader.offset = 0;
    reader.position = 0;
    reader.length = 0;
    reader.result = ISO9660_OK;

    uint8_t section = SECTION_NONE;
    uint8_t in_device = 0;
    uint16_t vendor_id = 0;
    uint16_t device_id = 0;
    uint8_t in_subclass = 0;
    uint8_t class_id = 0;
    uint8_t subclass_id = 0;
    uint16_t id = 0;
    uint8_t small_id = 0;

    while (read_line(&reader, line, sizeof(line)))
    {
        if (line[0] == '#' || line[0] == '\0')
        {
            continue;
        }

        if (section == SECTION_VENDOR && line[0] == '\t')
        {
            if (line[1] == '\t')
            {
                if (details != NULL && in_device)
                {
                    match_subsystem_line(entries, details, count, vendor_id, device_id);
                }
            }
            else if (parse_id(line + 1, &id))
            {
                device_id = id;
                in_device = 1;
                match_device_line(entries, count, vendor_id, device_id);
            }
            else
            {
                in_device = 0;
            }
        }
        else if (section == SECTION_CLASS && line[0] == '\t')
        {
            if (line[1] == '\t')
            {
                if (in_subclass && parse_class_id(line + 2, &small_id))
                {
                    match_class_line(details, count, 2, class_id, subclass_id, small_id, line + 4);
                }
            }
            else if (parse_class_id(line + 1, &small_id))
            {
                subclass_id = small_id;
                in_subclass = 1;
                match_class_line(details, count, 1, class_id, subclass_id, 0, line + 3);
            }
            else
            {
                in_subclass = 0;
            }
        }
        else if (parse_id(line, &id))
        {
            // The vendors are sorted by ID, so no later line can match,
            // and without details nothing after the vendors is needed
            if (details == NULL && id > highest_vendor_id)
            {
                break;
            }

            vendor_id = id;
            section = SECTION_VENDOR;
            in_device = 0;
            match_vendor_line(entries, details, count, vendor_id);
        }
        else if (details != NULL && line[0] == 'C' && line[1] == ' ' && parse_class_id(line + 2, &small_id))
        {
            class_id = small_id;
            section = SECTION_CLASS;
            in_subclass = 0;
            match_class_line(details, count, 0, class_id, 0, 0, line + 4);
        }
        else
        {
            // Another list, such as the device classes ("C 00  ...") for
            // pci_ids_lookup(), begins
            section = SECTION_NONE;
        }
    }

    return reader.result;
}

uint8_t pci_ids_lookup(struct pci_ids_entry * entries, uint32_t count)
{
    return lookup(entries, NULL, count);
}

uint8_t pci_ids_lookup_details(struct pci_ids_entry * entries, struct pci_ids_details * details, uint32_t count)
{
    return lookup(entries, details, count);
}
