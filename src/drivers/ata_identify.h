/* DESCRIPTION: E93 ATA IDENTIFY Data Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ATA_IDENTIFY_H
#define ATA_IDENTIFY_H

#include <stdint.h>

#include "../libc/boolean.h"

// The pure part of IDEDEVS /V: it turns the 256 words that a device gives
// for IDENTIFY DEVICE (ATA) or IDENTIFY PACKET DEVICE (ATAPI) into numbers,
// names and lines of text. It does not touch the hardware, so the host unit
// tests can give it made-up IDENTIFY data. The word numbers are those of
// the ATA/ATAPI standards (ATA/ATAPI-4 to ACS-3).

#define ATA_IDENTIFY_WORDS          256

// What ata_identify_decode() found about the data as a whole. Only with
// ATA_IDENTIFY_OK are the other fields of struct ata_identity set.
#define ATA_IDENTIFY_OK             0
#define ATA_IDENTIFY_ALL_ZERO       1   // Every word is 0x0000: the device gave no data
#define ATA_IDENTIFY_ALL_ONES       2   // Every word is 0xFFFF: nothing drove the data bus
#define ATA_IDENTIFY_BAD_CHECKSUM   3   // Word 255 has the signature A5h, but the sum is wrong

// Word 0 of a CompactFlash card
#define ATA_COMPACT_FLASH_SIGNATURE 0x848A

// The packet device types of word 0 (bits 12-8), the SCSI peripheral
// device types
#define ATA_PACKET_DIRECT_ACCESS    0x00
#define ATA_PACKET_SEQUENTIAL       0x01   // Tape
#define ATA_PACKET_CD_ROM           0x05
#define ATA_PACKET_OPTICAL          0x07
#define ATA_PACKET_UNKNOWN          0x1F

// The number of feature words: 82-84 (supported) and 85-87 (enabled)
#define ATA_FEATURE_WORDS           3

// The strings of the data, without the padding, with the NUL
#define ATA_MODEL_SIZE              41
#define ATA_SERIAL_SIZE             21
#define ATA_FIRMWARE_SIZE           9

// The lines that ata_identify_describe() writes, with the NUL. They are
// at most ATA_LINE_WIDTH columns wide, so that an 80-column console does
// not break them.
#define ATA_LINE_WIDTH              78
#define ATA_LINE_SIZE               (ATA_LINE_WIDTH + 1)

struct ata_identity
{
    uint8_t status;              // ATA_IDENTIFY_*
    boolean packet;              // The data is from IDENTIFY PACKET DEVICE
    boolean checksum;            // Word 255 has a checksum, and it is right

    // Word 0, the general configuration
    uint16_t general;
    boolean compact_flash;       // Word 0 is ATA_COMPACT_FLASH_SIGNATURE
    boolean removable;           // Removable media
    boolean incomplete;          // The device says that the data is incomplete
    boolean packet_valid;        // An ATAPI word 0 (bits 15-14 are 10b)
    uint8_t packet_type;         // ATA_PACKET_*, or another device type
    uint8_t packet_size;         // 12 or 16 bytes, or 0 if not reported
    uint8_t drq_timing;          // Bits 6-5 of word 0: when DRQ comes after PACKET

    // Byte-swapped and trimmed; empty if not reported. Characters that are
    // not printable ASCII are replaced by '?'.
    char model[ATA_MODEL_SIZE];          // Words 27-46
    char serial[ATA_SERIAL_SIZE];        // Words 10-19
    char firmware[ATA_FIRMWARE_SIZE];    // Words 23-26

    // The capacity of an ATA device; not set for ATAPI devices
    boolean chs;                         // Words 1, 3 and 6: the default geometry
    uint16_t cylinders;
    uint16_t heads;
    uint16_t sectors_per_track;
    boolean current_chs;                 // Words 54-58, valid by word 53 bit 0
    uint16_t current_cylinders;
    uint16_t current_heads;
    uint16_t current_sectors_per_track;
    uint32_t current_chs_sectors;
    boolean lba;                         // Word 49 bit 9: LBA is supported
    uint32_t lba28_sectors;              // Words 60-61, or 0
    boolean lba48;                       // Word 83 bit 10: 48-bit addresses
    boolean lba48_enabled;               // Word 86 bit 10
    uint64_t lba48_sectors;              // Words 100-103, or 0
    uint64_t sectors;                    // What can be addressed: by LBA48, LBA28 or CHS
    uint32_t logical_sector_size;        // In bytes: 512, or words 117-118
    uint32_t physical_sector_size;       // In bytes, by word 106
    boolean alignment_valid;             // Word 209
    uint16_t alignment;                  // The logical sector 0 in the first physical one
    uint64_t bytes;                      // sectors * logical_sector_size

    // Word 80, the major version (bit n: ATA-n, ATA/ATAPI-n, ...), or 0
    uint16_t major_version;

    // The transfer modes
    boolean dma;                         // Word 49 bit 8
    boolean iordy;                       // Word 49 bit 11
    boolean iordy_can_disable;           // Word 49 bit 10
    uint8_t pio_max;                     // The highest PIO mode: words 51 and 64
    uint16_t pio_cycle_iordy;            // Word 68, in ns, or 0
    uint8_t mwdma_supported;             // Word 63 bits 2-0 (bit n: mode n)
    uint8_t mwdma_selected;              // Word 63 bits 10-8
    boolean udma_valid;                  // Word 53 bit 2
    uint8_t udma_supported;              // Word 88 bits 6-0
    uint8_t udma_selected;               // Word 88 bits 14-8

    // READ/WRITE MULTIPLE: the most sectors per block (word 47), 0 if not
    // supported, and the current setting (word 59)
    uint8_t multiple_max;
    boolean multiple_valid;
    uint8_t multiple_current;

    uint8_t queue_depth;                 // Word 75 + 1 with queued commands, or 0

    // Words 82-84 and 85-87; a word is used only when it is valid
    uint16_t supported[ATA_FEATURE_WORDS];
    boolean supported_valid[ATA_FEATURE_WORDS];
    uint16_t enabled[ATA_FEATURE_WORDS];
    boolean enabled_valid[ATA_FEATURE_WORDS];

    uint16_t security;                   // Word 128 if the security feature is there, or 0
    uint16_t rotation_rate;              // Word 217: 1 (no rotation) or rpm, or 0
    boolean trim;                        // Word 169 bit 0
    uint16_t sata_capabilities;          // Word 76, or 0
    uint8_t sata_speed;                  // Word 77 bits 3-1: the current speed, or 0
    boolean wwn_valid;                   // Words 108-111, by word 84 bit 8
    uint64_t wwn;
};

// Checks and decodes the 256 words. packet tells whether they are from
// IDENTIFY PACKET DEVICE. Values that the standard marks as not valid, and
// words that are 0x0000 or 0xFFFF where these mean "not reported", leave
// the fields at 0 / FALSE / empty.
void ata_identify_decode(const uint16_t words[ATA_IDENTIFY_WORDS], boolean packet, struct ata_identity * identity);

// Copies count words of an ATA string from words[first] on: two characters
// a word, the first in the high byte. Spaces and NULs at the ends are
// removed. text needs 2 * count + 1 bytes.
void ata_identify_string(const uint16_t * words, uint8_t first, uint8_t count, char * text);

// Returns what the status of ata_identify_decode() means, such as "bad
// checksum"; NULL for ATA_IDENTIFY_OK
char * ata_identify_status_text(uint8_t status);

// Returns the name of the kind of device, such as "ATA disk", "ATAPI
// CD-ROM drive" or "CompactFlash card"
char * ata_identify_kind(struct ata_identity * identity);

// Returns the name of an ATAPI packet device type, such as "CD-ROM drive"
char * ata_packet_type_name(uint8_t type);

// Returns the name of bit n of word 80, such as "ATA/ATAPI-7", or NULL
char * ata_major_version_name(uint8_t bit);

// Writes a number of up to 20 digits, without 64-bit division. text needs
// 21 bytes.
void ata_format_number(uint64_t value, char text[21]);

// Writes the size of an ATA device as "<sectors> sectors, <size>", such as
// "131072 sectors, 64 MB", or "unknown". text needs 48 bytes.
void ata_format_capacity(struct ata_identity * identity, char text[48]);

// Writes one line of the output of IDEDEVS /V; returns FALSE to stop.
typedef boolean (* ata_line_writer)(void * context, char * line);

// Writes the text, such as "Features: SMART, ...", as lines of at most
// ATA_LINE_WIDTH columns: the first indented by two spaces, the others by
// four. A word longer than a line is broken. Returns FALSE when write did.
boolean ata_write_wrapped(char * text, ata_line_writer write, void * context);

// Writes what the IDENTIFY data tells, line by line ("Model: ...",
// "Serial number: ...", the capacity, the standards, the transfer modes,
// the features, ...), each as by ata_write_wrapped(). With data that is
// not ATA_IDENTIFY_OK, writes only a line that says what is wrong with it.
// Returns FALSE when write did.
boolean ata_identify_describe(struct ata_identity * identity, ata_line_writer write, void * context);

#endif
