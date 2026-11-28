/* DESCRIPTION: E93 C Library File Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FILE_LIBC_H
#define FILE_LIBC_H

// Mounts the CD-ROM file system and reports the result
void mount_cdrom(void);

// Lists a directory of the CD-ROM; an empty path is the root directory
void list_directory(char * path);

// Prints a text file of the CD-ROM
void print_file(char * path);

#endif
