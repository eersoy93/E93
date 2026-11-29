/* DESCRIPTION: E93 Rock Ridge (SUSP and RRIP) Decoder Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ROCK_RIDGE_H
#define ROCK_RIDGE_H

#include <stdint.h>

// Decodes the System Use Sharing Protocol (IEEE P1281) entries of an ISO
// 9660 directory record, with the Rock Ridge entries (IEEE P1282) that E93
// uses: NM (long names), PX (file type), SL (symbolic links), TF (times),
// CL, PL and RE (moved directories), and CE, PD and ST of SUSP. It does not
// read the disc: the caller reads the continuation areas that CE gives.

#define RR_NAME_SIZE  766     // With the NUL: 255 characters of 3 bytes
#define RR_LINK_SIZE  1024

// The file types of PX, in the bits of RR_MODE_TYPE
#define RR_MODE_TYPE       0170000
#define RR_MODE_DIRECTORY  0040000
#define RR_MODE_LINK       0120000

// The entries that a record has (bits of found)
#define RR_FOUND_NAME          0x01
#define RR_FOUND_MODE          0x02
#define RR_FOUND_LINK          0x04
#define RR_FOUND_TIME          0x08
#define RR_FOUND_CHILD         0x10   // CL: the entry stands for a moved directory
#define RR_FOUND_PARENT        0x20   // PL: the real parent of a moved directory
#define RR_FOUND_RELOCATED     0x40   // RE: not listed where it was moved to
#define RR_FOUND_CONTINUATION  0x80   // CE: more entries are elsewhere

struct rr_info
{
    uint8_t found;              // RR_FOUND_
    uint32_t mode;              // PX
    uint32_t child;             // CL: the extent of the directory
    uint32_t parent;            // PL: the extent of the parent
    // CE
    uint32_t continuation_block;
    uint32_t continuation_offset;
    uint32_t continuation_length;
    // TF: the modification time as in a directory record (years since 1900)
    uint8_t time[6];
    // NM: the bytes of the name
    uint32_t name_length;
    char name[RR_NAME_SIZE];
    // SL: the target, with '/' between its names
    uint32_t link_length;
    uint8_t link_joins;         // The next component goes on the last one
    char link[RR_LINK_SIZE];
};

void rr_reset(struct rr_info * info);

// Decodes the entries of an area: the System Use field of a record, after
// the bytes that SP says to skip, or a continuation area. Adds to info, and
// replaces the continuation of an earlier area by the one of this area.
void rr_parse(const uint8_t * area, uint32_t length, struct rr_info * info);

// Whether the area starts with SP, the entry that says that SUSP is used;
// *skip is set to the bytes to skip in the other records
uint8_t rr_find_sp(const uint8_t * area, uint32_t length, uint8_t * skip);

#endif
