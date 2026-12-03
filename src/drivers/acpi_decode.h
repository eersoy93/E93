/* DESCRIPTION: E93 ACPI Table Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ACPI_DECODE_H
#define ACPI_DECODE_H

#include <stdint.h>

#include "../libc/boolean.h"

// The pure part of turning the computer off and restarting it with ACPI
// (power.c): finding the RSDP, checking the tables, reading the FADT and
// finding the sleep type of the S5 (soft off) state in the DSDT. It does
// not touch the hardware, so the host unit tests can check it.

// The sizes of the RSDP of ACPI 1.0 and of ACPI 2.0 and later, and of the
// header that every other table starts with
#define ACPI_RSDP_SIZE        20
#define ACPI_RSDP_SIZE_2      36
#define ACPI_HEADER_SIZE      36

// No RSDP in the memory searched
#define ACPI_NOT_FOUND        0xFFFFFFFF

// The address spaces of a Generic Address Structure (the reset register)
#define ACPI_SPACE_MEMORY     0
#define ACPI_SPACE_IO         1

// The bits of a PM1 control register
#define ACPI_PM1_SCI_EN       0x0001
#define ACPI_PM1_SLP_TYP      0x1C00  // The sleep type, bits 10-12
#define ACPI_PM1_SLP_EN       0x2000

// What the RSDP gives: the addresses of the RSDT and, from ACPI 2.0
// (revision 2), of the XSDT, which has 64-bit addresses
struct acpi_rsdp
{
    uint8_t revision;
    uint32_t rsdt;
    uint64_t xsdt;          // 0 before ACPI 2.0
};

// What the FADT gives for turning off and restarting
struct acpi_fadt
{
    uint64_t dsdt;          // The DSDT, which has the S5 sleep type
    uint32_t smi_command;   // The port that ACPI_ENABLE is written to, or 0
    uint8_t acpi_enable;    // Turns ACPI on (SCI_EN) when written there
    uint32_t pm1a_control;  // The ports of the PM1 control registers; 0 if none
    uint32_t pm1b_control;
    boolean reset_supported; // The reset register below can restart the computer
    uint8_t reset_space;    // ACPI_SPACE_...
    uint64_t reset_address;
    uint8_t reset_value;
};

// TRUE if the bytes add up to 0, as the checksums of ACPI make them
boolean acpi_checksum_ok(const uint8_t * data, uint32_t size);

// Looks for the RSDP ("RSD PTR " on a 16-byte boundary, with a right
// checksum) in size bytes of memory. Returns its offset there and fills
// rsdp, or ACPI_NOT_FOUND.
uint32_t acpi_find_rsdp(const uint8_t * memory, uint32_t size, struct acpi_rsdp * rsdp);

// The length of the table from its header
uint32_t acpi_table_length(const uint8_t * header);

// TRUE if the table has the 4-letter signature, its length is at least
// the header and at most available bytes, and its checksum is right
boolean acpi_table_ok(const uint8_t * table, uint32_t available, const char * signature);

// The addresses in an RSDT (entry_size 4) or an XSDT (entry_size 8) that
// acpi_table_ok() has checked
uint32_t acpi_sdt_count(const uint8_t * table, uint32_t entry_size);
uint64_t acpi_sdt_entry(const uint8_t * table, uint32_t entry_size, uint32_t index);

// Reads a FADT that acpi_table_ok() has checked
void acpi_read_fadt(const uint8_t * table, struct acpi_fadt * fadt);

// Finds the \_S5_ object (a package of the SLP_TYPa and SLP_TYPb values)
// in the AML of a DSDT or an SSDT. Returns TRUE and the two sleep types
// (0-7) if it is there.
boolean acpi_find_s5(const uint8_t * aml, uint32_t size, uint8_t * type_a, uint8_t * type_b);

#endif
