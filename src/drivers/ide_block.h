/* DESCRIPTION: E93 IDE Block Devices Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef IDE_BLOCK_H
#define IDE_BLOCK_H

// Registers the ATA devices that ide_init() found (hard disks and
// CompactFlash cards, IDE and EIDE) as block devices (drivers/block.h), in
// the order of their slots, named "IDE 0" to "IDE 3". Each is read and
// written with 28-bit or 48-bit LBA (CHS for old disks without LBA) in PIO
// mode, at most 255 sectors per command. Only devices with 512-byte
// logical sectors can be used; others are registered but give
// BLOCK_ERROR_UNSUPPORTED. The CD-ROM drive is registered by
// fs/iso9660_vfs.c.
void ide_block_register(void);

#endif
