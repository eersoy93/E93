/* DESCRIPTION: E93 Floppy Disk Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FLOPPY_DECODE_H
#define FLOPPY_DECODE_H

#include <stdint.h>

#include "../libc/boolean.h"

// The pure part of the floppy driver (floppy.c): the drive types and the
// disk formats, the geometry of a disk, how a request is split into
// commands, the status bytes of the controller and the values of its
// commands. It does not touch the hardware, so the host unit tests can
// check it.

// The data rates, as the bits 1-0 of the configuration control register
// (CCR, 3F7h) choose them
#define FLOPPY_RATE_500K  0
#define FLOPPY_RATE_300K  1
#define FLOPPY_RATE_250K  2
#define FLOPPY_RATE_1M    3
#define FLOPPY_NO_RATE    0xFF

#define FLOPPY_SECTOR_SIZE  512
#define FLOPPY_SIZE_CODE    2       // N of the commands: 128 << 2 = 512 bytes

// Where the sectors of a disk are. Cylinders are logical: on a 40-track
// disk in an 80-track drive (double_step) cylinder c is at step 2 * c.
struct floppy_geometry
{
    uint8_t cylinders;
    uint8_t heads;          // 1 or 2
    uint8_t sectors;        // Per track
    uint8_t rate;           // FLOPPY_RATE_
    uint8_t gap;            // The gap length (GPL) of READ DATA and WRITE DATA
    uint8_t double_step;
};

// The disk formats
#define FLOPPY_FORMAT_360K          0   // 5.25" double density in a 360 KB drive
#define FLOPPY_FORMAT_360K_IN_1200K 1   // The same disk in a 1.2 MB drive
#define FLOPPY_FORMAT_720K          2
#define FLOPPY_FORMAT_1200K         3
#define FLOPPY_FORMAT_1440K         4
#define FLOPPY_FORMAT_2880K         5
#define FLOPPY_FORMAT_COUNT         6

struct floppy_format
{
    const char * name;      // "1.44 MB"
    struct floppy_geometry geometry;
};

#define FLOPPY_MAX_FORMATS  3

// A drive type of CMOS register 10h, with the formats that it reads (in
// the order they are tried) and its timings
struct floppy_drive_type
{
    uint8_t cmos_type;
    const char * name;          // "1.44 MB 3.5\""
    boolean change_line;        // It has a disk change line (360 KB drives do not)
    uint8_t format_count;
    uint8_t formats[FLOPPY_MAX_FORMATS];    // FLOPPY_FORMAT_, the drive's own first
    uint16_t step_us;           // Step rate
    uint16_t head_load_us;
    uint32_t head_unload_us;
    uint16_t spin_up_ms;        // From motor on to reading or writing
};

// Returns the drive type of a CMOS nibble (1 to 6), or NULL for no drive
// or an unknown type
const struct floppy_drive_type * floppy_drive_type(uint8_t cmos_type);

const struct floppy_format * floppy_format(uint8_t format);

// 500, 300, 250 or 1000; 0 for a rate that does not exist
uint32_t floppy_rate_kbps(uint8_t rate);

// The sectors of a disk with the geometry
uint32_t floppy_geometry_sectors(const struct floppy_geometry * geometry);

// The data rates to try for a disk in the drive, each once, in the order
// of the drive's formats. 1 Mbps only if the controller can do it.
// Returns their count.
uint8_t floppy_drive_rates(const struct floppy_drive_type * type, boolean has_1m, uint8_t rates[FLOPPY_MAX_FORMATS]);

// The first format of the drive with the data rate, or NULL
const struct floppy_format * floppy_drive_format(const struct floppy_drive_type * type, uint8_t rate);

struct floppy_chs
{
    uint8_t cylinder;
    uint8_t head;
    uint8_t sector;         // From 1
};

void floppy_lba_to_chs(const struct floppy_geometry * geometry, uint32_t lba, struct floppy_chs * chs);

// The step of the head for a logical cylinder
uint8_t floppy_physical_cylinder(const struct floppy_geometry * geometry, uint8_t cylinder);

// The sectors of one READ DATA or WRITE DATA command: count sectors from
// lba, which is at start. multi_track: the command goes on from head 0
// to head 1 of the cylinder (the MT bit).
struct floppy_transfer
{
    uint32_t lba;
    uint32_t count;
    struct floppy_chs start;
    boolean multi_track;
};

// The unit of the driver's track buffer that has the sector: the whole
// cylinder when its sectors fit in buffer_sectors, or else the track
void floppy_unit(const struct floppy_geometry * geometry, uint32_t lba, uint32_t buffer_sectors,
                 struct floppy_transfer * unit);

// The first command of a request for count sectors from lba: as many of
// them as are in the same unit
void floppy_chunk(const struct floppy_geometry * geometry, uint32_t lba, uint32_t count, uint32_t buffer_sectors,
                  struct floppy_transfer * chunk);

// What the status bytes of a command tell
#define FLOPPY_RESULT_OK                0
#define FLOPPY_RESULT_WRITE_PROTECTED   1   // ST1 NW
#define FLOPPY_RESULT_NOT_FOUND         2   // No address mark or no such sector (ST1 MA, ND; ST2 MD)
#define FLOPPY_RESULT_CRC               3   // ST1 DE, ST2 DD
#define FLOPPY_RESULT_OVERRUN           4   // The DMA was too slow (ST1 OR)
#define FLOPPY_RESULT_WRONG_CYLINDER    5   // ST2 WC, BC: the head is not where it was thought to be
#define FLOPPY_RESULT_END_OF_CYLINDER   6   // ST1 EN alone
#define FLOPPY_RESULT_INVALID           7   // The controller does not know the command
#define FLOPPY_RESULT_NOT_READY         8   // ST0 NR, or the drive's ready line changed
#define FLOPPY_RESULT_EQUIPMENT         9   // ST0 EC: track 0 was not found
#define FLOPPY_RESULT_FAILED            10  // Abnormal termination without a reason
#define FLOPPY_RESULT_TIMEOUT           11  // No interrupt or no answer (the driver's own)
#define FLOPPY_RESULT_SEEK_ERROR        12  // A seek ended at another cylinder

uint8_t floppy_decode_status(uint8_t st0, uint8_t st1, uint8_t st2);

// The result of SENSE INTERRUPT STATUS after a SEEK or a RECALIBRATE to
// the cylinder
uint8_t floppy_decode_seek(uint8_t st0, uint8_t present_cylinder, uint8_t cylinder);

// How the driver goes on after a result
#define FLOPPY_RETRY_NO           0   // Done, or an error that a retry does not change
#define FLOPPY_RETRY_YES          1
#define FLOPPY_RETRY_RECALIBRATE  2   // Recalibrate before the next try
#define FLOPPY_RETRY_RESET        3   // Reset the controller before the next try

uint8_t floppy_result_retry(uint8_t result);

// The block layer's code (drivers/block.h) for a result
uint8_t floppy_result_block_error(uint8_t result);

// Reads the geometry from the BPB of a boot sector. base is the format
// that the data rate found: its rate, gap and double_step are kept, and
// a 40-track format stays one only if the BPB has at most 42 cylinders.
// Returns FALSE if the sector has no BPB that a floppy disk can have.
boolean floppy_geometry_from_bpb(const uint8_t sector[FLOPPY_SECTOR_SIZE], const struct floppy_geometry * base,
                                 struct floppy_geometry * geometry);

// The two parameter bytes of SPECIFY for the data rate: the step rate
// time and the head unload time, and the head load time with DMA mode.
// Each time is at least the one asked for, as far as the fields reach.
void floppy_specify_bytes(uint8_t rate, uint32_t step_us, uint32_t head_load_us, uint32_t head_unload_us,
                          uint8_t bytes[2]);

#endif
