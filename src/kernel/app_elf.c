/* DESCRIPTION: E93 User-Mode Program ELF Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "app_elf.h"

// The fields of the ELF header and of a program header that are used
// (the ELF specification, Tool Interface Standard 1.2)
#define ELF_HEADER_SIZE           52
#define ELF_IDENT_CLASS           4
#define ELF_IDENT_DATA            5
#define ELF_IDENT_VERSION         6
#define ELF_CLASS_32              1
#define ELF_DATA_LITTLE_ENDIAN    1
#define ELF_TYPE                  16
#define ELF_MACHINE               18
#define ELF_VERSION               20
#define ELF_ENTRY                 24
#define ELF_PROGRAM_HEADERS       28
#define ELF_PROGRAM_HEADER_SIZE   42
#define ELF_PROGRAM_HEADER_COUNT  44
#define ELF_TYPE_EXECUTABLE       2
#define ELF_MACHINE_386           3

#define PROGRAM_HEADER_SIZE       32
#define PROGRAM_TYPE              0
#define PROGRAM_OFFSET            4
#define PROGRAM_ADDRESS           8
#define PROGRAM_FILE_SIZE         16
#define PROGRAM_MEMORY_SIZE       20
#define PROGRAM_FLAGS             24
#define PROGRAM_TYPE_LOAD         1
#define PROGRAM_FLAG_EXECUTE      1

static uint16_t read16(const uint8_t * bytes)
{
    return (uint16_t) (bytes[0] | (bytes[1] << 8));
}

static uint32_t read32(const uint8_t * bytes)
{
    return (uint32_t) bytes[0] | ((uint32_t) bytes[1] << 8) | ((uint32_t) bytes[2] << 16) |
           ((uint32_t) bytes[3] << 24);
}

uint8_t app_elf_read(const uint8_t * header, uint32_t header_size, uint32_t file_size, uint32_t memory_size,
                     uint32_t stack_size, struct app_elf_image * image)
{
    if (header_size > file_size)
    {
        header_size = file_size;
    }

    if (header_size < ELF_HEADER_SIZE || header[0] != 0x7F || header[1] != 'E' || header[2] != 'L' ||
        header[3] != 'F')
    {
        return APP_ELF_NOT_ELF;
    }

    if (header[ELF_IDENT_CLASS] != ELF_CLASS_32 || header[ELF_IDENT_DATA] != ELF_DATA_LITTLE_ENDIAN ||
        header[ELF_IDENT_VERSION] != 1 || read16(header + ELF_TYPE) != ELF_TYPE_EXECUTABLE ||
        read16(header + ELF_MACHINE) != ELF_MACHINE_386 || read32(header + ELF_VERSION) != 1)
    {
        return APP_ELF_WRONG_KIND;
    }

    uint32_t table = read32(header + ELF_PROGRAM_HEADERS);
    uint32_t count = read16(header + ELF_PROGRAM_HEADER_COUNT);

    // The program headers must be in the bytes that were read
    if (read16(header + ELF_PROGRAM_HEADER_SIZE) != PROGRAM_HEADER_SIZE || count == 0 || table > header_size ||
        count > (header_size - table) / PROGRAM_HEADER_SIZE)
    {
        return APP_ELF_BAD_HEADERS;
    }

    image->entry = read32(header + ELF_ENTRY);
    image->segment_count = 0;
    image->end = 0;

    uint8_t entry_found = 0;

    for (uint32_t i = 0; i < count; i++)
    {
        const uint8_t * program = header + table + i * PROGRAM_HEADER_SIZE;

        if (read32(program + PROGRAM_TYPE) != PROGRAM_TYPE_LOAD)
        {
            continue;
        }

        struct app_elf_segment segment = {
            .offset = read32(program + PROGRAM_OFFSET),
            .address = read32(program + PROGRAM_ADDRESS),
            .file_size = read32(program + PROGRAM_FILE_SIZE),
            .memory_size = read32(program + PROGRAM_MEMORY_SIZE)
        };

        // The data must be in the file, and the segment in the memory
        if (image->segment_count == APP_ELF_MAX_SEGMENTS || segment.file_size > segment.memory_size ||
            segment.offset > file_size || segment.file_size > file_size - segment.offset)
        {
            return APP_ELF_BAD_HEADERS;
        }

        if (segment.address > memory_size || segment.memory_size > memory_size - segment.address)
        {
            return APP_ELF_TOO_LARGE;
        }

        // The segments must not overlap each other
        for (uint32_t j = 0; j < image->segment_count; j++)
        {
            struct app_elf_segment * other = &image->segments[j];

            if (segment.address < other->address + other->memory_size &&
                other->address < segment.address + segment.memory_size)
            {
                return APP_ELF_BAD_HEADERS;
            }
        }

        if ((read32(program + PROGRAM_FLAGS) & PROGRAM_FLAG_EXECUTE) && image->entry >= segment.address &&
            image->entry - segment.address < segment.memory_size)
        {
            entry_found = 1;
        }

        if (segment.address + segment.memory_size > image->end)
        {
            image->end = segment.address + segment.memory_size;
        }

        image->segments[image->segment_count++] = segment;
    }

    // The program starts in a segment of code
    if (!entry_found)
    {
        return APP_ELF_BAD_HEADERS;
    }

    // The stack follows the segments at a 16-byte boundary
    uint32_t stack_start = (image->end + 15) & ~(uint32_t) 15;

    if (stack_start > memory_size || stack_size > memory_size - stack_start)
    {
        return APP_ELF_TOO_LARGE;
    }

    image->size = stack_start + stack_size;
    return APP_ELF_OK;
}
