/* DESCRIPTION: E93 ISO 9660 Volume Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ISO9660_VFS_H
#define ISO9660_VFS_H

#include <stdint.h>

// Puts the mounted ISO 9660 volume (fs/iso9660.h) behind the common
// interface of the file systems (fs/vfs.h), read-only: registers its
// CD-ROM drive as a block device and adds the volume with the next drive
// letter. Call it after vfs_init(). Returns the letter, or 0 if no ISO
// 9660 volume is mounted.
char iso9660_vfs_add(void);

#endif
