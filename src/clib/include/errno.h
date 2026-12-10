/* DESCRIPTION: E93 Standard C Library Error Numbers Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CLIB_ERRNO_H
#define CLIB_ERRNO_H

// The last error of a library function; the file functions set it from
// the E93_FILE_ERROR_ results of the kernel (strerror() tells them)
extern int errno;

#define EPERM         1
#define ENOENT        2
#define EINTR         4
#define EIO           5
#define E2BIG         7
#define EBADF         9
#define EAGAIN       11
#define ENOMEM       12
#define EACCES       13
#define EFAULT       14
#define EBUSY        16
#define EEXIST       17
#define EXDEV        18
#define ENODEV       19
#define ENOTDIR      20
#define EISDIR       21
#define EINVAL       22
#define ENFILE       23
#define EMFILE       24
#define EFBIG        27
#define ENOSPC       28
#define ESPIPE       29
#define EROFS        30
#define EDOM         33
#define ERANGE       34
#define ENAMETOOLONG 36
#define ENOSYS       38
#define ENOTEMPTY    39
#define EILSEQ       84
#define ENOTSUP      95
#define ENOMEDIUM   123
#define EMEDIUMTYPE 124

#endif
