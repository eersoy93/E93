/* DESCRIPTION: E93 PCI Configuration Space Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PCI_DECODE_H
#define PCI_DECODE_H

#include <stdint.h>

#include "../libc/boolean.h"

// The pure part of PCIDEVS /V: it turns the registers of the configuration
// space of a PCI function into names and numbers. It does not touch the
// hardware, so the host unit tests can give it made-up register values.

// The registers of the configuration space header that are used here
#define PCI_REGISTER_COMMAND        0x04
#define PCI_REGISTER_STATUS         0x06
#define PCI_REGISTER_HEADER_TYPE    0x0E
#define PCI_REGISTER_BAR_0          0x10
#define PCI_REGISTER_CAPABILITIES   0x34   // Devices and PCI-to-PCI bridges
#define PCI_REGISTER_CARDBUS_CAPABILITIES 0x14

// The configuration space that the I/O ports 0CF8h/0CFCh reach
#define PCI_CONFIG_SIZE             256
// The first byte after the standard header, where capabilities may start
#define PCI_HEADER_SIZE             0x40

// The header types (bits 6-0 of the header type register)
#define PCI_HEADER_DEVICE           0x00
#define PCI_HEADER_BRIDGE           0x01   // PCI-to-PCI bridge
#define PCI_HEADER_CARDBUS          0x02   // CardBus bridge
#define PCI_HEADER_MULTIFUNCTION    0x80   // Bit 7: the device has more functions

#define PCI_COMMAND_IO              0x0001
#define PCI_COMMAND_MEMORY          0x0002
#define PCI_STATUS_CAPABILITIES     0x0010

// Returns "device", "PCI-to-PCI bridge" or "CardBus bridge" for the
// header type (bit 7 does not matter), or NULL for another type
char * pci_header_type_name(uint8_t header_type);

// Returns how many BARs the header type has: 6 for a device, 2 for a
// PCI-to-PCI bridge, 1 (the socket registers) for a CardBus bridge and 0
// for another type
uint8_t pci_bar_count(uint8_t header_type);

// Returns the offset of the expansion ROM BAR of the header type, or 0 if
// it has none
uint8_t pci_rom_offset(uint8_t header_type);

// Returns FALSE for the classes whose BARs PCIDEVS /V does not size, and
// then sets *reason: host bridges (their BARs and command register can
// belong to the memory controller) and USB controllers (the BIOS may use
// them at any time for a USB keyboard, from System Management Mode, which
// turning off the interrupts does not stop)
boolean pci_bar_sizing_allowed(uint8_t class_id, uint8_t subclass_id, char ** reason);

// The kinds of BARs
#define PCI_BAR_NONE        0   // Not implemented
#define PCI_BAR_IO          1
#define PCI_BAR_MEMORY_32   2
#define PCI_BAR_MEMORY_1MB  3   // A 32-bit BAR that must be below 1 MB (PCI 2.1 and older)
#define PCI_BAR_MEMORY_64   4   // Takes this BAR and the next one
#define PCI_BAR_BAD         5   // A reserved type, or a 64-bit BAR without a next BAR

// A decoded BAR
struct pci_bar
{
    uint8_t kind;           // PCI_BAR_
    boolean prefetchable;
    boolean sized;          // FALSE if the size was not read
    uint64_t base;
    uint64_t size;          // In bytes; 0 if not sized
};

// Decodes a BAR from its value and, when sized is TRUE, from what it read
// back after all ones were written to it (mask). A 64-bit BAR has its upper
// half in the next BAR: has_next tells whether there is one, and
// next_value and next_mask are its value and what it read back. Without
// the size, a BAR that reads 0 is taken as not implemented. Returns how
// many BARs the decoded one takes: 2 for a 64-bit BAR, otherwise 1.
uint8_t pci_decode_bar(uint32_t value, uint32_t mask, boolean sized, boolean has_next, uint32_t next_value,
                       uint32_t next_mask, struct pci_bar * bar);

// A decoded expansion ROM BAR
struct pci_rom
{
    boolean present;
    boolean enabled;        // Bit 0: the device decodes the ROM address
    boolean sized;
    uint32_t base;
    uint32_t size;
};

// Decodes the expansion ROM BAR from its value and, when sized is TRUE,
// from what it read back after 0xFFFFF800 was written to it (mask)
void pci_decode_rom(uint32_t value, uint32_t mask, boolean sized, struct pci_rom * rom);

// An address range that a bridge forwards to its secondary bus
struct pci_window
{
    boolean enabled;        // FALSE when the base is above the limit
    boolean wide;           // 32-bit I/O, or 64-bit prefetchable memory
    uint64_t first;
    uint64_t last;
};

// Decodes the I/O window of a PCI-to-PCI bridge: the I/O base and limit
// registers (0x1C, 0x1D) and their upper 16 bits (0x30, 0x32). A window
// is not enabled when its base is above its limit, or when the address
// bits of both registers are 0: a bridge without that window has them
// hardwired to 0, and a window at address 0 would be useless anyway. The
// same goes for the other windows.
void pci_decode_io_window(uint8_t base, uint8_t limit, uint16_t base_upper, uint16_t limit_upper,
                          struct pci_window * window);

// Decodes the memory window of a PCI-to-PCI bridge (0x20, 0x22)
void pci_decode_memory_window(uint16_t base, uint16_t limit, struct pci_window * window);

// Decodes the prefetchable memory window of a PCI-to-PCI bridge (0x24,
// 0x26) and its upper 32 bits (0x28, 0x2C), which are used if it is 64-bit
void pci_decode_prefetchable_window(uint16_t base, uint16_t limit, uint32_t base_upper, uint32_t limit_upper,
                                    struct pci_window * window);

// Decodes a memory (io FALSE) or I/O (io TRUE) window of a CardBus bridge
// from its 32-bit base and limit registers
void pci_decode_cardbus_window(uint32_t base, uint32_t limit, boolean io, struct pci_window * window);

// The texts that the format functions write fit in this size
#define PCI_TEXT_SIZE  256

// Writes the names of the set bits of the command register, separated by
// ", ", or "none"
void pci_format_command(uint16_t command, char text[PCI_TEXT_SIZE]);

// Writes the names of the set bits of the status register and its DEVSEL
// timing, separated by ", "
void pci_format_status(uint16_t status, char text[PCI_TEXT_SIZE]);

// Writes the names of the set bits of the bridge control register of a
// PCI-to-PCI bridge, separated by ", ", or "none"
void pci_format_bridge_control(uint16_t control, char text[PCI_TEXT_SIZE]);

// Returns "INTA#" to "INTD#" for the interrupt pin register, NULL for 0
// (no interrupt) and "an invalid pin" for other values
char * pci_interrupt_pin_name(uint8_t pin);

// Reads the byte at the offset of the configuration space of a function.
// The capability functions read only the bytes of the capabilities that
// they find, since reading other registers can upset some devices.
typedef uint8_t (* pci_config_reader)(void * context, uint8_t offset);

// Problems found in the capability list. The walk stops at them.
#define PCI_CAPABILITY_BAD_POINTER  0x01   // A pointer into the header (below 0x40)
#define PCI_CAPABILITY_LOOP         0x02   // A pointer to a capability seen before

// The most capabilities that fit after the header, at one per dword
#define PCI_CAPABILITIES_MAX  ((PCI_CONFIG_SIZE - PCI_HEADER_SIZE) / 4)

struct pci_capability
{
    uint8_t offset;
    uint8_t id;
};

struct pci_capability_list
{
    uint8_t count;
    uint8_t problems;       // PCI_CAPABILITY_ bits
    uint8_t bad_pointer;    // The pointer of the problem
    struct pci_capability items[PCI_CAPABILITIES_MAX];
};

// Walks the capability list of a function, if bit 4 of its status
// register says that it has one. The list starts at the pointer at 0x34
// (0x14 on a CardBus bridge), and each capability has its ID in its first
// byte and the pointer to the next one in its second; the low two bits of
// the pointers are masked off. The walk stops at a 0 pointer, at a pointer
// below 0x40 and at a capability seen before, so that a broken list cannot
// make it loop.
void pci_walk_capabilities(pci_config_reader read, void * context, struct pci_capability_list * list);

// Returns the name of a capability ID, such as "MSI", or NULL if it is not
// known
char * pci_capability_name(uint8_t id);

// Writes a few details of the capability at the offset, such as the
// version of the PCI Power Management or the device type of PCI Express,
// or an empty text if there are none to show
void pci_capability_details(pci_config_reader read, void * context, uint8_t offset, uint8_t id,
                            char text[PCI_TEXT_SIZE]);

#endif
