/* DESCRIPTION: E93 User-Mode File Library Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "e93.h"

static uint32_t system_call(uint32_t number, uint32_t first, uint32_t second, uint32_t third)
{
    uint32_t result;

    asm volatile("int $0x80"
                 : "=a" (result)
                 : "a" (number), "b" (first), "c" (second), "d" (third)
                 : "memory");

    return result;
}

uint32_t e93_open(const char * path, uint32_t flags)
{
    return system_call(E93_SYS_FILE_OPEN, (uint32_t) path, flags, 0);
}

uint32_t e93_read(uint32_t handle, void * buffer, uint32_t size)
{
    return system_call(E93_SYS_FILE_READ, handle, (uint32_t) buffer, size);
}

uint32_t e93_file_write(uint32_t handle, const void * buffer, uint32_t size)
{
    return system_call(E93_SYS_FILE_WRITE, handle, (uint32_t) buffer, size);
}

uint32_t e93_close(uint32_t handle)
{
    return system_call(E93_SYS_FILE_CLOSE, handle, 0, 0);
}

uint32_t e93_seek(uint32_t handle, int32_t offset, uint32_t whence)
{
    return system_call(E93_SYS_FILE_SEEK, handle, (uint32_t) offset, whence);
}

uint32_t e93_read_dir(uint32_t handle, struct e93_dir_entry * entry)
{
    return system_call(E93_SYS_FILE_READ_DIR, handle, (uint32_t) entry, 0);
}

uint32_t e93_stat(const char * path, struct e93_dir_entry * entry)
{
    return system_call(E93_SYS_FILE_STAT, (uint32_t) path, (uint32_t) entry, 0);
}

uint32_t e93_delete(const char * path)
{
    return system_call(E93_SYS_FILE_DELETE, (uint32_t) path, 0, 0);
}

uint32_t e93_mkdir(const char * path)
{
    return system_call(E93_SYS_FILE_MKDIR, (uint32_t) path, 0, 0);
}

uint32_t e93_rmdir(const char * path)
{
    return system_call(E93_SYS_FILE_RMDIR, (uint32_t) path, 0, 0);
}

uint32_t e93_rename(const char * source, const char * destination)
{
    return system_call(E93_SYS_FILE_RENAME, (uint32_t) source, (uint32_t) destination, 0);
}
