/* DESCRIPTION: E93 Standard C Library Error Numbers Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <errno.h>
#include <string.h>

#include "clib.h"

int errno = 0;

// The errno values of the E93_FILE_ERROR_ results
static const struct
{
    uint32_t result;
    int number;
} file_errors[] =
{
    { E93_FILE_ERROR_NOT_FOUND, ENOENT },
    { E93_FILE_ERROR_NOT_DIRECTORY, ENOTDIR },
    { E93_FILE_ERROR_IS_DIRECTORY, EISDIR },
    { E93_FILE_ERROR_NOT_EMPTY, ENOTEMPTY },
    { E93_FILE_ERROR_EXISTS, EEXIST },
    { E93_FILE_ERROR_INVALID_NAME, EINVAL },
    { E93_FILE_ERROR_READ_ONLY, EROFS },
    { E93_FILE_ERROR_DISK_FULL, ENOSPC },
    { E93_FILE_ERROR_ROOT_FULL, ENOSPC },
    { E93_FILE_ERROR_DIRECTORY_FULL, ENOSPC },
    { E93_FILE_ERROR_IO, EIO },
    { E93_FILE_ERROR_NO_MEDIUM, ENOMEDIUM },
    { E93_FILE_ERROR_MEDIA_CHANGED, EIO },
    { E93_FILE_ERROR_CORRUPT, EIO },
    { E93_FILE_ERROR_UNSUPPORTED, ENOTSUP },
    { E93_FILE_ERROR_INVALID_DRIVE, ENODEV },
    { E93_FILE_ERROR_NO_FILE_SYSTEM, EMEDIUMTYPE },
    { E93_FILE_ERROR_PATH_TOO_LONG, ENAMETOOLONG },
    { E93_FILE_ERROR_IS_ROOT, EBUSY },
    { E93_FILE_ERROR_IS_CURRENT, EBUSY },
    { E93_FILE_ERROR_NO_DRIVE, ENODEV },
    { E93_FILE_ERROR_ACCESS_DENIED, EACCES },
    { E93_FILE_ERROR_INTO_ITSELF, EINVAL },
    { E93_FILE_ERROR_TOO_LARGE, EFBIG },
    { E93_FILE_ERROR_SAME_FILE, EINVAL },
    { E93_FILE_ERROR_OTHER_DRIVE, EXDEV },
    { E93_FILE_ERROR_IN_USE, EBUSY },
    { E93_FILE_ERROR_BAD_POSITION, EINVAL },
    { E93_FILE_ERROR_BAD_HANDLE, EBADF },
    { E93_FILE_ERROR_TOO_MANY_OPEN, EMFILE },
    { E93_FILE_ERROR_WRONG_MODE, EBADF },
    { E93_FILE_ERROR_BUSY, EBUSY },
    { E93_SYS_ERROR, EFAULT },
};

int clib_errno_of(uint32_t result)
{
    if (!e93_is_error(result))
    {
        return 0;
    }

    for (size_t i = 0; i < sizeof(file_errors) / sizeof(file_errors[0]); i++)
    {
        if (file_errors[i].result == result)
        {
            return file_errors[i].number;
        }
    }

    return EIO;
}

int clib_file_result(uint32_t result)
{
    int number = clib_errno_of(result);

    if (number == 0)
    {
        return 0;
    }

    errno = number;
    return 1;
}

static const struct
{
    int number;
    const char * text;
} messages[] =
{
    { 0, "No error" },
    { EPERM, "Operation not permitted" },
    { ENOENT, "No such file or directory" },
    { EINTR, "Interrupted" },
    { EIO, "Input/output error" },
    { E2BIG, "Argument list too long" },
    { EBADF, "Bad file handle" },
    { EAGAIN, "Try again" },
    { ENOMEM, "Not enough memory" },
    { EACCES, "Access denied" },
    { EFAULT, "Bad address" },
    { EBUSY, "In use" },
    { EEXIST, "File exists" },
    { EXDEV, "Not on the same drive" },
    { ENODEV, "No such drive" },
    { ENOTDIR, "Not a directory" },
    { EISDIR, "Is a directory" },
    { EINVAL, "Invalid argument" },
    { ENFILE, "Too many open files in the system" },
    { EMFILE, "Too many open files" },
    { EFBIG, "File too large" },
    { ENOSPC, "No space left on the drive" },
    { ESPIPE, "Cannot seek" },
    { EROFS, "Read-only drive" },
    { EDOM, "Argument out of domain" },
    { ERANGE, "Result out of range" },
    { ENAMETOOLONG, "Path too long" },
    { ENOSYS, "Not implemented" },
    { ENOTEMPTY, "Directory not empty" },
    { EILSEQ, "Invalid character" },
    { ENOTSUP, "Not supported" },
    { ENOMEDIUM, "No medium" },
    { EMEDIUMTYPE, "No file system" },
};

char * strerror(int number)
{
    for (size_t i = 0; i < sizeof(messages) / sizeof(messages[0]); i++)
    {
        if (messages[i].number == number)
        {
            return (char *) messages[i].text;
        }
    }

    return (char *) "Unknown error";
}
