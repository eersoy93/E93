/* DESCRIPTION: E93 Open Files Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VFS_FILE_H
#define VFS_FILE_H

#include <stdint.h>

#include "vfs.h"

// A file or a directory that a program has open, for the file system
// calls (kernel/file_handle.c). It keeps its volume and its node, so each
// call goes on without walking the path again. Files are written only at
// their end (the drivers add bytes there); reading goes on from a position
// that SEEK moves.
//
// The medium of a removable drive may be changed while a file is open:
// the file keeps the media generation of its volume, and the calls give
// VFS_ERROR_MEDIA_CHANGED once the volume was mounted again.

// How a file is opened (the same bits as E93_OPEN_ of user/syscalls.h)
#define VFS_FILE_READ      0x01   // It can be read (a directory: listed)
#define VFS_FILE_WRITE     0x02   // Bytes can be added at its end
#define VFS_FILE_CREATE    0x04   // It is made if it is not there
#define VFS_FILE_TRUNCATE  0x08   // An existing file is made empty (deleted and made again)
#define VFS_FILE_NEW       0x10   // It is made; VFS_ERROR_EXISTS if it is there
#define VFS_FILE_MODES     0x1F
#define VFS_FILE_DIRECTORY 0x80   // Set by vfs_file_open() for a directory

// Where vfs_file_seek() counts from
#define VFS_SEEK_SET 0
#define VFS_SEEK_CUR 1
#define VFS_SEEK_END 2

struct vfs_file
{
    struct vfs_volume * volume;
    uint32_t generation;       // The volume's when the file was opened
    uint8_t flags;             // VFS_FILE_
    uint8_t attributes;        // VFS_ATTRIBUTE_
    uint64_t position;         // The next byte that is read
    uint32_t dir_position;     // The next entry of a directory
    struct vfs_node node;
};

// Opens the path (as the user typed it). CREATE, TRUNCATE and NEW open it
// for writing too. A directory can only be opened for reading, and gives
// VFS_FILE_DIRECTORY. Writing needs a writable volume (VFS_ERROR_READ_ONLY
// otherwise, whether the file is there or not) and a file without the
// read-only attribute (VFS_ERROR_ACCESS_DENIED). Prints nothing: a missing
// file is VFS_ERROR_NOT_FOUND.
uint8_t vfs_file_open(struct vfs_file * file, const char * path, uint8_t flags);

// Reads up to size bytes from the position, which moves on; *done is 0 at
// the end of the file
uint8_t vfs_file_read(struct vfs_file * file, void * buffer, uint32_t size, uint32_t * done);

// Adds size bytes at the end of the file. If it fails, *done is the number
// of bytes that were added before the error.
uint8_t vfs_file_write(struct vfs_file * file, const void * buffer, uint32_t size, uint32_t * done);

// Moves the read position: from the start, from the position or from the
// end. A position before the start, or another whence, is
// VFS_ERROR_BAD_POSITION (and the position stays); one after the end is
// the end.
uint8_t vfs_file_seek(struct vfs_file * file, int64_t offset, uint8_t whence, uint64_t * position);

// The next entry of a directory that is open, or VFS_END
uint8_t vfs_file_next_entry(struct vfs_file * file, struct vfs_dir_entry * entry);

// Whether the open file is the entry of the volume (for the in-use check)
uint8_t vfs_file_same(const struct vfs_file * file, const struct vfs_volume * volume,
                      const struct vfs_dir_entry * entry);

// Whether two open files are the same file or directory
uint8_t vfs_file_same_file(const struct vfs_file * file, const struct vfs_file * other);

#endif
