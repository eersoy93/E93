/* DESCRIPTION: E93 UDF File System Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef UDF_H
#define UDF_H

#include <stdint.h>

#include "vfs.h"

// The Universal Disk Format of OSTA (ECMA-167), read from CD-ROM, DVD and
// Blu-ray discs with 2048-byte blocks. Revisions 1.02 to 2.60 are read:
// physical, virtual (VAT), sparable and metadata partitions, File Entries
// and Extended File Entries, and symbolic links. Nothing is written.

// Mounts the UDF volume of a CD-ROM drive. Returns VFS_OK,
// VFS_ERROR_NO_FILE_SYSTEM if the disc has no UDF, or another VFS_ERROR_.
uint8_t udf_mount(uint8_t drive);
void udf_unmount(void);
uint8_t udf_is_mounted(void);
uint8_t udf_get_drive(void);

// The size of the volume in 2048-byte blocks, the revision as the volume
// gives it (0x0102, 0x0201, ...) and the volume identifier
uint32_t udf_get_blocks(void);
uint16_t udf_get_revision(void);
void udf_get_label(char * label, uint32_t size);

// The mounted volume behind the common file system interface
extern const struct vfs_operations udf_vfs_operations;

#endif
