/* DESCRIPTION: E93 Partition Table Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PARTITION_H
#define PARTITION_H

#include <stdint.h>

// Finds the partitions of a block device with 512-byte sectors:
//
// - The MBR: the four primary entries, and the logical drives in the chain
//   of extended boot records of the first extended partition (types 05h,
//   0Fh and 85h). The LBA fields of the entries are used, for the CHS type
//   codes too.
// - GPT, when the MBR has a protective entry (type EEh): the primary header
//   and its entry array, both checked with their CRC32, or the backup
//   header at the end of the disk when the primary one is damaged.
// - No partition table ("superfloppy"): sector 0 is the boot sector of a
//   file system (FAT, exFAT, NTFS), a FATX or XTAF superblock, or has no
//   55h AAh signature. The whole disk is then one entry.
// - The fixed partitions of the original Xbox hard disk (X, Y, Z, C, E, F),
//   when a FATX superblock is at 512 KB (the X partition). Only those of
//   them that have a FATX superblock are listed.
// - The fixed partitions of the retail Xbox 360 hard disk (SysExt, SysExt2,
//   the compatibility partition and Data), when an XTAF superblock is where
//   the Data partition starts. Only those that have one are listed.
//
// Every entry is checked against the size of the disk; entries that point
// outside it, that overlap an entry before them, or logical drives outside
// their extended partition are left out, and the chain of extended boot
// records is followed at most PARTITION_MAX_CHAIN times and never to a
// record it has seen. problems tells what was left out.

#define PARTITION_MAX_ENTRIES  16
#define PARTITION_MAX_CHAIN    64    // Extended boot records followed at most
#define PARTITION_GPT_MAX_ENTRIES 1024  // Entries of a GPT entry array read at most

// The schemes
#define PARTITION_SCHEME_NONE  0   // No partition table: the whole disk
#define PARTITION_SCHEME_MBR   1
#define PARTITION_SCHEME_GPT   2
#define PARTITION_SCHEME_XBOX  3   // The fixed partitions of the original Xbox
#define PARTITION_SCHEME_XBOX360 4 // The fixed partitions of the Xbox 360

// The kinds of entries
#define PARTITION_KIND_WHOLE    0   // The whole disk
#define PARTITION_KIND_PRIMARY  1   // MBR primary partition (numbers 1-4)
#define PARTITION_KIND_LOGICAL  2   // MBR logical drive (numbers 5 and up)
#define PARTITION_KIND_GPT      3   // GPT entry (numbers from 1, as in the entry array)
#define PARTITION_KIND_XBOX     4   // Original Xbox partition (number is the letter)
#define PARTITION_KIND_XBOX360  5   // Xbox 360 partition (number is XBOX360_)

#define XBOX360_SYSEXT          0
#define XBOX360_SYSEXT2         1
#define XBOX360_COMPATIBILITY   2
#define XBOX360_DATA            3

// What was wrong with the partition table
#define PARTITION_PROBLEM_READ         0x001   // A sector could not be read
#define PARTITION_PROBLEM_OUTSIDE      0x002   // An entry points outside the disk or its extended partition
#define PARTITION_PROBLEM_OVERLAP      0x004   // An entry overlaps another one
#define PARTITION_PROBLEM_LOOP         0x008   // The chain of extended boot records loops or is too long
#define PARTITION_PROBLEM_TOO_MANY     0x010   // More than PARTITION_MAX_ENTRIES partitions
#define PARTITION_PROBLEM_BAD_EBR      0x020   // An extended boot record has no signature
#define PARTITION_PROBLEM_GPT_PRIMARY  0x040   // The primary GPT is damaged: the backup was used
#define PARTITION_PROBLEM_GPT_BAD      0x080   // Both GPT headers or their entries are damaged
#define PARTITION_PROBLEM_EXTENDED     0x100   // More than one extended partition: the others were left out
#define PARTITION_PROBLEM_BAD_STATUS   0x200   // The MBR has a status byte other than 00h and 80h: not read as an MBR

// Partition type codes of the MBR
#define PARTITION_TYPE_EMPTY           0x00
#define PARTITION_TYPE_EXTENDED_CHS    0x05
#define PARTITION_TYPE_EXTENDED_LBA    0x0F
#define PARTITION_TYPE_EXTENDED_LINUX  0x85
#define PARTITION_TYPE_GPT_PROTECTIVE  0xEE

struct partition
{
    uint64_t start;   // First sector on the device
    uint64_t count;   // Sectors
    uint8_t kind;     // PARTITION_KIND_
    uint8_t number;   // See PARTITION_KIND_
    uint8_t type;     // MBR type code; 0 for the others
};

struct partition_table
{
    uint8_t scheme;      // PARTITION_SCHEME_
    uint32_t problems;   // PARTITION_PROBLEM_ bits
    uint32_t count;
    struct partition entries[PARTITION_MAX_ENTRIES];
};

// Reads the partition table of the block device. Returns 0, or a
// BLOCK_ERROR_ code if sector 0 cannot be read (then count is 0) or the
// device does not have 512-byte sectors.
uint8_t partition_scan(uint8_t device, struct partition_table * table);

// Returns the CRC32 (IEEE 802.3, as GPT uses it) of length bytes, going on
// from crc (0 for the first part)
uint32_t partition_crc32(uint32_t crc, const uint8_t * data, uint32_t length);

// Writes a short name of an entry, such as "MBR 1", "GPT 2", "Xbox E" or
// "whole disk". Needs 16 bytes.
void partition_describe(const struct partition * entry, char text[16]);

#endif
