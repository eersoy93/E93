/* DESCRIPTION: E93 C Library PCI ID Database Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// The database is a text file. The lines used here look like this:
//
//   8086  Intel Corporation             <- vendor ID and name
//   <TAB>1237  440FX - 82441FX PMC      <- device ID and name of that vendor
//
// Lines that start with '#' are comments. Subsystem lines (two TABs) and
// the device class list at the end of the file are skipped.

#include "pci_ids.h"

#include "../drivers/cdrom.h"
#include "../fs/iso9660.h"

#define PCI_IDS_LINE_SIZE  256

// Reads a file line by line, one CD-ROM sector at a time
struct line_reader
{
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

            source->result = iso9660_read(&source->file, source->offset, source->buffer,
                                          sizeof(source->buffer), &bytes_read);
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

uint8_t pci_ids_lookup(struct pci_ids_entry * entries, uint32_t count)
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
    }

    uint8_t result = iso9660_open(PCI_IDS_PATH, &reader.file);

    if (result != ISO9660_OK)
    {
        return result;
    }

    reader.offset = 0;
    reader.position = 0;
    reader.length = 0;
    reader.result = ISO9660_OK;

    uint8_t in_vendor = 0;
    uint16_t vendor_id = 0;
    uint16_t id = 0;

    while (read_line(&reader, line, sizeof(line)))
    {
        if (line[0] == '\t')
        {
            if (in_vendor && parse_id(line + 1, &id))
            {
                for (uint32_t i = 0; i < count; i++)
                {
                    if (entries[i].vendor_id == vendor_id && entries[i].device_id == id)
                    {
                        copy_name(entries[i].device_name, line + 5);
                    }
                }
            }
        }
        else if (parse_id(line, &id))
        {
            // The vendors are sorted by ID, so no later line can match
            if (id > highest_vendor_id)
            {
                break;
            }

            vendor_id = id;
            in_vendor = 1;

            for (uint32_t i = 0; i < count; i++)
            {
                if (entries[i].vendor_id == vendor_id)
                {
                    copy_name(entries[i].vendor_name, line + 4);
                }
            }
        }
        else if (line[0] != '#' && line[0] != '\0')
        {
            // Another list, such as the device classes ("C 00  ..."), begins
            in_vendor = 0;
        }
    }

    return reader.result;
}
