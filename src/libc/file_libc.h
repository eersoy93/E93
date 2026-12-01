/* DESCRIPTION: E93 C Library File Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FILE_LIBC_H
#define FILE_LIBC_H

#include <stdint.h>

// The shell commands for drives, directories and files. Paths are as
// fs/vfs.h describes them: "C:\DOCS\NEW", "C:NEW", "\DOCS", "DOCS/NEW",
// with '\' or '/'. A path with spaces may also be put in double quotes.

// Mounts the CD-ROM file system; prints an error if it cannot
void mount_cdrom(void);

// Registers the disks, mounts the CD-ROM, finds the volumes and gives them
// drive letters. Prints only the floppy controller line and errors; DRIVES
// lists the volumes.
void file_system_init(void);

// "X:": makes the drive the current drive
void change_drive(char letter);

// Changes the current directory of a drive; an empty path prints the
// current directory, and "X:" prints that drive's current directory
void change_directory(char * arguments);

// Prints the current drive and directory, such as "C:\BOOT\GRUB"
void print_working_directory(void);

// Lists a directory; an empty path is the current directory
void list_directory(char * arguments);

// Prints a text file
void print_file(char * arguments);

// MKDIR and MD, RMDIR and RD
void make_directory(char * arguments);
void make_directory_short(char * arguments);
void remove_directory(char * arguments);
void remove_directory_short(char * arguments);

// DRIVES: lists the volumes with their letters, file systems, sizes,
// free space, labels and where they are
void list_drives(void);

// For the file commands (libc/file_ops_libc.c too):
//
// Prints "<message>: <path>" for a VFS result. I/O and medium errors name
// the device, and a read-only drive tells why.
void print_file_error(char * path, uint8_t result);

// Takes the path from the arguments of a command: the text up to its end,
// spaces included, or a text in double quotes. Prints an error and returns
// NULL if more follows the quotes.
char * path_argument(char * command_name, char * arguments);

#endif
