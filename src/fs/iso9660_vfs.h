/* DESCRIPTION: E93 ISO 9660 File System Operations Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ISO9660_VFS_H
#define ISO9660_VFS_H

#include "vfs.h"

// The mounted ISO 9660 volume (fs/iso9660.h) behind the common file system
// interface; fs/cd_volume.c adds it to the volume table
extern const struct vfs_operations iso9660_vfs_operations;

#endif
