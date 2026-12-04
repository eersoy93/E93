/* DESCRIPTION: E93 Block Device Layer Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef BLOCK_H
#define BLOCK_H

#include <stdint.h>

// The block device layer is the common interface of the devices that are
// read and written in sectors: IDE (ATA) disks, CompactFlash cards, the
// CD-ROM drive, floppy drives and the RAM disk. A driver fills a struct
// block_device and registers it; the partition code and the file systems
// then use only the functions below, never the driver.
//
// The layer has a small cache of 512-byte sectors, which is write-through:
// a write goes to the device before block_write_sector() returns, so the
// cache never holds data that the device does not have. Only devices with
// 512-byte sectors use the cache.
//
// How a driver registers a device (a floppy drive, for example):
//
//   static const struct block_operations floppy_operations = {
//       .read = floppy_block_read,
//       .write = floppy_block_write,
//       .check_medium = floppy_block_check_medium,
//   };
//
//   struct block_device device = { 0 };
//   device.kind = BLOCK_KIND_FLOPPY;
//   device.flags = BLOCK_FLAG_REMOVABLE | BLOCK_FLAG_NO_PARTITIONS;
//   device.letter = 'A';                 // A: or B:
//   device.sector_size = 512;
//   device.sector_count = 2880;          // 0 while it is not known
//   device.max_transfer = 18;            // Sectors per read or write call
//   device.driver_index = 0;             // The driver's own drive number
//   device.operations = &floppy_operations;
//   strcat(device.name, "Floppy A:");
//   block_register(&device);
//
// before vfs_init() runs. The driver's functions return BLOCK_OK or a
// BLOCK_ERROR_ code and never print: the shell prints the errors.
//
// Removable media: check_medium() is called before each command that uses
// the drive. It returns BLOCK_ERROR_NO_MEDIUM when the drive is empty,
// BLOCK_ERROR_MEDIA_CHANGED when the medium was changed since the last call
// (after updating sector_count and the read-only flag for the new one), or
// BLOCK_OK. A read or a write may also return BLOCK_ERROR_MEDIA_CHANGED or
// BLOCK_ERROR_NO_MEDIUM. In every case the layer drops the cached sectors
// of the device and increases its media_generation, and the volume code
// mounts the new medium again before its next use.

// Result codes
#define BLOCK_OK                   0
#define BLOCK_ERROR_NO_DEVICE      1   // No such device
#define BLOCK_ERROR_NO_MEDIUM      2   // The drive has no medium
#define BLOCK_ERROR_MEDIA_CHANGED  3   // The medium was changed: read again
#define BLOCK_ERROR_RANGE          4   // The sectors are not on the device
#define BLOCK_ERROR_IO             5   // The device reported an error
#define BLOCK_ERROR_READ_ONLY      6   // Write-protected medium or read-only device
#define BLOCK_ERROR_TIMEOUT        7   // The device did not answer
#define BLOCK_ERROR_UNSUPPORTED    8   // A sector size or request the device cannot do

// The kinds of devices
#define BLOCK_KIND_DISK            0   // Hard disk (ATA)
#define BLOCK_KIND_COMPACT_FLASH   1   // CompactFlash card on an IDE channel
#define BLOCK_KIND_CDROM           2   // CD-ROM drive (ATAPI)
#define BLOCK_KIND_FLOPPY          3   // Floppy drive
#define BLOCK_KIND_MEMORY          4   // A disk image in memory or in a file (host tests)
#define BLOCK_KIND_RAM             5   // The RAM disk (ramdisk.h)

// The flags of a device
#define BLOCK_FLAG_READ_ONLY       0x01   // It cannot be written
#define BLOCK_FLAG_REMOVABLE       0x02   // Its medium can be changed
#define BLOCK_FLAG_NO_PARTITIONS   0x04   // Never has a partition table (floppy disks)

// The size of the sectors of the cache, and of the sectors that the
// partition code and the file systems read
#define BLOCK_SECTOR_SIZE          512

#define BLOCK_MAX_DEVICES          8
#define BLOCK_NAME_SIZE            32
#define BLOCK_NO_DEVICE            0xFF

// Sectors in the cache: 16 KB
#define BLOCK_CACHE_SECTORS        32

struct block_device;

struct block_operations
{
    // Read or write count sectors (1 to max_transfer) from lba; the block
    // layer has already checked that they are on the device
    uint8_t (* read)(struct block_device * device, uint64_t lba, uint32_t count, void * buffer);
    uint8_t (* write)(struct block_device * device, uint64_t lba, uint32_t count, const void * buffer);

    // NULL for fixed media; see above
    uint8_t (* check_medium)(struct block_device * device);
};

struct block_device
{
    uint8_t used;              // Set by block_register()
    uint8_t kind;              // BLOCK_KIND_
    uint8_t flags;             // BLOCK_FLAG_
    char letter;               // 'A' or 'B' for floppy drives, 0 for the others
    uint32_t sector_size;      // Bytes per sector
    uint64_t sector_count;     // Sectors on the medium
    uint32_t max_transfer;     // Most sectors in one call of read or write
    uint32_t media_generation; // Increased at each media change, by the block layer
    uint32_t driver_index;     // For the driver: its own device number
    char name[BLOCK_NAME_SIZE];  // For messages: "IDE 0", "Floppy A:"
    const struct block_operations * operations;
};

// Adds a device and returns its number, or BLOCK_NO_DEVICE if the table
// is full. The structure is copied.
uint8_t block_register(const struct block_device * device);

// Removes all devices and empties the cache (for the host tests)
void block_reset(void);

uint8_t block_device_count(void);

// Returns the device, or NULL
struct block_device * block_get(uint8_t number);

// Reads or writes count sectors of the device, of any number, in calls of
// at most max_transfer sectors. These do not use the cache, but a write
// updates the cached copies of its sectors.
uint8_t block_read(uint8_t number, uint64_t lba, uint32_t count, void * buffer);
uint8_t block_write(uint8_t number, uint64_t lba, uint32_t count, const void * buffer);

// Read or write one 512-byte sector through the cache. Only for devices
// with 512-byte sectors (BLOCK_ERROR_UNSUPPORTED otherwise).
uint8_t block_read_sector(uint8_t number, uint64_t lba, void * buffer);
uint8_t block_write_sector(uint8_t number, uint64_t lba, const void * buffer);

// Asks a removable device about its medium (see above). Returns BLOCK_OK
// for fixed media.
uint8_t block_check_medium(uint8_t number);

// Drops the cached sectors of the device and increases its
// media_generation. Drivers may call it when they notice a media change.
void block_media_changed(uint8_t number);

// Drops the whole cache (for the host tests, which change images behind it)
void block_cache_flush(void);

// Returns a short English description of a result code
const char * block_error_string(uint8_t result);

#endif
