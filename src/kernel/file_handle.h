/* DESCRIPTION: E93 File Handles Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FILE_HANDLE_H
#define FILE_HANDLE_H

#include <stdint.h>

#include "../fs/vfs.h"
#include "../user/syscalls.h"

// The file system calls of the programs in user mode (E93_SYS_FILE_ of
// user/syscalls.h), after kernel/syscall.c has checked their addresses
// and copied their paths: the open files (fs/vfs_file.h) in one table of
// the kernel, each with the PID of the process that owns it. A handle is
// its index + 1. The results are those of the system calls: a number, or
// E93_FILE_ERROR(...). Nothing here touches the hardware but through the
// file systems, so the host tests (tests/fs_tool.c) run it too.

// The open files of all processes together
#define FILE_HANDLE_MAX 32

uint32_t file_handle_open(uint32_t owner, const char * path, uint32_t flags);
uint32_t file_handle_read(uint32_t owner, uint32_t handle, void * buffer, uint32_t size);
uint32_t file_handle_write(uint32_t owner, uint32_t handle, const void * buffer, uint32_t size);
uint32_t file_handle_close(uint32_t owner, uint32_t handle);
uint32_t file_handle_seek(uint32_t owner, uint32_t handle, int32_t offset, uint32_t whence);
uint32_t file_handle_read_dir(uint32_t owner, uint32_t handle, struct e93_dir_entry * entry);

// The calls with paths only
uint32_t file_handle_stat(const char * path, struct e93_dir_entry * entry);
uint32_t file_handle_delete(const char * path);
uint32_t file_handle_make_directory(const char * path);
uint32_t file_handle_remove_directory(const char * path);
uint32_t file_handle_rename(const char * source, const char * destination);

// Closes all files of the process; when it ends (kernel/process.c)
void file_handle_close_all(uint32_t owner);

// Whether a process has the entry of the volume open (the check of
// vfs_set_in_use_check(), which the first open sets)
uint8_t file_handle_in_use(const struct vfs_volume * volume, const struct vfs_dir_entry * entry);

// The number of handles that the process has open
uint32_t file_handle_count(uint32_t owner);

#endif
