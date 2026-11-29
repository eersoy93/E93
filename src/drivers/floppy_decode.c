/* DESCRIPTION: E93 Floppy Disk Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "floppy_decode.h"

#include <stddef.h>

#include "block.h"

// The gap lengths are those of the diskette parameter tables of PC BIOSes
static const struct floppy_format formats[FLOPPY_FORMAT_COUNT] = {
    [FLOPPY_FORMAT_360K] = { "360 KB", { 40, 2, 9, FLOPPY_RATE_250K, 0x2A, 0 } },
    [FLOPPY_FORMAT_360K_IN_1200K] = { "360 KB", { 40, 2, 9, FLOPPY_RATE_300K, 0x23, 1 } },
    [FLOPPY_FORMAT_720K] = { "720 KB", { 80, 2, 9, FLOPPY_RATE_250K, 0x2A, 0 } },
    [FLOPPY_FORMAT_1200K] = { "1.2 MB", { 80, 2, 15, FLOPPY_RATE_500K, 0x1B, 0 } },
    [FLOPPY_FORMAT_1440K] = { "1.44 MB", { 80, 2, 18, FLOPPY_RATE_500K, 0x1B, 0 } },
    [FLOPPY_FORMAT_2880K] = { "2.88 MB", { 80, 2, 36, FLOPPY_RATE_1M, 0x1B, 0 } },
};

// The step rates are those that the drives of each kind need at least:
// 6 ms for the old 360 KB drives, and a little more than the 3 ms of the
// others. The heads need about 16 ms to load.
static const struct floppy_drive_type drive_types[] = {
    { 1, "360 KB 5.25\"", FALSE, 1, { FLOPPY_FORMAT_360K }, 6000, 16000, 240000, 500 },
    { 2, "1.2 MB 5.25\"", TRUE, 2, { FLOPPY_FORMAT_1200K, FLOPPY_FORMAT_360K_IN_1200K }, 4000, 16000, 240000,
      500 },
    { 3, "720 KB 3.5\"", TRUE, 1, { FLOPPY_FORMAT_720K }, 4000, 16000, 240000, 500 },
    { 4, "1.44 MB 3.5\"", TRUE, 2, { FLOPPY_FORMAT_1440K, FLOPPY_FORMAT_720K }, 4000, 16000, 240000, 500 },
    { 5, "2.88 MB 3.5\"", TRUE, 3, { FLOPPY_FORMAT_2880K, FLOPPY_FORMAT_1440K, FLOPPY_FORMAT_720K }, 4000, 16000,
      240000, 500 },
    { 6, "2.88 MB 3.5\"", TRUE, 3, { FLOPPY_FORMAT_2880K, FLOPPY_FORMAT_1440K, FLOPPY_FORMAT_720K }, 4000, 16000,
      240000, 500 },
};

#define DRIVE_TYPE_COUNT (sizeof(drive_types) / sizeof(drive_types[0]))

const struct floppy_drive_type * floppy_drive_type(uint8_t cmos_type)
{
    for (uint32_t i = 0; i < DRIVE_TYPE_COUNT; i++)
    {
        if (drive_types[i].cmos_type == cmos_type)
        {
            return &drive_types[i];
        }
    }

    return NULL;
}

const struct floppy_format * floppy_format(uint8_t format)
{
    return (format < FLOPPY_FORMAT_COUNT) ? &formats[format] : NULL;
}

uint32_t floppy_rate_kbps(uint8_t rate)
{
    switch (rate)
    {
        case FLOPPY_RATE_500K:
            return 500;
        case FLOPPY_RATE_300K:
            return 300;
        case FLOPPY_RATE_250K:
            return 250;
        case FLOPPY_RATE_1M:
            return 1000;
        default:
            return 0;
    }
}

uint32_t floppy_geometry_sectors(const struct floppy_geometry * geometry)
{
    return (uint32_t) geometry->cylinders * geometry->heads * geometry->sectors;
}

uint8_t floppy_drive_rates(const struct floppy_drive_type * type, boolean has_1m, uint8_t rates[FLOPPY_MAX_FORMATS])
{
    uint8_t count = 0;

    for (uint8_t i = 0; i < type->format_count && i < FLOPPY_MAX_FORMATS; i++)
    {
        uint8_t rate = formats[type->formats[i]].geometry.rate;
        boolean seen = FALSE;

        for (uint8_t j = 0; j < count; j++)
        {
            seen = seen || rates[j] == rate;
        }

        if (!seen && (rate != FLOPPY_RATE_1M || has_1m))
        {
            rates[count++] = rate;
        }
    }

    return count;
}

const struct floppy_format * floppy_drive_format(const struct floppy_drive_type * type, uint8_t rate)
{
    for (uint8_t i = 0; i < type->format_count && i < FLOPPY_MAX_FORMATS; i++)
    {
        if (formats[type->formats[i]].geometry.rate == rate)
        {
            return &formats[type->formats[i]];
        }
    }

    return NULL;
}

void floppy_lba_to_chs(const struct floppy_geometry * geometry, uint32_t lba, struct floppy_chs * chs)
{
    uint32_t per_cylinder = (uint32_t) geometry->heads * geometry->sectors;

    if (per_cylinder == 0)
    {
        chs->cylinder = 0;
        chs->head = 0;
        chs->sector = 1;
        return;
    }

    uint32_t in_cylinder = lba % per_cylinder;

    chs->cylinder = (uint8_t) (lba / per_cylinder);
    chs->head = (uint8_t) (in_cylinder / geometry->sectors);
    chs->sector = (uint8_t) (in_cylinder % geometry->sectors + 1);
}

uint8_t floppy_physical_cylinder(const struct floppy_geometry * geometry, uint8_t cylinder)
{
    return geometry->double_step ? (uint8_t) (cylinder * 2) : cylinder;
}

void floppy_unit(const struct floppy_geometry * geometry, uint32_t lba, uint32_t buffer_sectors,
                 struct floppy_transfer * unit)
{
    uint32_t per_cylinder = (uint32_t) geometry->heads * geometry->sectors;
    struct floppy_chs chs;

    floppy_lba_to_chs(geometry, lba, &chs);
    unit->start.cylinder = chs.cylinder;
    unit->start.sector = 1;

    if (per_cylinder <= buffer_sectors)
    {
        unit->lba = (uint32_t) chs.cylinder * per_cylinder;
        unit->count = per_cylinder;
        unit->start.head = 0;
        unit->multi_track = geometry->heads > 1;
    }
    else
    {
        unit->lba = ((uint32_t) chs.cylinder * geometry->heads + chs.head) * geometry->sectors;
        unit->count = geometry->sectors;
        unit->start.head = chs.head;
        unit->multi_track = FALSE;
    }
}

void floppy_chunk(const struct floppy_geometry * geometry, uint32_t lba, uint32_t count, uint32_t buffer_sectors,
                  struct floppy_transfer * chunk)
{
    struct floppy_transfer unit;

    floppy_unit(geometry, lba, buffer_sectors, &unit);

    uint32_t left = unit.lba + unit.count - lba;

    chunk->lba = lba;
    chunk->count = (count < left) ? count : left;
    floppy_lba_to_chs(geometry, lba, &chunk->start);

    // Past the last sector of head 0, the command goes on to head 1
    chunk->multi_track = chunk->start.head == 0 && geometry->heads > 1 &&
                         chunk->start.sector - 1 + chunk->count > geometry->sectors;
}

// The bits of the status registers
#define ST0_CODE            0xC0    // Interrupt code
#define ST0_NORMAL          0x00
#define ST0_ABNORMAL        0x40
#define ST0_INVALID         0x80
#define ST0_READY_CHANGED   0xC0
#define ST0_SEEK_END        0x20
#define ST0_EQUIPMENT       0x10
#define ST0_NOT_READY       0x08
#define ST1_END_OF_CYLINDER 0x80
#define ST1_DATA_ERROR      0x20
#define ST1_OVERRUN         0x10
#define ST1_NO_DATA         0x04
#define ST1_NOT_WRITABLE    0x02
#define ST1_MISSING_MARK    0x01
#define ST2_DATA_FIELD_CRC  0x20
#define ST2_WRONG_CYLINDER  0x10
#define ST2_BAD_CYLINDER    0x02
#define ST2_MISSING_DATA    0x01

uint8_t floppy_decode_status(uint8_t st0, uint8_t st1, uint8_t st2)
{
    switch (st0 & ST0_CODE)
    {
        case ST0_NORMAL:
            return FLOPPY_RESULT_OK;
        case ST0_INVALID:
            return FLOPPY_RESULT_INVALID;
        case ST0_READY_CHANGED:
            return FLOPPY_RESULT_NOT_READY;
        default:
            break;
    }

    // Abnormal termination: the most telling reason first
    if (st1 & ST1_NOT_WRITABLE)
    {
        return FLOPPY_RESULT_WRITE_PROTECTED;
    }

    if (st0 & ST0_NOT_READY)
    {
        return FLOPPY_RESULT_NOT_READY;
    }

    if (st0 & ST0_EQUIPMENT)
    {
        return FLOPPY_RESULT_EQUIPMENT;
    }

    if (st1 & ST1_OVERRUN)
    {
        return FLOPPY_RESULT_OVERRUN;
    }

    if (st2 & (ST2_WRONG_CYLINDER | ST2_BAD_CYLINDER))
    {
        return FLOPPY_RESULT_WRONG_CYLINDER;
    }

    if ((st1 & ST1_DATA_ERROR) || (st2 & ST2_DATA_FIELD_CRC))
    {
        return FLOPPY_RESULT_CRC;
    }

    if ((st1 & (ST1_NO_DATA | ST1_MISSING_MARK)) || (st2 & ST2_MISSING_DATA))
    {
        return FLOPPY_RESULT_NOT_FOUND;
    }

    if (st1 & ST1_END_OF_CYLINDER)
    {
        return FLOPPY_RESULT_END_OF_CYLINDER;
    }

    return FLOPPY_RESULT_FAILED;
}

uint8_t floppy_decode_seek(uint8_t st0, uint8_t present_cylinder, uint8_t cylinder)
{
    if ((st0 & ST0_CODE) == ST0_INVALID)
    {
        // SENSE INTERRUPT STATUS without an interrupt to tell
        return FLOPPY_RESULT_INVALID;
    }

    if (st0 & ST0_EQUIPMENT)
    {
        return FLOPPY_RESULT_EQUIPMENT;
    }

    if ((st0 & ST0_CODE) != ST0_NORMAL || !(st0 & ST0_SEEK_END))
    {
        return FLOPPY_RESULT_FAILED;
    }

    return (present_cylinder == cylinder) ? FLOPPY_RESULT_OK : FLOPPY_RESULT_SEEK_ERROR;
}

uint8_t floppy_result_retry(uint8_t result)
{
    switch (result)
    {
        case FLOPPY_RESULT_OK:
        case FLOPPY_RESULT_WRITE_PROTECTED:
            return FLOPPY_RETRY_NO;
        case FLOPPY_RESULT_EQUIPMENT:
        case FLOPPY_RESULT_WRONG_CYLINDER:
        case FLOPPY_RESULT_SEEK_ERROR:
            return FLOPPY_RETRY_RECALIBRATE;
        case FLOPPY_RESULT_INVALID:
        case FLOPPY_RESULT_TIMEOUT:
            return FLOPPY_RETRY_RESET;
        default:
            return FLOPPY_RETRY_YES;
    }
}

uint8_t floppy_result_block_error(uint8_t result)
{
    switch (result)
    {
        case FLOPPY_RESULT_OK:
            return BLOCK_OK;
        case FLOPPY_RESULT_WRITE_PROTECTED:
            return BLOCK_ERROR_READ_ONLY;
        case FLOPPY_RESULT_TIMEOUT:
            return BLOCK_ERROR_TIMEOUT;
        default:
            return BLOCK_ERROR_IO;
    }
}

static uint16_t get16(const uint8_t * bytes)
{
    return (uint16_t) (bytes[0] | (bytes[1] << 8));
}

static uint32_t get32(const uint8_t * bytes)
{
    return (uint32_t) bytes[0] | ((uint32_t) bytes[1] << 8) | ((uint32_t) bytes[2] << 16) |
           ((uint32_t) bytes[3] << 24);
}

// The most sectors per track that a format of the data rate can have
// (with 512-byte sectors and the shortest gaps)
static uint8_t most_sectors(uint8_t rate)
{
    switch (rate)
    {
        case FLOPPY_RATE_1M:
            return 46;
        case FLOPPY_RATE_500K:
            return 23;
        default:
            return 12;
    }
}

boolean floppy_geometry_from_bpb(const uint8_t sector[FLOPPY_SECTOR_SIZE], const struct floppy_geometry * base,
                                 struct floppy_geometry * geometry)
{
    uint16_t bytes_per_sector = get16(sector + 11);
    uint8_t per_cluster = sector[13];
    uint16_t reserved = get16(sector + 14);
    uint8_t fat_count = sector[16];
    uint8_t media = sector[21];
    uint16_t per_track = get16(sector + 24);
    uint16_t heads = get16(sector + 26);
    uint32_t total = get16(sector + 19);

    if (total == 0)
    {
        total = get32(sector + 32);
    }

    // The fields of a FAT BPB on a floppy disk
    if (bytes_per_sector != FLOPPY_SECTOR_SIZE || per_cluster == 0 || (per_cluster & (per_cluster - 1)) != 0 ||
        reserved == 0 || fat_count == 0 || fat_count > 2 || media < 0xF0 || per_track == 0 ||
        per_track > most_sectors(base->rate) || heads == 0 || heads > 2 || total == 0)
    {
        return FALSE;
    }

    uint32_t per_cylinder = (uint32_t) per_track * heads;
    uint32_t cylinders = (total + per_cylinder - 1) / per_cylinder;

    if (cylinders > 84)
    {
        return FALSE;
    }

    *geometry = *base;
    geometry->cylinders = (uint8_t) cylinders;
    geometry->heads = (uint8_t) heads;
    geometry->sectors = (uint8_t) per_track;

    // A disk of more than 42 cylinders is not a 40-track one
    if (cylinders > 42)
    {
        geometry->double_step = 0;
    }

    return TRUE;
}

// The fewest units of the time that make at least the microseconds, from
// 1 to most
static uint32_t units_of(uint32_t microseconds, uint32_t unit, uint32_t most)
{
    uint32_t count = (microseconds + unit - 1) / unit;

    if (count < 1)
    {
        count = 1;
    }

    return (count > most) ? most : count;
}

void floppy_specify_bytes(uint8_t rate, uint32_t step_us, uint32_t head_load_us, uint32_t head_unload_us,
                          uint8_t bytes[2])
{
    uint32_t kbps = floppy_rate_kbps(rate);

    if (kbps == 0)
    {
        kbps = 250;     // The slowest, which gives the longest times
    }

    // The times of the fields grow as the data rate falls: at 500 Kbps a
    // step unit is 1 ms, a head unload unit 16 ms and a head load unit 2 ms
    uint32_t step_unit = 500000 / kbps;
    uint32_t steps = units_of(step_us, step_unit, 16);
    uint32_t unloads = units_of(head_unload_us, 16 * step_unit, 16);
    uint32_t loads = units_of(head_load_us, 2 * step_unit, 128);

    // The step rate field counts down from 16 units (0 is 16 units); the
    // head fields count up, with 0 as their largest value
    bytes[0] = (uint8_t) ((((16 - steps) & 0x0F) << 4) | (unloads & 0x0F));
    bytes[1] = (uint8_t) ((loads & 0x7F) << 1);   // Bit 0 clear: DMA mode
}
