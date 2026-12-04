/* DESCRIPTION: E93 Power Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "power.h"

#include <stdint.h>

#include "../cpu/halt.h"
#include "../cpu/ports.h"
#include "../cpu/realmode.h"
#include "acpi_decode.h"

// Where the BIOS keeps the segment of the extended BIOS data area, whose
// first KB may have the RSDP, and the other area that may have it
#define BDA_EBDA_SEGMENT      0x040E
#define EBDA_SEARCH_SIZE      1024
#define BIOS_AREA_START       0x000E0000
#define BIOS_AREA_SIZE        0x00020000

// The word that tells the BIOS that a restart is warm (no memory test)
#define BDA_RESET_FLAG        0x0472
#define BDA_RESET_WARM        0x1234

// Tables longer than this are taken as damaged
#define ACPI_TABLE_MAX        (16u * 1024 * 1024)

// The 8042 keyboard controller: its status (input buffer full) and the
// command that pulses the CPU's reset line
#define KBC_STATUS_PORT       0x64
#define KBC_COMMAND_PORT      0x64
#define KBC_INPUT_FULL        0x02
#define KBC_PULSE_RESET       0xFE

// Port reads take about a microsecond each on the ISA bus, so this many
// reads wait a few seconds at most
#define WAIT_READS            3000000u

// The APM BIOS functions (INT 15h, AH = 53h)
#define APM_INTERRUPT         0x15
#define APM_CHECK             0x5300
#define APM_CONNECT_REAL      0x5301
#define APM_DISCONNECT        0x5304
#define APM_SET_STATE         0x5307
#define APM_ENABLE            0x5308
#define APM_DRIVER_VERSION    0x530E
#define APM_BIOS_DEVICE       0x0000
#define APM_ALL_DEVICES       0x0001
#define APM_ALL_DEVICES_1_0   0xFFFF
#define APM_STATE_OFF         0x0003
#define APM_VERSION_1_2       0x0102
#define APM_SIGNATURE         0x504D  // "PM" in BX

// A pointer to physical memory: the kernel's data segment starts at 0 and
// its pages are at the physical addresses (cpu/paging.h). The empty asm statement keeps GCC from taking the first
// page for a null pointer.
static const uint8_t * physical(uint32_t address)
{
    asm("" : "+r"(address));
    return (const uint8_t *) address;
}

// TRUE if the table at the address is there, whole in the 32-bit address
// space, with the signature and a right checksum
static boolean table_at(uint64_t address, const char * signature)
{
    if (address == 0 || address > 0xFFFFFFFFu - ACPI_HEADER_SIZE)
    {
        return FALSE;
    }

    const uint8_t * table = physical((uint32_t) address);
    uint32_t length = acpi_table_length(table);

    if (length > ACPI_TABLE_MAX || length > 0xFFFFFFFFu - (uint32_t) address)
    {
        return FALSE;
    }

    return acpi_table_ok(table, length, signature);
}

// Finds the FADT through the RSDP and the XSDT or the RSDT
static boolean find_fadt(struct acpi_fadt * fadt)
{
    struct acpi_rsdp rsdp;
    uint32_t ebda = (uint32_t) (physical(BDA_EBDA_SEGMENT)[0] | (physical(BDA_EBDA_SEGMENT)[1] << 8)) << 4;

    if ((ebda == 0 || acpi_find_rsdp(physical(ebda), EBDA_SEARCH_SIZE, &rsdp) == ACPI_NOT_FOUND) &&
        acpi_find_rsdp(physical(BIOS_AREA_START), BIOS_AREA_SIZE, &rsdp) == ACPI_NOT_FOUND)
    {
        return FALSE;
    }

    const uint8_t * sdt;
    uint32_t entry_size;

    if (table_at(rsdp.xsdt, "XSDT"))
    {
        sdt = physical((uint32_t) rsdp.xsdt);
        entry_size = 8;
    }
    else if (table_at(rsdp.rsdt, "RSDT"))
    {
        sdt = physical(rsdp.rsdt);
        entry_size = 4;
    }
    else
    {
        return FALSE;
    }

    uint32_t count = acpi_sdt_count(sdt, entry_size);

    for (uint32_t i = 0; i < count; i++)
    {
        uint64_t address = acpi_sdt_entry(sdt, entry_size, i);

        if (table_at(address, "FACP"))
        {
            acpi_read_fadt(physical((uint32_t) address), fadt);
            return TRUE;
        }
    }

    return FALSE;
}

// Waits for a few microseconds by reading a port
static void short_wait(uint32_t reads)
{
    for (uint32_t i = 0; i < reads; i++)
    {
        (void) port_byte_in(KBC_STATUS_PORT);
    }
}

void power_off_acpi(void)
{
    struct acpi_fadt fadt;
    uint8_t type_a;
    uint8_t type_b;

    if (!find_fadt(&fadt) || fadt.pm1a_control == 0 || fadt.pm1a_control > 0xFFFF ||
        fadt.pm1b_control > 0xFFFF || !table_at(fadt.dsdt, "DSDT"))
    {
        return;
    }

    const uint8_t * dsdt = physical((uint32_t) fadt.dsdt);

    if (!acpi_find_s5(dsdt + ACPI_HEADER_SIZE, acpi_table_length(dsdt) - ACPI_HEADER_SIZE, &type_a, &type_b))
    {
        return;
    }

    uint16_t pm1a = (uint16_t) fadt.pm1a_control;
    uint16_t pm1b = (uint16_t) fadt.pm1b_control;

    // The BIOS may have left the computer in legacy mode, where the sleep
    // registers do nothing; writing ACPI_ENABLE to the SMI port turns ACPI on
    if (!(port_word_in(pm1a) & ACPI_PM1_SCI_EN) && fadt.smi_command != 0 && fadt.smi_command <= 0xFFFF &&
        fadt.acpi_enable != 0)
    {
        port_byte_out((uint16_t) fadt.smi_command, fadt.acpi_enable);

        for (uint32_t i = 0; i < WAIT_READS && !(port_word_in(pm1a) & ACPI_PM1_SCI_EN); i++)
        {
        }
    }

    asm volatile("cli");

    if (pm1b != 0)
    {
        uint16_t value = (uint16_t) (port_word_in(pm1b) & ~(ACPI_PM1_SLP_TYP | ACPI_PM1_SLP_EN));
        port_word_out(pm1b, (uint16_t) (value | (type_b << 10) | ACPI_PM1_SLP_EN));
    }

    uint16_t value = (uint16_t) (port_word_in(pm1a) & ~(ACPI_PM1_SLP_TYP | ACPI_PM1_SLP_EN));
    port_word_out(pm1a, (uint16_t) (value | (type_a << 10) | ACPI_PM1_SLP_EN));

    // The power goes off in a moment, or not at all
    short_wait(WAIT_READS / 3);
    asm volatile("sti");
}

// Calls the APM BIOS. Returns FALSE if it set the carry flag.
static boolean apm_call(uint16_t function, uint16_t bx, uint16_t cx, struct realmode_registers * registers)
{
    uint8_t * bytes = (uint8_t *) registers;

    for (uint32_t i = 0; i < sizeof(struct realmode_registers); i++)
    {
        bytes[i] = 0;
    }

    registers->eax = function;
    registers->ebx = bx;
    registers->ecx = cx;
    realmode_interrupt(APM_INTERRUPT, registers);

    return !(registers->flags & REALMODE_FLAG_CARRY);
}

void power_off_apm(void)
{
    struct realmode_registers registers;

    if (!apm_call(APM_CHECK, APM_BIOS_DEVICE, 0, &registers) || (registers.ebx & 0xFFFF) != APM_SIGNATURE)
    {
        return;
    }

    uint16_t version = (uint16_t) (registers.eax & 0xFFFF);

    // The real mode interface, connected anew in case the boot loader left
    // another interface connected
    apm_call(APM_DISCONNECT, APM_BIOS_DEVICE, 0, &registers);
    if (!apm_call(APM_CONNECT_REAL, APM_BIOS_DEVICE, 0, &registers))
    {
        return;
    }

    // APM 1.1 and later want to know the driver's version; the power
    // management of the BIOS is then turned on for all devices
    if (version >= 0x0101)
    {
        apm_call(APM_DRIVER_VERSION, APM_BIOS_DEVICE, APM_VERSION_1_2, &registers);
        apm_call(APM_ENABLE, APM_ALL_DEVICES, 1, &registers);
    }
    else
    {
        apm_call(APM_ENABLE, APM_ALL_DEVICES_1_0, 1, &registers);
    }

    apm_call(APM_SET_STATE, APM_ALL_DEVICES, APM_STATE_OFF, &registers);
}

// Writes the value to the ACPI reset register
static void acpi_reset(void)
{
    struct acpi_fadt fadt;

    if (!find_fadt(&fadt) || !fadt.reset_supported)
    {
        return;
    }

    if (fadt.reset_space == ACPI_SPACE_IO && fadt.reset_address <= 0xFFFF)
    {
        port_byte_out((uint16_t) fadt.reset_address, fadt.reset_value);
    }
    else if (fadt.reset_space == ACPI_SPACE_MEMORY && fadt.reset_address <= 0xFFFFFFFFu)
    {
        *(volatile uint8_t *) physical((uint32_t) fadt.reset_address) = fadt.reset_value;
    }

    short_wait(WAIT_READS / 6);
}

void power_reboot(void)
{
    *(volatile uint16_t *) physical(BDA_RESET_FLAG) = BDA_RESET_WARM;

    acpi_reset();

    asm volatile("cli");

    // The keyboard controller takes the command when its input buffer is
    // empty
    for (uint32_t i = 0; i < WAIT_READS && (port_byte_in(KBC_STATUS_PORT) & KBC_INPUT_FULL); i++)
    {
    }
    port_byte_out(KBC_COMMAND_PORT, KBC_PULSE_RESET);
    short_wait(WAIT_READS / 6);

    // An empty IDT: the interrupt cannot be delivered, nor can the double
    // fault after it, and the CPU resets
    static const struct
    {
        uint16_t limit;
        uint32_t base;
    } __attribute__((packed)) empty_idt = { 0, 0 };

    asm volatile("lidtl %0\n\tint $3" : : "m"(empty_idt));

    halt();
}
