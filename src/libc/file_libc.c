/* DESCRIPTION: E93 C Library File Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "file_libc.h"

#include "../drivers/cdrom.h"
#include "../fs/iso9660.h"
#include "../fs/path.h"
#include "io.h"
#include "memory.h"
#include "string.h"

static uint8_t file_buffer[CDROM_SECTOR_SIZE];

// The directory that relative paths start from, always an absolute path
static char current_directory[PATH_SIZE] = "/";

// The absolute path of the argument of the last command
static char resolved_path[PATH_SIZE];

static void print_file_error(char * path, uint8_t result)
{
    print((char *) iso9660_error_string(result), ERROR_COLOR);
    print(": ", ERROR_COLOR);
    println(path, INPUT_COLOR);
}

// Makes resolved_path the absolute path of path. Prints an error and
// returns 0 if it is too long.
static uint8_t resolve_path(char * path)
{
    if (path_resolve(current_directory, path, resolved_path, PATH_SIZE) != PATH_OK)
    {
        print("Path is too long: ", ERROR_COLOR);
        println(path, INPUT_COLOR);
        return 0;
    }

    return 1;
}

static char upper_case_char(char character)
{
    if (character >= 'a' && character <= 'z')
    {
        return character - 'a' + 'A';
    }

    return character;
}

static uint8_t names_equal_ignoring_case(const char * name_1, const char * name_2, uint32_t length)
{
    for (uint32_t i = 0; i < length; i++)
    {
        if (upper_case_char(name_1[i]) != upper_case_char(name_2[i]))
        {
            return 0;
        }
    }

    return 1;
}

// Names are found without regard to case, so "CD /BOOT" opens "/boot".
// This changes each component of an existing absolute path to the case
// that its directory entry has on the CD.
static void use_names_from_cd(char * path)
{
    uint32_t start = 1;

    while (path[start] != '\0')
    {
        uint32_t length = 0;
        while (path[start + length] != '\0' && path[start + length] != '/')
        {
            length++;
        }

        // Open the parent directory: the path up to this component
        char saved = path[start];
        path[start] = '\0';

        iso9660_file_t parent;
        uint8_t result = iso9660_open(path, &parent);

        path[start] = saved;

        iso9660_dir_entry_t entry;
        uint32_t position = 0;

        while (result == ISO9660_OK &&
               (result = iso9660_read_directory(&parent, &position, &entry)) == ISO9660_OK)
        {
            if (strlen(entry.name) == length && names_equal_ignoring_case(entry.name, path + start, length))
            {
                memory_copy((uint8_t *) entry.name, (uint8_t *) (path + start), length);
                break;
            }
        }

        start += length;
        if (path[start] == '/')
        {
            start++;
        }
    }
}

void mount_cdrom(void)
{
    println("Mounting the CD-ROM file system...", OUTPUT_COLOR);

    uint8_t result = iso9660_mount();

    if (result == ISO9660_OK)
    {
        char drive_str[12] = "";
        int_to_ascii(iso9660_get_drive(), drive_str);

        print("ISO 9660 file system mounted from IDE device ", OUTPUT_COLOR);
        print(drive_str, OUTPUT_COLOR);
        println(".", OUTPUT_COLOR);
    }
    else
    {
        print("CD-ROM file system is not mounted: ", ERROR_COLOR);
        println((char *) iso9660_error_string(result), ERROR_COLOR);
    }
}

void change_directory(char * path)
{
    if (path[0] == '\0')
    {
        print_working_directory();
        return;
    }

    if (!resolve_path(path))
    {
        return;
    }

    iso9660_file_t directory;
    uint8_t result = iso9660_open(resolved_path, &directory);

    if (result == ISO9660_OK && !(directory.flags & ISO9660_FILE_FLAG_DIRECTORY))
    {
        result = ISO9660_ERROR_NOT_DIRECTORY;
    }

    if (result != ISO9660_OK)
    {
        print_file_error(path, result);
        return;
    }

    use_names_from_cd(resolved_path);
    memory_copy((uint8_t *) resolved_path, (uint8_t *) current_directory, strlen(resolved_path) + 1);
}

void print_working_directory(void)
{
    println(current_directory, OUTPUT_COLOR);
}

void list_directory(char * path)
{
    if (!resolve_path(path))
    {
        return;
    }

    iso9660_file_t directory;
    uint8_t result = iso9660_open(resolved_path, &directory);

    if (result == ISO9660_OK && !(directory.flags & ISO9660_FILE_FLAG_DIRECTORY))
    {
        result = ISO9660_ERROR_NOT_DIRECTORY;
    }

    if (result != ISO9660_OK)
    {
        print_file_error(path, result);
        return;
    }

    iso9660_dir_entry_t entry;
    uint32_t position = 0;
    uint32_t entries = 0;

    while ((result = iso9660_read_directory(&directory, &position, &entry)) == ISO9660_OK)
    {
        if (entry.is_directory)
        {
            print("<DIR>       ", VARIABLE_COLOR);
        }
        else
        {
            char size_str[12] = "";
            int_to_ascii((int32_t) entry.size, size_str);

            // Right-align the size in a 11 character column
            for (uint16_t i = strlen(size_str); i < 11; i++)
            {
                print(" ", OUTPUT_COLOR);
            }
            print(size_str, OUTPUT_COLOR);
            print(" ", OUTPUT_COLOR);
        }

        println(entry.name, OUTPUT_COLOR);
        entries++;
    }

    if (result != ISO9660_END)
    {
        print_file_error(path, result);
        return;
    }

    char entries_str[12] = "";
    int_to_ascii((int32_t) entries, entries_str);

    print(entries_str, OUTPUT_COLOR);
    println(" entries", OUTPUT_COLOR);
}

void print_file(char * path)
{
    if (path[0] == '\0')
    {
        println("Usage: TYPE <file>", ERROR_COLOR);
        return;
    }

    if (!resolve_path(path))
    {
        return;
    }

    iso9660_file_t file;
    uint8_t result = iso9660_open(resolved_path, &file);

    if (result == ISO9660_OK && (file.flags & ISO9660_FILE_FLAG_DIRECTORY))
    {
        println("This is a directory, use DIR to list it.", ERROR_COLOR);
        return;
    }

    uint32_t offset = 0;
    uint32_t bytes_read = 0;
    char last_character = '\n';

    while (result == ISO9660_OK)
    {
        result = iso9660_read(&file, offset, file_buffer, sizeof(file_buffer), &bytes_read);

        if (bytes_read == 0)
        {
            break;
        }

        for (uint32_t i = 0; i < bytes_read; i++)
        {
            char character = (char) file_buffer[i];

            if (character == '\t')
            {
                print("    ", OUTPUT_COLOR);
            }
            else if (character == '\n' || (character >= ' ' && character <= '~') || (uint8_t) character >= 0x80)
            {
                // Bytes from 80h are parts of UTF-8 characters, which the
                // screen decodes
                print_char(character, OUTPUT_COLOR);
            }
            else if (character != '\r')
            {
                // Control characters
                print_char('?', OUTPUT_COLOR);
            }

            last_character = character;
        }

        offset += bytes_read;
    }

    // Keep the prompt on its own line
    if (last_character != '\n')
    {
        print("\n", OUTPUT_COLOR);
    }

    if (result != ISO9660_OK)
    {
        print_file_error(path, result);
    }
}
