/* DESCRIPTION: E93 CD-ROM Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CDROM_H
#define CDROM_H

#include <stdint.h>

// Size of one CD-ROM data sector (Mode 1), in bytes
#define CDROM_SECTOR_SIZE  2048

// Number of IDE device slots that may hold a CD-ROM drive
#define CDROM_DRIVE_SLOTS  4

// Returns 1 if the IDE device slot holds an ATAPI drive
uint8_t cdrom_is_present(uint8_t drive);

// Reads count sectors (at most 255) starting at lba into buffer.
// Returns 0 on success, or an IDE error code.
uint8_t cdrom_read_sectors(uint8_t drive, uint32_t lba, uint8_t count, void * buffer);

// Sets *last_block to the number of the last block of the disc (READ
// CAPACITY). Returns 0 on success, or an IDE error code.
uint8_t cdrom_get_last_block(uint8_t drive, uint32_t * last_block);

#endif
