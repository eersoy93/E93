/* DESCRIPTION: E93 CD-ROM Volume Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CD_VOLUME_H
#define CD_VOLUME_H

#include <stdint.h>

// Looks for a disc with a UDF or ISO 9660 file system on the CD-ROM drives,
// and mounts the first one. A disc with both is used as UDF; its ISO 9660
// file system is mounted too, for the PCI ID database. Returns an ISO9660_*
// result code.
uint8_t cd_mount(void);

// Registers the mounted CD-ROM drive as a block device and adds its volume
// to the volume table, with the next drive letter. Call after vfs_init().
// Returns the letter, or 0 if no disc is mounted.
char cd_volume_add(void);

#endif
