/* DESCRIPTION: E93 Floppy Disk Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "floppy.h"

#include <stddef.h>

#include "../cpu/isr.h"
#include "../cpu/ports.h"
#include "../cpu/registers.h"
#include "../cpu/timer.h"
#include "block.h"
#include "floppy_decode.h"
#include "isa.h"
#include "isa_decode.h"
#include "isa_dma.h"

// The registers of the controller
#define FDC_DOR             0x3F2   // Digital output register
#define FDC_MSR             0x3F4   // Main status register (read)
#define FDC_FIFO            0x3F5   // Data (FIFO)
#define FDC_DIR             0x3F7   // Digital input register (read)
#define FDC_CCR             0x3F7   // Configuration control register (write): the data rate

#define DOR_SELECT_MASK     0x03
#define DOR_NOT_RESET       0x04    // Clear: the controller is held in reset
#define DOR_DMA_IRQ         0x08    // The DMA request and the IRQ are on
#define DOR_MOTOR(drive)    (0x10 << (drive))

#define MSR_RQM             0x80    // The data register takes or gives a byte
#define MSR_DIO             0x40    // Set: the byte goes to the CPU

#define DIR_DISK_CHANGE     0x80    // The disk change line of the selected drive

// The commands and their option bits
#define CMD_SPECIFY         0x03
#define CMD_SENSE_DRIVE     0x04
#define CMD_WRITE_DATA      0x05
#define CMD_READ_DATA       0x06
#define CMD_RECALIBRATE     0x07
#define CMD_SENSE_INTERRUPT 0x08
#define CMD_READ_ID         0x0A
#define CMD_SEEK            0x0F
#define CMD_PERPENDICULAR   0x12
#define CMD_CONFIGURE       0x13
#define CMD_LOCK            0x94    // LOCK with its lock bit set
#define CMD_MULTI_TRACK     0x80
#define CMD_MFM             0x40

// CONFIGURE: implied seeks, the FIFO on (its bit clear), drive polling off,
// a FIFO threshold of 8 bytes (the field is the threshold less one)
#define CONFIGURE_IMPLIED_SEEK  0x40
#define CONFIGURE_NO_POLLING    0x10
#define CONFIGURE_THRESHOLD     0x07

// PERPENDICULAR MODE: GAP and WGATE set for 1 Mbps (2.88 MB disks)
#define PERPENDICULAR_1M    0x03
#define PERPENDICULAR_OFF   0x00

#define ST3_WRITE_PROTECTED 0x40

// The version byte of the 82077AA and later controllers, which have
// CONFIGURE, LOCK, PERPENDICULAR MODE and the 1 Mbps rate
#define VERSION_ENHANCED    0x90

#define FLOPPY_DMA_CHANNEL  2
#define FLOPPY_DRIVES       2

// Waits, in timer ticks (TIMER_FREQUENCY a second)
#define TICKS(ms)           (((ms) * TIMER_FREQUENCY + 999) / 1000)
#define RESET_TICKS         TICKS(1000)
#define LOCKED_RESET_TICKS  TICKS(100)
#define SEEK_TICKS          TICKS(3000)     // 80 steps of 6 ms and more
#define READ_ID_TICKS       TICKS(1000)     // A few turns of the disk
#define TRANSFER_TICKS      TICKS(2000)     // Both tracks of a cylinder, with time to spare
#define MOTOR_OFF_TICKS     TICKS(3000)     // The motor stops this long after the last use

// The head settles this long after a SEEK
#define SETTLE_US           15000

// The track buffer, which ISA DMA reads and writes: 36 sectors, a whole
// cylinder of a 1.44 MB disk or a track of a 2.88 MB disk. It is placed in
// an area twice as large, where a part of it never crosses a 64 KB
// boundary. The kernel is loaded at 1 MB, so the area is below 16 MB.
#define BUFFER_SECTORS      36
#define BUFFER_SIZE         (BUFFER_SECTORS * FLOPPY_SECTOR_SIZE)

static uint8_t dma_area[2 * BUFFER_SIZE];
static uint8_t * buffer = NULL;

// The medium in a drive, as the driver knows it
#define MEDIUM_UNKNOWN      0   // To be found out at the next check
#define MEDIUM_NONE         1
#define MEDIUM_PRESENT      2   // With geometry, or unformatted (formatted is FALSE)

// The driver's own result, beside the FLOPPY_RESULT_ ones
#define RESULT_MEDIA_CHANGED 0x80

#define NO_CYLINDER         (-1)
#define NO_CACHE            0xFF

struct drive_state
{
    const struct floppy_drive_type * type;  // NULL: no drive
    uint8_t medium;                         // MEDIUM_
    boolean formatted;
    boolean write_protected;
    struct floppy_geometry geometry;
    int16_t cylinder;                       // Where the head is (a step count), or NO_CYLINDER
    uint32_t motor_start;                   // The tick when its motor was turned on
    uint32_t last_use;                      // The tick when it was last used
    volatile uint32_t motor_stops;          // Counts the motor timeouts
    uint32_t stops_seen;                    // motor_stops when the medium was last found
};

static struct drive_state drives[FLOPPY_DRIVES];
static struct isa_floppy_info controller;
static boolean enhanced = FALSE;            // CONFIGURE and the others work
static boolean locked = FALSE;              // The configuration survives resets
static boolean need_reset = FALSE;

static volatile uint8_t irq_seen = 0;
static volatile uint8_t busy = 0;           // A command is going on: the timer leaves the motors alone
static volatile uint8_t dor = 0;            // What was last written to the DOR

// What the controller was last set to; 0xFF and NULL for not known
static uint8_t current_rate = 0xFF;
static const struct floppy_drive_type * specified_type = NULL;
static uint8_t specified_rate = 0xFF;
static uint8_t perpendicular = 0xFF;
static uint8_t implied_seek = 0xFF;

// What the track buffer has: a unit of a drive's disk (floppy_unit())
static uint8_t cache_drive = NO_CACHE;
static uint32_t cache_lba = 0;
static uint32_t cache_count = 0;

static uint8_t boot_sector[FLOPPY_SECTOR_SIZE];

static void floppy_irq(registers_struct_type * registers)
{
    (void) registers;
    irq_seen = 1;
}

// At each timer tick: stops the motors that have not been used for a while
static void floppy_timer(uint32_t now)
{
    if (busy)
    {
        return;
    }

    uint8_t value = dor;

    for (uint8_t drive = 0; drive < FLOPPY_DRIVES; drive++)
    {
        if ((value & DOR_MOTOR(drive)) && (uint32_t) (now - drives[drive].last_use) >= MOTOR_OFF_TICKS)
        {
            value &= (uint8_t) ~DOR_MOTOR(drive);
            drives[drive].motor_stops++;
        }
    }

    if (value != dor)
    {
        dor = value;
        port_byte_out(FDC_DOR, value);
    }
}

static void write_dor(uint8_t value)
{
    dor = value;
    port_byte_out(FDC_DOR, value);
}

// The start and the end of each use of a drive by the block layer
static void begin_use(void)
{
    busy = 1;
    asm volatile("" : : : "memory");
}

static void end_use(uint8_t drive)
{
    drives[drive].last_use = timer_get_ticks();
    asm volatile("" : : : "memory");
    busy = 0;
}

// Selects the drive and turns its motor on, without waiting for it
static void motor_on(uint8_t drive)
{
    uint8_t value = (uint8_t) ((dor & ~DOR_SELECT_MASK) | drive | DOR_MOTOR(drive));

    if (!(dor & DOR_MOTOR(drive)))
    {
        drives[drive].motor_start = timer_get_ticks();
    }

    if (value != dor)
    {
        write_dor(value);
    }
}

// Waits until the disk turns at its speed, for reading and writing
static void wait_spin_up(uint8_t drive)
{
    uint32_t ticks = TICKS(drives[drive].type->spin_up_ms);

    while ((uint32_t) (timer_get_ticks() - drives[drive].motor_start) < ticks)
    {
        asm volatile("hlt");
    }
}

// Waits for IRQ 6. The test of the flag and the HLT are done with the
// interrupts off up to the HLT, so that an interrupt between them is not
// slept through. Returns FALSE after the ticks.
static boolean wait_irq(uint32_t ticks)
{
    uint32_t start = timer_get_ticks();

    while (1)
    {
        asm volatile("cli" : : : "memory");

        if (irq_seen)
        {
            irq_seen = 0;
            asm volatile("sti" : : : "memory");
            return TRUE;
        }

        if ((uint32_t) (timer_get_ticks() - start) >= ticks)
        {
            asm volatile("sti" : : : "memory");
            return FALSE;
        }

        // STI takes effect after the next instruction, so no interrupt
        // comes between it and HLT
        asm volatile("sti\n\thlt" : : : "memory");
    }
}

// Waits until the controller takes or gives a byte and returns the main
// status register, or 0 after about 0.1 s
static uint8_t wait_ready(void)
{
    for (uint32_t i = 0; i < 2100; i++)
    {
        uint8_t msr = port_byte_in(FDC_MSR);

        if (msr & MSR_RQM)
        {
            return msr;
        }

        if (i >= 100)
        {
            isa_delay_us(50);
        }
    }

    return 0;
}

// Reads the bytes of the result phase, up to most of them, until the
// controller waits for a command again. Returns their count, or -1.
static int32_t read_results(uint8_t * results, uint8_t most)
{
    int32_t count = 0;

    while (1)
    {
        uint8_t msr = wait_ready();

        if (msr == 0 || count > 16)
        {
            return -1;
        }

        if (!(msr & MSR_DIO))
        {
            return count;
        }

        uint8_t value = port_byte_in(FDC_FIFO);

        if (count < most)
        {
            results[count] = value;
        }

        count++;
    }
}

// Sends the bytes of a command. A controller that does not know the
// command goes to its result phase (with ST0 80h) before it has them all.
static uint8_t send_command(const uint8_t * bytes, uint8_t count)
{
    for (uint8_t i = 0; i < count; i++)
    {
        uint8_t msr = wait_ready();

        if (msr == 0)
        {
            need_reset = TRUE;
            return FLOPPY_RESULT_TIMEOUT;
        }

        if (msr & MSR_DIO)
        {
            uint8_t ignored[16];

            read_results(ignored, sizeof(ignored));
            return FLOPPY_RESULT_INVALID;
        }

        port_byte_out(FDC_FIFO, bytes[i]);
    }

    return FLOPPY_RESULT_OK;
}

// A command without an interrupt, with up to most result bytes
static uint8_t simple_command(const uint8_t * bytes, uint8_t count, uint8_t * results, uint8_t most)
{
    uint8_t result = send_command(bytes, count);

    if (result != FLOPPY_RESULT_OK)
    {
        return result;
    }

    uint8_t ignored[16];
    int32_t got = read_results((most > 0) ? results : ignored, (most > 0) ? most : sizeof(ignored));

    if (got < 0 || got < most)
    {
        need_reset = TRUE;
        return FLOPPY_RESULT_TIMEOUT;
    }

    // A single 80h byte where more were expected: not known
    if (most > 1 && got == 1 && results[0] == 0x80)
    {
        return FLOPPY_RESULT_INVALID;
    }

    return FLOPPY_RESULT_OK;
}

static uint8_t sense_interrupt(uint8_t * st0, uint8_t * cylinder)
{
    uint8_t command = CMD_SENSE_INTERRUPT;
    uint8_t results[2] = { 0, 0 };
    uint8_t result = send_command(&command, 1);

    if (result != FLOPPY_RESULT_OK)
    {
        return result;
    }

    int32_t got = read_results(results, 2);

    if (got < 1)
    {
        need_reset = TRUE;
        return FLOPPY_RESULT_TIMEOUT;
    }

    *st0 = results[0];
    *cylinder = results[1];
    return FLOPPY_RESULT_OK;
}

static uint8_t configure(uint8_t implied)
{
    uint8_t bytes[4] = { CMD_CONFIGURE, 0x00,
                         (uint8_t) ((implied ? CONFIGURE_IMPLIED_SEEK : 0) | CONFIGURE_NO_POLLING |
                                    CONFIGURE_THRESHOLD),
                         0x00 };    // Write precompensation from track 0
    uint8_t result = simple_command(bytes, 4, NULL, 0);

    if (result == FLOPPY_RESULT_INVALID)
    {
        // Not an 82077AA after all: go on as with an NEC 765
        enhanced = FALSE;
        implied_seek = 0;
        return FLOPPY_RESULT_OK;
    }

    implied_seek = (result == FLOPPY_RESULT_OK) ? implied : 0xFF;
    return result;
}

// Resets the controller through the DOR. The motors stay as they are.
static uint8_t reset_controller(void)
{
    irq_seen = 0;
    port_byte_out(FDC_DOR, (uint8_t) (dor & ~(DOR_NOT_RESET | DOR_DMA_IRQ)));
    isa_delay_us(20);
    write_dor((uint8_t) (dor | DOR_NOT_RESET | DOR_DMA_IRQ));

    // In polling mode (after a reset, unless LOCK kept polling off) the
    // controller interrupts and then has a status for each of the four
    // drives, which SENSE INTERRUPT STATUS takes; ST0 80h means no more
    boolean interrupted = wait_irq(locked ? LOCKED_RESET_TICKS : RESET_TICKS);

    if (!interrupted && !locked)
    {
        return FLOPPY_RESULT_TIMEOUT;
    }

    for (uint8_t i = 0; i < 4; i++)
    {
        uint8_t st0 = 0;
        uint8_t cylinder = 0;

        if (sense_interrupt(&st0, &cylinder) != FLOPPY_RESULT_OK || st0 == 0x80)
        {
            break;
        }
    }

    // The reset loses the data rate, the specify values and the head
    // positions; the configuration too without LOCK
    current_rate = 0xFF;
    specified_type = NULL;
    specified_rate = 0xFF;
    perpendicular = 0xFF;

    if (!locked)
    {
        implied_seek = 0xFF;
    }

    for (uint8_t drive = 0; drive < FLOPPY_DRIVES; drive++)
    {
        drives[drive].cylinder = NO_CYLINDER;
    }

    need_reset = FALSE;
    return FLOPPY_RESULT_OK;
}

// Sets the controller up for a disk of the geometry in the drive: the data
// rate, SPECIFY, and on an 82077AA perpendicular mode and implied seeks
// (not for double steps, where the cylinders are not the steps)
static uint8_t prepare(uint8_t drive, const struct floppy_geometry * geometry)
{
    const struct floppy_drive_type * type = drives[drive].type;
    uint8_t result;

    if (need_reset && (result = reset_controller()) != FLOPPY_RESULT_OK)
    {
        return result;
    }

    if (current_rate != geometry->rate)
    {
        port_byte_out(FDC_CCR, geometry->rate);
        current_rate = geometry->rate;
    }

    if (specified_type != type || specified_rate != geometry->rate)
    {
        uint8_t bytes[3] = { CMD_SPECIFY, 0, 0 };

        floppy_specify_bytes(geometry->rate, type->step_us, type->head_load_us, type->head_unload_us, bytes + 1);

        if ((result = simple_command(bytes, 3, NULL, 0)) != FLOPPY_RESULT_OK)
        {
            return result;
        }

        specified_type = type;
        specified_rate = geometry->rate;
    }

    if (enhanced)
    {
        uint8_t wanted = (geometry->rate == FLOPPY_RATE_1M) ? PERPENDICULAR_1M : PERPENDICULAR_OFF;

        if (perpendicular != wanted)
        {
            uint8_t bytes[2] = { CMD_PERPENDICULAR, wanted };

            if ((result = simple_command(bytes, 2, NULL, 0)) != FLOPPY_RESULT_OK)
            {
                return result;
            }

            perpendicular = wanted;
        }

        uint8_t implied = geometry->double_step ? 0 : 1;

        if (implied_seek != implied && (result = configure(implied)) != FLOPPY_RESULT_OK)
        {
            return result;
        }
    }
    else
    {
        implied_seek = 0;
    }

    return FLOPPY_RESULT_OK;
}

// Moves the head to track 0. RECALIBRATE gives up after 79 or 80 steps,
// and a head can be further out, so it is tried up to three times.
static uint8_t recalibrate(uint8_t drive)
{
    uint8_t result = FLOPPY_RESULT_FAILED;

    motor_on(drive);

    for (uint8_t attempt = 0; attempt < 3; attempt++)
    {
        uint8_t bytes[2] = { CMD_RECALIBRATE, drive };
        uint8_t st0 = 0;
        uint8_t cylinder = 0;

        irq_seen = 0;

        if ((result = send_command(bytes, 2)) != FLOPPY_RESULT_OK)
        {
            return result;
        }

        if (!wait_irq(SEEK_TICKS))
        {
            need_reset = TRUE;
            return FLOPPY_RESULT_TIMEOUT;
        }

        if ((result = sense_interrupt(&st0, &cylinder)) != FLOPPY_RESULT_OK)
        {
            return result;
        }

        result = floppy_decode_seek(st0, cylinder, 0);

        if (result == FLOPPY_RESULT_OK)
        {
            drives[drive].cylinder = 0;
            return result;
        }
    }

    drives[drive].cylinder = NO_CYLINDER;
    return result;
}

// Moves the head to the step with SEEK, and waits for it to settle
static uint8_t seek(uint8_t drive, uint8_t step)
{
    if (drives[drive].cylinder == step)
    {
        return FLOPPY_RESULT_OK;
    }

    if (drives[drive].cylinder == NO_CYLINDER)
    {
        uint8_t result = recalibrate(drive);

        if (result != FLOPPY_RESULT_OK || step == 0)
        {
            return result;
        }
    }

    uint8_t bytes[3] = { CMD_SEEK, drive, step };
    uint8_t st0 = 0;
    uint8_t cylinder = 0;
    uint8_t result;

    motor_on(drive);
    irq_seen = 0;
    drives[drive].cylinder = NO_CYLINDER;

    if ((result = send_command(bytes, 3)) != FLOPPY_RESULT_OK)
    {
        return result;
    }

    if (!wait_irq(SEEK_TICKS))
    {
        need_reset = TRUE;
        return FLOPPY_RESULT_TIMEOUT;
    }

    if ((result = sense_interrupt(&st0, &cylinder)) != FLOPPY_RESULT_OK)
    {
        return result;
    }

    result = floppy_decode_seek(st0, cylinder, step);

    if (result == FLOPPY_RESULT_OK)
    {
        drives[drive].cylinder = step;
        isa_delay_us(SETTLE_US);
    }

    return result;
}

// Reads the first sector ID that passes under the head
static uint8_t read_id(uint8_t drive, uint8_t head, struct floppy_chs * id)
{
    uint8_t bytes[2] = { CMD_READ_ID | CMD_MFM, (uint8_t) ((head << 2) | drive) };
    uint8_t results[7];
    uint8_t result;

    irq_seen = 0;

    if ((result = send_command(bytes, 2)) != FLOPPY_RESULT_OK)
    {
        return result;
    }

    if (!wait_irq(READ_ID_TICKS))
    {
        need_reset = TRUE;
        return FLOPPY_RESULT_TIMEOUT;
    }

    if (read_results(results, 7) != 7)
    {
        need_reset = TRUE;
        return FLOPPY_RESULT_FAILED;
    }

    id->cylinder = results[3];
    id->head = results[4];
    id->sector = results[5];
    return floppy_decode_status(results[0], results[1], results[2]);
}

// One READ DATA or WRITE DATA command for the sectors of the transfer,
// with the track buffer at the offset
static uint8_t transfer(uint8_t drive, boolean write, const struct floppy_geometry * geometry,
                        const struct floppy_transfer * part, uint32_t offset)
{
    struct drive_state * state = &drives[drive];
    uint8_t step = floppy_physical_cylinder(geometry, part->start.cylinder);
    uint8_t result;

    motor_on(drive);

    if ((result = prepare(drive, geometry)) != FLOPPY_RESULT_OK)
    {
        return result;
    }

    // With implied seeks the controller moves the head to the cylinder of
    // the command, from where it knows it to be
    if (implied_seek == 1)
    {
        if (state->cylinder == NO_CYLINDER && (result = recalibrate(drive)) != FLOPPY_RESULT_OK)
        {
            return result;
        }
    }
    else if ((result = seek(drive, step)) != FLOPPY_RESULT_OK)
    {
        return result;
    }

    wait_spin_up(drive);

    if (!isa_dma_start(FLOPPY_DMA_CHANNEL, (uint32_t) buffer + offset, part->count * FLOPPY_SECTOR_SIZE, !write))
    {
        return FLOPPY_RESULT_FAILED;
    }

    uint8_t bytes[9] = {
        (uint8_t) ((write ? CMD_WRITE_DATA : CMD_READ_DATA) | CMD_MFM | (part->multi_track ? CMD_MULTI_TRACK : 0)),
        (uint8_t) ((part->start.head << 2) | drive),
        part->start.cylinder,
        part->start.head,
        part->start.sector,
        FLOPPY_SIZE_CODE,
        geometry->sectors,      // The last sector of the track (EOT)
        geometry->gap,
        0xFF                    // DTL, not used with 512-byte sectors
    };
    uint8_t results[7];

    irq_seen = 0;
    result = send_command(bytes, 9);

    if (result == FLOPPY_RESULT_OK && !wait_irq(TRANSFER_TICKS))
    {
        need_reset = TRUE;
        result = FLOPPY_RESULT_TIMEOUT;
    }

    if (result == FLOPPY_RESULT_OK && read_results(results, 7) != 7)
    {
        need_reset = TRUE;
        result = FLOPPY_RESULT_FAILED;
    }

    isa_dma_stop(FLOPPY_DMA_CHANNEL);

    if (result != FLOPPY_RESULT_OK)
    {
        state->cylinder = NO_CYLINDER;
        return result;
    }

    result = floppy_decode_status(results[0], results[1], results[2]);

    // Some controllers end a command at the last sector of the cylinder
    // with "end of cylinder" although the DMA count ended it too
    if (result == FLOPPY_RESULT_END_OF_CYLINDER && isa_dma_count(FLOPPY_DMA_CHANNEL) == 0xFFFF)
    {
        result = FLOPPY_RESULT_OK;
    }

    if (implied_seek == 1)
    {
        state->cylinder = (result == FLOPPY_RESULT_WRONG_CYLINDER) ? NO_CYLINDER : step;
    }

    return result;
}

// TRUE if the drive's disk change line says that the disk was taken out
static boolean disk_changed(uint8_t drive)
{
    if (!drives[drive].type->change_line)
    {
        return FALSE;
    }

    motor_on(drive);
    return (port_byte_in(FDC_DIR) & DIR_DISK_CHANGE) != 0;
}

// A transfer with retries. Each level has three tries; the second level
// recalibrates first and the third resets the controller first. Floppy
// reads fail now and then on real drives, so this is not rare.
static uint8_t transfer_with_retries(uint8_t drive, boolean write, const struct floppy_geometry * geometry,
                                     const struct floppy_transfer * part, uint32_t offset, uint8_t levels)
{
    uint8_t result = FLOPPY_RESULT_FAILED;

    for (uint8_t level = 0; level < levels; level++)
    {
        if (level == 1)
        {
            drives[drive].cylinder = NO_CYLINDER;
        }
        else if (level == 2)
        {
            need_reset = TRUE;
        }

        for (uint8_t attempt = 0; attempt < 3; attempt++)
        {
            if (disk_changed(drive))
            {
                drives[drive].medium = MEDIUM_UNKNOWN;
                return RESULT_MEDIA_CHANGED;
            }

            result = transfer(drive, write, geometry, part, offset);

            switch (floppy_result_retry(result))
            {
                case FLOPPY_RETRY_NO:
                    return result;
                case FLOPPY_RETRY_RECALIBRATE:
                    drives[drive].cylinder = NO_CYLINDER;
                    break;
                case FLOPPY_RETRY_RESET:
                    need_reset = TRUE;
                    break;
                default:
                    break;
            }
        }
    }

    return result;
}

static void copy_bytes(void * destination, const void * source, uint32_t count)
{
    uint8_t * to = (uint8_t *) destination;
    const uint8_t * from = (const uint8_t *) source;

    for (uint32_t i = 0; i < count; i++)
    {
        to[i] = from[i];
    }
}

static boolean same_geometry(const struct floppy_geometry * a, const struct floppy_geometry * b)
{
    return a->cylinders == b->cylinders && a->heads == b->heads && a->sectors == b->sectors &&
           a->double_step == b->double_step;
}

// Reads the last sector of the geometry, which shows that the disk has
// that many cylinders, heads and sectors
static boolean geometry_works(uint8_t drive, const struct floppy_geometry * geometry)
{
    struct floppy_transfer part;

    floppy_chunk(geometry, floppy_geometry_sectors(geometry) - 1, 1, BUFFER_SECTORS, &part);
    return transfer_with_retries(drive, FALSE, geometry, &part, 0, 1) == FLOPPY_RESULT_OK;
}

// Finds the format of the disk in the drive: the data rate at which READ
// ID finds sector IDs on track 0, then the BPB of the boot sector if it
// has one (else the drive's format for that rate), checked by reading the
// last sector. Returns RESULT_MEDIA_CHANGED, or FLOPPY_RESULT_NOT_FOUND
// (no disk) when nothing can be read in a drive without a change line.
static uint8_t find_format(uint8_t drive, struct block_device * device)
{
    struct drive_state * state = &drives[drive];
    const struct floppy_drive_type * type = state->type;
    uint8_t rates[FLOPPY_MAX_FORMATS];
    uint8_t rate_count = floppy_drive_rates(type, enhanced, rates);
    uint8_t found = FLOPPY_NO_RATE;
    boolean boot_read = FALSE;
    struct floppy_chs id;

    cache_drive = NO_CACHE;
    state->medium = MEDIUM_NONE;
    state->formatted = FALSE;
    state->write_protected = FALSE;
    device->sector_count = 0;
    device->flags &= (uint8_t) ~BLOCK_FLAG_READ_ONLY;

    motor_on(drive);
    wait_spin_up(drive);

    for (uint8_t i = 0; i < rate_count && !boot_read; i++)
    {
        struct floppy_geometry probe = floppy_drive_format(type, rates[i])->geometry;
        struct floppy_transfer part = { 0, 1, { 0, 0, 1 }, FALSE };

        if (prepare(drive, &probe) != FLOPPY_RESULT_OK || seek(drive, 0) != FLOPPY_RESULT_OK ||
            read_id(drive, 0, &id) != FLOPPY_RESULT_OK)
        {
            continue;
        }

        if (found == FLOPPY_NO_RATE)
        {
            found = rates[i];
        }

        if (transfer_with_retries(drive, FALSE, &probe, &part, 0, 1) == FLOPPY_RESULT_OK)
        {
            found = rates[i];
            boot_read = TRUE;
            copy_bytes(boot_sector, buffer, FLOPPY_SECTOR_SIZE);
        }
    }

    if (found == FLOPPY_NO_RATE)
    {
        // Nothing to read: an unformatted disk in a drive whose change line
        // says that there is one, or else no disk
        if (!type->change_line)
        {
            return FLOPPY_RESULT_NOT_FOUND;
        }

        state->medium = MEDIUM_PRESENT;
        return RESULT_MEDIA_CHANGED;
    }

    struct floppy_geometry base = floppy_drive_format(type, found)->geometry;
    struct floppy_geometry geometry;

    // A 40-track disk in an 80-track drive has the ID of cylinder 1 at the
    // second step; an 80-track one has that of cylinder 2
    if (base.double_step && prepare(drive, &base) == FLOPPY_RESULT_OK && seek(drive, 2) == FLOPPY_RESULT_OK &&
        read_id(drive, 0, &id) == FLOPPY_RESULT_OK && id.cylinder == 2)
    {
        base.double_step = 0;
    }

    if (!boot_read || !floppy_geometry_from_bpb(boot_sector, &base, &geometry))
    {
        geometry = base;
    }

    if (!geometry_works(drive, &geometry) && !same_geometry(&geometry, &base) && geometry_works(drive, &base))
    {
        geometry = base;
    }

    // SENSE DRIVE STATUS tells whether the disk is write-protected
    uint8_t bytes[2] = { CMD_SENSE_DRIVE, drive };
    uint8_t st3 = 0;

    if (simple_command(bytes, 2, &st3, 1) == FLOPPY_RESULT_OK && (st3 & ST3_WRITE_PROTECTED))
    {
        state->write_protected = TRUE;
        device->flags |= BLOCK_FLAG_READ_ONLY;
    }

    state->geometry = geometry;
    state->formatted = TRUE;
    state->medium = MEDIUM_PRESENT;
    device->sector_count = floppy_geometry_sectors(&geometry);

    return RESULT_MEDIA_CHANGED;
}

static void forget_medium(uint8_t drive, struct block_device * device)
{
    drives[drive].medium = MEDIUM_NONE;
    drives[drive].formatted = FALSE;
    device->sector_count = 0;

    if (cache_drive == drive)
    {
        cache_drive = NO_CACHE;
    }
}

static uint8_t floppy_check_medium(struct block_device * device)
{
    uint8_t drive = (uint8_t) device->driver_index;
    struct drive_state * state = &drives[drive];
    uint8_t result = BLOCK_OK;

    begin_use();
    motor_on(drive);

    if (state->type->change_line)
    {
        boolean changed = disk_changed(drive);

        if (changed || state->medium != MEDIUM_PRESENT)
        {
            if (changed)
            {
                // A step with a disk in the drive clears the change line;
                // without a disk it stays set. RECALIBRATE and then SEEK to
                // cylinder 1 makes sure that the head moves, wherever the
                // drive thinks it is.
                struct floppy_geometry probe = floppy_format(state->type->formats[0])->geometry;

                if (prepare(drive, &probe) == FLOPPY_RESULT_OK && recalibrate(drive) == FLOPPY_RESULT_OK)
                {
                    seek(drive, 1);
                }

                changed = disk_changed(drive);
            }

            if (changed)
            {
                forget_medium(drive, device);
                result = BLOCK_ERROR_NO_MEDIUM;
            }
            else
            {
                find_format(drive, device);
                result = BLOCK_ERROR_MEDIA_CHANGED;
            }
        }
    }
    else if (state->medium != MEDIUM_PRESENT || state->motor_stops != state->stops_seen)
    {
        // Without a change line, the disk may have been changed whenever
        // the motor was off: it is read again
        if (find_format(drive, device) == RESULT_MEDIA_CHANGED)
        {
            result = BLOCK_ERROR_MEDIA_CHANGED;
        }
        else
        {
            forget_medium(drive, device);
            result = BLOCK_ERROR_NO_MEDIUM;
        }

        state->stops_seen = state->motor_stops;
    }

    end_use(drive);
    return result;
}

// The block layer's code for a result of the driver
static uint8_t block_result(uint8_t drive, struct block_device * device, uint8_t result)
{
    if (result == RESULT_MEDIA_CHANGED)
    {
        return BLOCK_ERROR_MEDIA_CHANGED;
    }

    if (result == FLOPPY_RESULT_WRITE_PROTECTED)
    {
        drives[drive].write_protected = TRUE;
        device->flags |= BLOCK_FLAG_READ_ONLY;
    }

    return floppy_result_block_error(result);
}

// Checks that the drive has a disk that can be read now
static uint8_t usable(uint8_t drive)
{
    struct drive_state * state = &drives[drive];

    if (state->medium == MEDIUM_NONE)
    {
        return BLOCK_ERROR_NO_MEDIUM;
    }

    if (state->medium != MEDIUM_PRESENT || disk_changed(drive))
    {
        state->medium = MEDIUM_UNKNOWN;
        return BLOCK_ERROR_MEDIA_CHANGED;
    }

    return state->formatted ? BLOCK_OK : BLOCK_ERROR_IO;
}

static uint8_t floppy_read(struct block_device * device, uint64_t lba, uint32_t count, void * data)
{
    uint8_t drive = (uint8_t) device->driver_index;
    struct drive_state * state = &drives[drive];
    uint8_t * to = (uint8_t *) data;
    uint32_t sector = (uint32_t) lba;

    begin_use();

    uint8_t result = usable(drive);

    while (result == BLOCK_OK && count > 0)
    {
        struct floppy_transfer unit;

        floppy_unit(&state->geometry, sector, BUFFER_SECTORS, &unit);

        if (cache_drive != drive || cache_lba != unit.lba)
        {
            // The whole unit into the track buffer, with fewer tries: if it
            // fails, only the sectors that are wanted are read
            cache_drive = NO_CACHE;

            uint8_t read = transfer_with_retries(drive, FALSE, &state->geometry, &unit, 0, 1);

            if (read == FLOPPY_RESULT_OK)
            {
                cache_drive = drive;
                cache_lba = unit.lba;
                cache_count = unit.count;
            }
            else if (read == RESULT_MEDIA_CHANGED)
            {
                result = block_result(drive, device, read);
                break;
            }
            else
            {
                struct floppy_transfer part;

                floppy_chunk(&state->geometry, sector, count, BUFFER_SECTORS, &part);

                uint32_t offset = (part.lba - unit.lba) * FLOPPY_SECTOR_SIZE;

                read = transfer_with_retries(drive, FALSE, &state->geometry, &part, offset, 3);

                if (read != FLOPPY_RESULT_OK)
                {
                    result = block_result(drive, device, read);
                    break;
                }

                copy_bytes(to, buffer + offset, part.count * FLOPPY_SECTOR_SIZE);
                to += part.count * FLOPPY_SECTOR_SIZE;
                sector += part.count;
                count -= part.count;
                continue;
            }
        }

        uint32_t first = sector - cache_lba;
        uint32_t taken = cache_count - first;

        if (taken > count)
        {
            taken = count;
        }

        copy_bytes(to, buffer + first * FLOPPY_SECTOR_SIZE, taken * FLOPPY_SECTOR_SIZE);
        to += taken * FLOPPY_SECTOR_SIZE;
        sector += taken;
        count -= taken;
    }

    end_use(drive);
    return result;
}

static uint8_t floppy_write(struct block_device * device, uint64_t lba, uint32_t count, const void * data)
{
    uint8_t drive = (uint8_t) device->driver_index;
    struct drive_state * state = &drives[drive];
    const uint8_t * from = (const uint8_t *) data;
    uint32_t sector = (uint32_t) lba;

    begin_use();

    uint8_t result = usable(drive);

    if (result == BLOCK_OK && state->write_protected)
    {
        result = BLOCK_ERROR_READ_ONLY;
    }

    while (result == BLOCK_OK && count > 0)
    {
        struct floppy_transfer unit;
        struct floppy_transfer part;

        floppy_unit(&state->geometry, sector, BUFFER_SECTORS, &unit);
        floppy_chunk(&state->geometry, sector, count, BUFFER_SECTORS, &part);

        // The sectors go where they are in the unit, so that the track
        // buffer stays right when it has this unit
        if (cache_drive != drive || cache_lba != unit.lba)
        {
            cache_drive = NO_CACHE;
        }

        uint32_t offset = (part.lba - unit.lba) * FLOPPY_SECTOR_SIZE;

        copy_bytes(buffer + offset, from, part.count * FLOPPY_SECTOR_SIZE);

        uint8_t written = transfer_with_retries(drive, TRUE, &state->geometry, &part, offset, 3);

        if (written != FLOPPY_RESULT_OK)
        {
            cache_drive = NO_CACHE;
            result = block_result(drive, device, written);
            break;
        }

        from += part.count * FLOPPY_SECTOR_SIZE;
        sector += part.count;
        count -= part.count;
    }

    end_use(drive);
    return result;
}

static const struct block_operations floppy_operations = {
    .read = floppy_read,
    .write = floppy_write,
    .check_medium = floppy_check_medium,
};

uint8_t floppy_init(void)
{
    if (!isa_probe_floppy(&controller))
    {
        return FLOPPY_INIT_NO_CONTROLLER;
    }

    uint8_t cmos_types[FLOPPY_DRIVES] = { (uint8_t) (controller.cmos_types >> 4),
                                          (uint8_t) (controller.cmos_types & 0x0F) };
    uint8_t drive_count = 0;

    for (uint8_t drive = 0; drive < FLOPPY_DRIVES; drive++)
    {
        drives[drive].type = (controller.cmos_types == 0xFF) ? NULL : floppy_drive_type(cmos_types[drive]);
        drives[drive].medium = MEDIUM_UNKNOWN;
        drives[drive].cylinder = NO_CYLINDER;
        drive_count += (drives[drive].type != NULL);
    }

    if (drive_count == 0)
    {
        return FLOPPY_INIT_NO_DRIVES;
    }

    uint32_t offset = isa_dma_place((uint32_t) dma_area, sizeof(dma_area), BUFFER_SIZE);

    if (offset == ISA_DMA_NO_PLACE)
    {
        return FLOPPY_INIT_NO_DMA_BUFFER;
    }

    buffer = dma_area + offset;
    enhanced = controller.version == VERSION_ENHANCED;

    register_interrupt_handler(IRQ6, floppy_irq);

    // The motors off (the BIOS may have left one on), drive A: selected
    begin_use();
    write_dor(DOR_NOT_RESET | DOR_DMA_IRQ);

    if (reset_controller() != FLOPPY_RESULT_OK)
    {
        end_use(0);
        return FLOPPY_INIT_NOT_ANSWERING;
    }

    // CONFIGURE, then LOCK so that a reset keeps it
    if (enhanced && configure(1) == FLOPPY_RESULT_OK && enhanced)
    {
        uint8_t command = CMD_LOCK;
        uint8_t answer = 0;

        locked = simple_command(&command, 1, &answer, 1) == FLOPPY_RESULT_OK && (answer & 0x10);
    }

    end_use(0);

    for (uint8_t drive = 0; drive < FLOPPY_DRIVES; drive++)
    {
        if (drives[drive].type == NULL)
        {
            continue;
        }

        struct block_device device = { 0 };

        device.kind = BLOCK_KIND_FLOPPY;
        device.flags = BLOCK_FLAG_REMOVABLE | BLOCK_FLAG_NO_PARTITIONS;
        device.letter = (char) ('A' + drive);
        device.sector_size = FLOPPY_SECTOR_SIZE;
        device.sector_count = 0;
        device.max_transfer = 2 * BUFFER_SECTORS;
        device.driver_index = drive;
        device.operations = &floppy_operations;

        const char * name = (drive == 0) ? "Floppy A" : "Floppy B";

        for (uint32_t i = 0; name[i] != '\0'; i++)
        {
            device.name[i] = name[i];
        }

        block_register(&device);
    }

    timer_set_hook(floppy_timer);
    return FLOPPY_INIT_OK;
}

const char * floppy_drive_name(uint32_t drive)
{
    return (drive < FLOPPY_DRIVES && drives[drive].type != NULL) ? drives[drive].type->name : NULL;
}
