/* DESCRIPTION: E93 C Library File Writing Commands Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FILE_OPS_LIBC_H
#define FILE_OPS_LIBC_H

// The shell commands that write files. Paths are as in libc/file_libc.h; a
// path with spaces is put in double quotes. '*' and '?' in the last name of
// a source choose the files whose names match (the long or the short name
// on FAT), and "*.*" matches all of them.

// DEL and DELETE <file>: deletes files. A directory, "*" or "*.*" deletes
// all files in a directory after asking "Are you sure (Y/N)?". Files with
// the read-only attribute are not deleted ("Access denied").
void delete_command(char * arguments);
void delete_command_long(char * arguments);

// COPY [/Y] <source> [destination]: copies files, from any drive, to a
// directory (the current one without a destination) or to a new name for
// one file. Asks before a file is replaced, unless /Y is given.
void copy_command(char * arguments);

// MOVE [/Y] <source> <destination>: on the same drive renames or moves
// files and directories; to another drive copies files and deletes them.
void move_command(char * arguments);

// NEWFILE <file> [text]: makes a new file, empty or with a line of text
void new_file_command(char * arguments);

#endif
