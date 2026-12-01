/* DESCRIPTION: E93 User-Mode Program ELF Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef APP_ELF_H
#define APP_ELF_H

#include <stdint.h>

// Reads the headers of a program for user mode: the shell or an
// application. It is an ELF file (32-bit, little-endian, i386, an
// executable) linked at address 0, which the kernel loads at the start of
// the program's memory. The segments are copied to their addresses, the
// bytes after their data are zeros, and the stack follows them, at the
// end of the memory. No hardware is used here (host tests).

// The ELF header and the program headers must be in the first bytes of
// the file, which the loader reads first
#define APP_ELF_HEADER_SIZE 512

#define APP_ELF_MAX_SEGMENTS 4

// Results
#define APP_ELF_OK            0
#define APP_ELF_NOT_ELF       1   // No ELF header
#define APP_ELF_WRONG_KIND    2   // Not a 32-bit little-endian i386 executable
#define APP_ELF_BAD_HEADERS   3   // Program headers or segments that cannot be loaded
#define APP_ELF_TOO_LARGE     4   // It does not fit in the memory with its stack

// A segment to load: file_size bytes from offset to address, then zeros
// up to memory_size
struct app_elf_segment
{
    uint32_t offset;
    uint32_t address;
    uint32_t file_size;
    uint32_t memory_size;
};

struct app_elf_image
{
    uint32_t entry;
    uint32_t segment_count;
    struct app_elf_segment segments[APP_ELF_MAX_SEGMENTS];
    uint32_t end;          // The end of the last segment
    uint32_t size;         // The memory that the program takes, with its stack: the size of its segments
};

// Reads the headers from header (the first header_size bytes of the file,
// at most APP_ELF_HEADER_SIZE) of a file of file_size bytes. The program
// must fit in memory_size bytes with a stack of stack_size bytes after its
// segments, at a 16-byte boundary.
uint8_t app_elf_read(const uint8_t * header, uint32_t header_size, uint32_t file_size, uint32_t memory_size,
                     uint32_t stack_size, struct app_elf_image * image);

#endif
