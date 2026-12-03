/* DESCRIPTION: E93 ACPI Table Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "acpi_decode.h"

// The offsets of the fields that E93 reads in the RSDP and the FADT
#define RSDP_REVISION        15
#define RSDP_RSDT            16
#define RSDP_LENGTH          20
#define RSDP_XSDT            24

#define FADT_DSDT            40
#define FADT_SMI_COMMAND     48
#define FADT_ACPI_ENABLE     52
#define FADT_PM1A_CONTROL    64
#define FADT_PM1B_CONTROL    68
#define FADT_FLAGS           112
#define FADT_RESET_SPACE     116
#define FADT_RESET_ADDRESS   120
#define FADT_RESET_VALUE     128
#define FADT_X_DSDT          140

// The FADT flag that says that the reset register is there
#define FADT_FLAG_RESET_REG_SUP  (1u << 10)

// The AML bytes around \_S5_: the name, the package and its numbers
#define AML_NAME_OP          0x08
#define AML_ROOT_CHAR        0x5C   // '\'
#define AML_PACKAGE_OP       0x12
#define AML_ZERO_OP          0x00
#define AML_ONE_OP           0x01
#define AML_BYTE_PREFIX      0x0A
#define AML_WORD_PREFIX      0x0B
#define AML_DWORD_PREFIX     0x0C
#define AML_ONES_OP          0xFF

static uint32_t read16(const uint8_t * bytes)
{
    return (uint32_t) bytes[0] | ((uint32_t) bytes[1] << 8);
}

static uint32_t read32(const uint8_t * bytes)
{
    return read16(bytes) | (read16(bytes + 2) << 16);
}

static uint64_t read64(const uint8_t * bytes)
{
    return (uint64_t) read32(bytes) | ((uint64_t) read32(bytes + 4) << 32);
}

static boolean same_bytes(const uint8_t * bytes, const char * text, uint32_t size)
{
    for (uint32_t i = 0; i < size; i++)
    {
        if (bytes[i] != (uint8_t) text[i])
        {
            return FALSE;
        }
    }

    return TRUE;
}

boolean acpi_checksum_ok(const uint8_t * data, uint32_t size)
{
    uint8_t sum = 0;

    for (uint32_t i = 0; i < size; i++)
    {
        sum = (uint8_t) (sum + data[i]);
    }

    return sum == 0;
}

uint32_t acpi_find_rsdp(const uint8_t * memory, uint32_t size, struct acpi_rsdp * rsdp)
{
    for (uint32_t offset = 0; offset + ACPI_RSDP_SIZE <= size; offset += 16)
    {
        const uint8_t * candidate = memory + offset;

        if (!same_bytes(candidate, "RSD PTR ", 8) || !acpi_checksum_ok(candidate, ACPI_RSDP_SIZE))
        {
            continue;
        }

        rsdp->revision = candidate[RSDP_REVISION];
        rsdp->rsdt = read32(candidate + RSDP_RSDT);
        rsdp->xsdt = 0;

        // ACPI 2.0 adds the XSDT, with a checksum of its own over the
        // longer structure
        if (rsdp->revision >= 2 && offset + ACPI_RSDP_SIZE_2 <= size)
        {
            uint32_t length = read32(candidate + RSDP_LENGTH);

            if (length >= ACPI_RSDP_SIZE_2 && length <= size - offset && acpi_checksum_ok(candidate, length))
            {
                rsdp->xsdt = read64(candidate + RSDP_XSDT);
            }
        }

        return offset;
    }

    return ACPI_NOT_FOUND;
}

uint32_t acpi_table_length(const uint8_t * header)
{
    return read32(header + 4);
}

boolean acpi_table_ok(const uint8_t * table, uint32_t available, const char * signature)
{
    if (available < ACPI_HEADER_SIZE || !same_bytes(table, signature, 4))
    {
        return FALSE;
    }

    uint32_t length = acpi_table_length(table);

    return length >= ACPI_HEADER_SIZE && length <= available && acpi_checksum_ok(table, length);
}

uint32_t acpi_sdt_count(const uint8_t * table, uint32_t entry_size)
{
    return (acpi_table_length(table) - ACPI_HEADER_SIZE) / entry_size;
}

uint64_t acpi_sdt_entry(const uint8_t * table, uint32_t entry_size, uint32_t index)
{
    const uint8_t * entry = table + ACPI_HEADER_SIZE + index * entry_size;

    return entry_size == 8 ? read64(entry) : read32(entry);
}

void acpi_read_fadt(const uint8_t * table, struct acpi_fadt * fadt)
{
    uint32_t length = acpi_table_length(table);

    // The fields after the PM1 registers came with later versions of
    // ACPI; a shorter FADT does not have them
    fadt->dsdt = length >= FADT_DSDT + 4 ? read32(table + FADT_DSDT) : 0;
    fadt->smi_command = length >= FADT_SMI_COMMAND + 4 ? read32(table + FADT_SMI_COMMAND) : 0;
    fadt->acpi_enable = length > FADT_ACPI_ENABLE ? table[FADT_ACPI_ENABLE] : 0;
    fadt->pm1a_control = length >= FADT_PM1A_CONTROL + 4 ? read32(table + FADT_PM1A_CONTROL) : 0;
    fadt->pm1b_control = length >= FADT_PM1B_CONTROL + 4 ? read32(table + FADT_PM1B_CONTROL) : 0;

    if (fadt->dsdt == 0 && length >= FADT_X_DSDT + 8)
    {
        fadt->dsdt = read64(table + FADT_X_DSDT);
    }

    fadt->reset_supported = FALSE;
    fadt->reset_space = 0;
    fadt->reset_address = 0;
    fadt->reset_value = 0;

    if (length > FADT_RESET_VALUE && (read32(table + FADT_FLAGS) & FADT_FLAG_RESET_REG_SUP))
    {
        fadt->reset_space = table[FADT_RESET_SPACE];
        fadt->reset_address = read64(table + FADT_RESET_ADDRESS);
        fadt->reset_value = table[FADT_RESET_VALUE];
        fadt->reset_supported = fadt->reset_address != 0 &&
                                (fadt->reset_space == ACPI_SPACE_MEMORY || fadt->reset_space == ACPI_SPACE_IO);
    }
}

// Reads one number of the package at *position: Zero, One, Ones or a
// byte, word or double word with its prefix. FALSE if it is something else
// or goes past the end.
static boolean read_aml_number(const uint8_t * aml, uint32_t size, uint32_t * position, uint32_t * value)
{
    if (*position >= size)
    {
        return FALSE;
    }

    uint8_t opcode = aml[(*position)++];
    uint32_t bytes = 0;

    switch (opcode)
    {
        case AML_ZERO_OP:
            *value = 0;
            return TRUE;
        case AML_ONE_OP:
            *value = 1;
            return TRUE;
        case AML_ONES_OP:
            *value = 0xFFFFFFFF;
            return TRUE;
        case AML_BYTE_PREFIX:
            bytes = 1;
            break;
        case AML_WORD_PREFIX:
            bytes = 2;
            break;
        case AML_DWORD_PREFIX:
            bytes = 4;
            break;
        default:
            return FALSE;
    }

    if (size - *position < bytes)
    {
        return FALSE;
    }

    *value = 0;
    for (uint32_t i = 0; i < bytes; i++)
    {
        *value |= (uint32_t) aml[*position + i] << (8 * i);
    }
    *position += bytes;

    return TRUE;
}

boolean acpi_find_s5(const uint8_t * aml, uint32_t size, uint8_t * type_a, uint8_t * type_b)
{
    for (uint32_t i = 1; i + 5 <= size; i++)
    {
        if (!same_bytes(aml + i, "_S5_", 4))
        {
            continue;
        }

        // Name(_S5_, ...) or Name(\_S5_, ...), not a use of the name
        boolean named = aml[i - 1] == AML_NAME_OP ||
                        (i >= 2 && aml[i - 1] == AML_ROOT_CHAR && aml[i - 2] == AML_NAME_OP);
        uint32_t position = i + 4;

        if (!named || aml[position] != AML_PACKAGE_OP)
        {
            continue;
        }
        position++;

        // The package length: bits 6-7 of its first byte say how many
        // bytes follow it
        if (position >= size)
        {
            return FALSE;
        }
        position += 1 + (aml[position] >> 6);

        // The number of elements, then the elements
        if (position >= size)
        {
            return FALSE;
        }
        uint8_t elements = aml[position++];
        uint32_t a;
        uint32_t b;

        if (elements == 0 || !read_aml_number(aml, size, &position, &a))
        {
            return FALSE;
        }

        // A package with one element has only SLP_TYPa
        if (elements < 2 || !read_aml_number(aml, size, &position, &b))
        {
            b = a;
        }

        *type_a = (uint8_t) (a & 0x07);
        *type_b = (uint8_t) (b & 0x07);
        return TRUE;
    }

    return FALSE;
}
