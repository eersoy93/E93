/* DESCRIPTION: E93 Volumes and Virtual File System Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VFS_H
#define VFS_H

#include <stdint.h>

#include "fs_state.h"
#include "partition.h"
#include "path.h"

// The volume table and the common interface of the file systems.
//
// Drive letters: A: and B: belong to floppy drives (block devices that ask
// for them), whether they are there or not. The volumes of the hard disks
// and CompactFlash cards get C:, D:, ... in this fixed order: the devices in
// the order they were registered (IDE devices by their slot, channel * 2 +
// drive), and on each device its partitions in the order of the partition
// table (MBR primary partitions 1-4, then the logical drives in the order of
// their chain; GPT entries in the order of the entry array; the Xbox
// partitions X, Y, Z, C, E, F; the Xbox 360 partitions SysExt, SysExt2,
// compatibility and Data; or the whole disk). Only volumes with a file
// system that E93 knows get a letter. The CD-ROM drive gets the letter after
// them, but at least D:, so that C: is always a hard disk letter. Z: is
// kept for the RAM disk (vfs_add_ram_disk()), so the others end at Y:. The
// letters are given once, at startup.
//
// Paths: "X:" chooses a drive, then a path with '\' or '/' between its
// names; it starts at the root directory of the drive if it starts with a
// separator, or else at the current directory of the drive. Each drive has
// its own current directory.

// Result codes
#define VFS_OK                    0
#define VFS_END                   1    // No more directory entries
#define VFS_ERROR_NOT_FOUND       2
#define VFS_ERROR_NOT_DIRECTORY   3
#define VFS_ERROR_IS_DIRECTORY    4
#define VFS_ERROR_NOT_EMPTY       5
#define VFS_ERROR_EXISTS          6
#define VFS_ERROR_INVALID_NAME    7
#define VFS_ERROR_READ_ONLY       8    // The file system, the volume or the device cannot be written
#define VFS_ERROR_DISK_FULL       9
#define VFS_ERROR_ROOT_FULL       10   // The fixed root directory of FAT12/16 has no free entry
#define VFS_ERROR_DIRECTORY_FULL  11   // A directory has reached its largest size
#define VFS_ERROR_IO              12   // The device reported an error
#define VFS_ERROR_NO_MEDIUM       13
#define VFS_ERROR_MEDIA_CHANGED   14
#define VFS_ERROR_CORRUPT         15   // A damaged structure of the file system was found
#define VFS_ERROR_UNSUPPORTED     16
#define VFS_ERROR_INVALID_DRIVE   17
#define VFS_ERROR_NO_FILE_SYSTEM  18   // No file system that E93 knows
#define VFS_ERROR_PATH_TOO_LONG   19
#define VFS_ERROR_IS_ROOT         20   // The root directory cannot be removed
#define VFS_ERROR_IS_CURRENT      21   // The current directory of a drive cannot be removed
#define VFS_ERROR_NO_DRIVE        22   // No current drive
#define VFS_ERROR_ACCESS_DENIED   23   // A read-only file cannot be deleted or overwritten
#define VFS_ERROR_INTO_ITSELF     24   // A directory cannot be moved into itself
#define VFS_ERROR_TOO_LARGE       25   // Larger than the file system allows (4 GB - 1 for FAT and FATX)
#define VFS_ERROR_SAME_FILE       26   // A file cannot be copied onto itself
#define VFS_ERROR_OTHER_DRIVE     27   // A rename cannot move an entry to another drive
#define VFS_ERROR_IN_USE          28   // A program has the file or the directory open (vfs_set_in_use_check())
#define VFS_ERROR_BAD_POSITION    29   // A file position before the start of the file

// The file systems
#define VFS_FS_NONE      0
#define VFS_FS_FAT12     1
#define VFS_FS_FAT16     2
#define VFS_FS_FAT32     3
#define VFS_FS_EXFAT     4
#define VFS_FS_FATX16    5
#define VFS_FS_FATX32    6
#define VFS_FS_ISO9660   7
#define VFS_FS_XTAF      8    // The FATX of the Xbox 360
#define VFS_FS_NTFS      9    // Recognized, not supported
#define VFS_FS_UDF       10

// The drive letter of the RAM disk
#define VFS_RAM_DISK_LETTER 'Z'

// The states of a volume
#define VFS_STATE_NOT_MOUNTED    0   // Not tried yet (removable media are mounted when they are used)
#define VFS_STATE_MOUNTED        1
#define VFS_STATE_NO_MEDIUM      2
#define VFS_STATE_NO_FILE_SYSTEM 3   // Unformatted, or a file system that E93 does not know
#define VFS_STATE_UNSUPPORTED    4   // A known file system that E93 cannot read
#define VFS_STATE_ERROR          5   // The volume could not be read, or is damaged

// Why a volume is read-only (bits)
#define VFS_READ_ONLY_DEVICE      0x01   // The device or its medium is read-only
#define VFS_READ_ONLY_FILE_SYSTEM 0x02   // E93 does not write this file system (ISO 9660, UDF)
#define VFS_READ_ONLY_DIRTY       0x04   // Marked as not cleanly unmounted, or with I/O errors
#define VFS_READ_ONLY_DAMAGED     0x08   // Damage was found
#define VFS_READ_ONLY_FEATURE     0x10   // A feature that E93 cannot write (TexFAT, an up-case table it cannot keep, ...)

// FAT directory entry attributes, which exFAT and FATX use too
#define VFS_ATTRIBUTE_READ_ONLY   0x01
#define VFS_ATTRIBUTE_HIDDEN      0x02
#define VFS_ATTRIBUTE_SYSTEM      0x04
#define VFS_ATTRIBUTE_VOLUME_ID   0x08
#define VFS_ATTRIBUTE_DIRECTORY   0x10
#define VFS_ATTRIBUTE_ARCHIVE     0x20

// A long name of 255 UTF-16 units takes at most 765 bytes of UTF-8
#define VFS_NAME_SIZE        768
#define VFS_SHORT_NAME_SIZE  40
#define VFS_LABEL_SIZE       48
#define VFS_MAX_VOLUMES      24

// The node flags
#define VFS_NODE_ROOT         0x01   // The root directory
#define VFS_NODE_FIXED_ROOT   0x02   // FAT12/16: the root directory is not in clusters
#define VFS_NODE_CONTIGUOUS   0x04   // exFAT NoFatChain: the clusters follow each other
#define VFS_NODE_MULTI_EXTENT 0x08   // ISO 9660: a file in several extents, which E93 cannot read

// A date and time; year 0 means none
struct vfs_time
{
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
};

// A file or a directory: where its data is, and where its directory entry is
struct vfs_node
{
    uint8_t is_directory;
    uint8_t flags;             // VFS_NODE_
    uint32_t first;            // First cluster (FAT family), extent (ISO 9660) or file entry block (UDF)
    uint16_t partition;        // UDF: the partition of the file entry block
    uint64_t size;             // Bytes (0 for FAT and FATX directories)
    uint64_t valid_size;       // exFAT: the bytes written; size for the others
    // The directory that has the entry of the node
    uint32_t parent_first;
    uint8_t parent_flags;
    uint64_t parent_size;
    uint32_t entry_position;   // Byte offset of the node's first entry in that directory
    uint8_t entry_count;       // Entries of the node (LFN entries and the short entry, an exFAT entry set)
    // Where reading has got to in the cluster chain, to go on from there
    uint32_t cursor_index;
    uint32_t cursor_cluster;   // 0: none
    // A cluster of the chain to find a loop with (Brent's method): if the
    // chain comes back to it, it loops
    uint32_t loop_mark;
    uint32_t loop_power;
    uint32_t loop_steps;
};

// For the drivers: follows one more cluster of a chain with the cursor of
// the node, and returns 1 if next shows that the chain loops
uint8_t vfs_chain_loops(struct vfs_node * node, uint32_t next);

struct vfs_dir_entry
{
    char name[VFS_NAME_SIZE];              // UTF-8: the long name, or the short name
    char short_name[VFS_SHORT_NAME_SIZE];  // FAT: the 8.3 name, "README.TXT"; "" for the others
    uint8_t attributes;                    // VFS_ATTRIBUTE_
    uint8_t is_link;                       // A symbolic link of Rock Ridge or UDF
    struct vfs_time modified;
    struct vfs_node node;
};

struct vfs_volume;

// The functions of a file system driver
struct vfs_operations
{
    uint8_t (* root)(struct vfs_volume * volume, struct vfs_node * root);

    // Returns the next entry of the directory from *position (0 for the
    // first), without "." and "..", or VFS_END
    uint8_t (* read_directory)(struct vfs_volume * volume, struct vfs_node * directory, uint32_t * position,
                               struct vfs_dir_entry * entry);

    // Finds the entry of the name (length bytes of UTF-8) in the directory,
    // without regard to case as the file system compares names
    uint8_t (* lookup)(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                       uint32_t length, struct vfs_dir_entry * entry);

    // Reads up to size bytes of the file from offset; *done is the number read
    uint8_t (* read)(struct vfs_volume * volume, struct vfs_node * file, uint64_t offset, void * buffer,
                     uint32_t size, uint32_t * done);

    // NULL for read-only file systems
    uint8_t (* make_directory)(struct vfs_volume * volume, struct vfs_node * parent, const char * name,
                               uint32_t length);
    uint8_t (* remove_directory)(struct vfs_volume * volume, struct vfs_node * parent,
                                 struct vfs_dir_entry * entry);

    // Writing files; NULL for read-only file systems. The parent of an
    // entry is the directory that has it. The volume's free space,
    // allocation structures and dirty marks are right again when each of
    // these returns, whether it succeeded or not.
    //
    // Makes an empty file with the time of vfs_now(), and fills entry with it
    uint8_t (* create_file)(struct vfs_volume * volume, struct vfs_node * parent, const char * name,
                            uint32_t length, struct vfs_dir_entry * entry);
    // Adds size bytes at the end of the file (file->size), and writes its
    // new size, first cluster and the time of vfs_now() into its entry. If
    // it fails, the file keeps the bytes that were written before the error.
    uint8_t (* write)(struct vfs_volume * volume, struct vfs_node * file, const void * buffer, uint32_t size);
    // Removes a file and frees its clusters
    uint8_t (* remove_file)(struct vfs_volume * volume, struct vfs_node * parent, struct vfs_dir_entry * entry);
    // Gives the entry (a file or a directory) a new name in new_parent, which
    // is the same pointer as parent when it is the same directory. The new
    // name must not be another entry's; the caller checks that, and that a
    // directory is not moved into itself.
    uint8_t (* rename)(struct vfs_volume * volume, struct vfs_node * parent, struct vfs_dir_entry * entry,
                       struct vfs_node * new_parent, const char * name, uint32_t length);

    // The size of the data area and the free bytes in it
    uint8_t (* space)(struct vfs_volume * volume, uint64_t * total, uint64_t * free);
};

struct vfs_volume
{
    uint8_t used;
    char letter;                    // 0: no drive letter
    uint8_t device;                 // The block device
    struct partition partition;     // Where the volume is on the device
    uint8_t fs_type;                // VFS_FS_
    uint8_t state;                  // VFS_STATE_
    uint8_t read_only;              // VFS_READ_ONLY_ bits
    uint8_t last_error;             // The result of the last mount
    uint32_t generation;            // The media generation of the device when it was mounted
    char label[VFS_LABEL_SIZE];     // UTF-8, "" without one
    const struct vfs_operations * operations;
    char current[PATH_SIZE];        // The current directory: "/" or "/DOCS/NEW", names as on the disk
    uint32_t current_first;         // Its first cluster (for RMDIR)
    union
    {
        struct fat_state fat;
        struct exfat_state exfat;
        struct fatx_state fatx;
    } fs;
};

// Gives the date and time for new directories and files and for written
// files; without one (or if it gives year 0), 2026-01-01 00:00:00 is used
typedef void (* vfs_clock_function)(struct vfs_time * now);
void vfs_set_clock(vfs_clock_function function);
void vfs_now(struct vfs_time * now);

// Empties the volume table (for the host tests)
void vfs_reset(void);

// Makes the volumes of all block devices, as described above, except the
// CD-ROM drive, which fs/iso9660_vfs.c adds with vfs_add_volume()
void vfs_init(void);

// Makes the volume of the RAM disk, a block device without partitions,
// and gives it Z: if E93 knows its file system
void vfs_add_ram_disk(uint8_t number);

// Adds a volume that is already mounted, with the next drive letter.
// Returns it, or NULL if the table is full.
struct vfs_volume * vfs_add_volume(uint8_t device, uint8_t fs_type, const struct vfs_operations * operations,
                                   uint8_t read_only, const char * label);

uint32_t vfs_volume_count(void);
struct vfs_volume * vfs_volume_at(uint32_t index);

// Returns the volume of the drive letter (in any case), or NULL
struct vfs_volume * vfs_find_drive(char letter);

// The current drive: the CD-ROM drive at startup, or C: without one
struct vfs_volume * vfs_current_drive(void);
uint8_t vfs_set_current_drive(char letter);

// Makes sure that the volume can be used: mounts a removable medium that
// is new, and returns VFS_OK, VFS_ERROR_NO_MEDIUM, VFS_ERROR_NO_FILE_SYSTEM, ...
uint8_t vfs_check_volume(struct vfs_volume * volume);

// Splits a path that the user typed into its volume and its absolute path
// on the volume ("/" or "/DOCS/NEW", with '/' and without "." and "..")
uint8_t vfs_resolve(const char * input, struct vfs_volume ** volume, char * path, uint32_t path_size);

// Finds the entry of the absolute path of the volume. For "/" the entry is
// the root directory with an empty name. With actual_path, also writes the
// path with the names as they are on the disk.
uint8_t vfs_walk(struct vfs_volume * volume, const char * path, struct vfs_dir_entry * entry,
                 char * actual_path, uint32_t actual_size);

// What the commands do, with paths as the user typed them. vfs_open()
// gives the entry of a path (for DIR and TYPE) and its volume.
uint8_t vfs_open(const char * input, struct vfs_volume ** volume, struct vfs_dir_entry * entry,
                 char * actual_path, uint32_t actual_size);
uint8_t vfs_change_directory(const char * input);
uint8_t vfs_make_directory(const char * input);
uint8_t vfs_remove_directory(const char * input);

// Finds the directory of the last name of a path and copies that name
// (in the case typed) to name: for "C:\DOCS\NEW.TXT" the directory
// C:\DOCS and "NEW.TXT". With actual_path, also writes the path of the
// directory with the names as they are on the disk. The name is empty for
// a root directory.
uint8_t vfs_open_parent(const char * input, struct vfs_volume ** volume, struct vfs_dir_entry * parent,
                        char * name, uint32_t name_size, char * actual_path, uint32_t actual_size);

// Finds a name in a directory, as vfs_walk() does for each name of a path
uint8_t vfs_lookup(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                   struct vfs_dir_entry * entry);

// The directory that has the entry, from what the entry knows of it
void vfs_parent_node(const struct vfs_dir_entry * entry, struct vfs_node * parent);

// Whether two entries are the same entry of the same volume
uint8_t vfs_same_entry(const struct vfs_volume * volume_1, const struct vfs_dir_entry * entry_1,
                       const struct vfs_volume * volume_2, const struct vfs_dir_entry * entry_2);

// Tells whether a program has the entry of the volume open (the file
// handles of kernel/file_handle.c). vfs_delete_file(), vfs_rename() and
// vfs_remove_directory() refuse such an entry with VFS_ERROR_IN_USE, so a
// file is not deleted, moved or overwritten (COPY deletes the old file
// first) while it is open. Without a function nothing is in use.
typedef uint8_t (* vfs_in_use_function)(const struct vfs_volume * volume, const struct vfs_dir_entry * entry);
void vfs_set_in_use_check(vfs_in_use_function function);

// VFS_OK if files can be written on the volume, or else VFS_ERROR_READ_ONLY
uint8_t vfs_check_writable(struct vfs_volume * volume);

// Writing files: vfs_create_file() makes an empty file in the directory
// (VFS_ERROR_EXISTS if the name is taken) and fills entry with it, and
// vfs_write_file() adds bytes at its end. A file that could not be written
// whole is to be deleted with vfs_delete_file().
uint8_t vfs_create_file(struct vfs_volume * volume, struct vfs_node * directory, const char * name,
                        struct vfs_dir_entry * entry);
uint8_t vfs_write_file(struct vfs_volume * volume, struct vfs_dir_entry * file, const void * buffer, uint32_t size);

// Deletes a file: VFS_ERROR_IS_DIRECTORY for a directory,
// VFS_ERROR_ACCESS_DENIED if it has the read-only attribute, and
// VFS_ERROR_IN_USE if a program has it open
uint8_t vfs_delete_file(struct vfs_volume * volume, struct vfs_dir_entry * file);

// Copies the source file, which may be on another volume, to a new file of
// the name in the directory, through the buffer. A copy that fails is
// deleted again.
uint8_t vfs_copy_file(struct vfs_volume * from, struct vfs_dir_entry * source, struct vfs_volume * to,
                      struct vfs_node * directory, const char * name, void * buffer, uint32_t buffer_size);

// Renames or moves a file or a directory to the path destination on the
// same volume, whose directory must exist and whose name must not be
// another entry's (a name that differs only in case is the same entry).
// A drive's current directory that is moved keeps being its current
// directory, at its new path.
uint8_t vfs_rename(const char * source, const char * destination);

// Writes the current directory of the volume as the user sees it: "C:\",
// "C:\DOCS\NEW"
void vfs_format_path(const struct vfs_volume * volume, const char * path, char * text, uint32_t size);

uint8_t vfs_space(struct vfs_volume * volume, uint64_t * total, uint64_t * free);

// The volume of the last vfs_ call that failed, or NULL (for messages)
struct vfs_volume * vfs_error_volume(void);

const char * vfs_error_string(uint8_t result);
const char * vfs_fs_name(uint8_t fs_type);

// For the file system drivers: map a block device result to a VFS result,
// and read or write a sector of a volume through the block cache
uint8_t vfs_block_result(uint8_t result);
uint8_t vfs_read_sector(struct vfs_volume * volume, uint32_t sector, void * buffer);
uint8_t vfs_write_sector(struct vfs_volume * volume, uint32_t sector, const void * buffer);
uint8_t vfs_read_sectors(struct vfs_volume * volume, uint32_t sector, uint32_t count, void * buffer);
uint8_t vfs_write_sectors(struct vfs_volume * volume, uint32_t sector, uint32_t count, const void * buffer);

// The file system drivers (fs/fat.c, fs/exfat.c, fs/fatx.c for FATX and XTAF). Each checks
// whether the volume has its file system: VFS_ERROR_NO_FILE_SYSTEM if not,
// VFS_OK when it is mounted (perhaps read-only), or another error.
uint8_t fat_mount(struct vfs_volume * volume, const uint8_t * boot_sector);
uint8_t exfat_mount(struct vfs_volume * volume, const uint8_t * boot_sector);
uint8_t fatx_mount(struct vfs_volume * volume, const uint8_t * boot_sector);

#endif
