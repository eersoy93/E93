/* DESCRIPTION: E93 ISA Bus Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ISA_H
#define ISA_H

#include <stdint.h>

#include "../libc/boolean.h"
#include "isa_decode.h"
#include "isapnp.h"

// The ISA bus has no way to list its devices, so E93 finds them in three
// ways (see README.md):
// - The devices that can be ISA cards are probed at their well-known
//   ports, with reads and with writes that are put back; a probe that could
//   harm a device or one that E93 uses is skipped. The parts of the
//   motherboard (the interrupt and DMA controllers, the timer, the
//   keyboard controller, the real-time clock), VGA and the IDE channels of
//   a PCI IDE controller are not listed, but the probes keep away from
//   their ports.
// - The ISA Plug and Play cards are isolated with the protocol of
//   isapnp.c, which reads their IDs and configuration.
// - The PCI bus tells whether there is a PCI-to-ISA bridge.

#define ISA_NONE            0xFF    // No IRQ or DMA channel

#define ISA_MAX_DEVICES     40
#define ISA_NAME_SIZE       48
#define ISA_DETAILS_SIZE    64

// A device that a probe found and its ports, with the IRQ and the DMA
// channel that such a device has by default (ISA cards may be set up
// otherwise)
struct isa_device
{
    uint8_t range_count;                    // 1 or 2
    struct isa_port_range ranges[2];
    uint8_t irq;                            // ISA_NONE for none
    uint8_t dma;                            // ISA_NONE for none
    char name[ISA_NAME_SIZE];
    char details[ISA_DETAILS_SIZE];         // Such as the model, or ""
};

// The floppy disk controller at 0x3F0, for the floppy driver too
struct isa_floppy_info
{
    boolean present;        // The controller answered the VERSION command
    uint8_t version;        // Its answer: 0x80 for a NEC 765, 0x90 for an 82077AA
    uint8_t cmos_types;     // CMOS register 0x10: drive A in bits 7-4, drive B in bits 3-0
    uint8_t bios_drives;    // The floppy drives in the BIOS equipment word
};

// What is known about the bus itself
struct isa_bus_info
{
    boolean pci;            // PCI configuration mechanism 1 answers
    boolean bridge;         // A PCI-to-ISA (or PCI-to-EISA) bridge was found
    uint8_t bridge_subclass;    // 0x01 for ISA, 0x02 for EISA
    uint8_t bridge_bus;
    uint8_t bridge_slot;
    uint8_t bridge_function;
    uint16_t bridge_vendor_id;
    uint16_t bridge_device_id;
    boolean eisa;           // "EISA" is at 0xFFFD9 in the BIOS ROM
};

struct isa_scan_result
{
    struct isa_bus_info bus;
    uint8_t device_count;
    struct isa_device devices[ISA_MAX_DEVICES];     // Sorted by their first port
    struct isapnp_result pnp;
};

// Waits at least the microseconds, with channel 2 of the PIT (the speaker
// stays off). Works with the interrupts on or off.
void isa_delay_us(uint32_t microseconds);

// Returns TRUE if PCI configuration mechanism 1 (ports 0xCF8 and 0xCFC)
// answers. The address port is put back as it was.
boolean isa_pci_present(void);

// Probes the floppy disk controller at 0x3F0 with the VERSION command,
// which does not start a motor or an interrupt, and reads the drive types
// from the CMOS and the drive count from the BIOS. Returns info->present.
// The floppy driver can call it at any time.
boolean isa_probe_floppy(struct isa_floppy_info * info);

// Runs the probes and the ISA Plug and Play isolation the first time it
// is called (in about 0.1 s), and returns what they found then
struct isa_scan_result * isa_scan(void);

// Configures and activates the logical device (number) of a card of
// isa_scan() with isapnp_activate(), and keeps the settings in the scan's
// record of the device, so that ISADEVS shows them
void isa_pnp_activate(struct isapnp_card * card, uint8_t number, const struct isapnp_device * settings);

#endif
