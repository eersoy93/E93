/* DESCRIPTION: E93 ISA Plug and Play Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef ISAPNP_H
#define ISAPNP_H

#include <stdint.h>

#include "../libc/boolean.h"
#include "isa_decode.h"

// The ISA Plug and Play protocol, as the Plug and Play ISA Specification
// 1.0a describes it: the initiation key, the serial isolation of the
// cards, the card select numbers (CSNs), and reading the resource data and
// the configuration registers. The scan only reads; isapnp_activate()
// configures and activates a logical device, for a driver that needs a
// card that the BIOS did not activate. Both leave the cards in the Wait
// for Key state.
//
// The code does not do port I/O itself; it calls the functions of a
// struct isapnp_bus. isa.c gives it the real ports, and the host unit
// tests give it simulated cards.

// The fixed ports of the protocol, and the range of the READ_DATA port,
// which the software chooses. The cards decode bits 9-2 of its address,
// and bits 1-0 are 11.
#define ISAPNP_ADDRESS_PORT     0x279
#define ISAPNP_WRITE_DATA_PORT  0xA79
#define ISAPNP_READ_PORT_FIRST  0x203
#define ISAPNP_READ_PORT_LAST   0x3FF

// The card control registers
#define ISAPNP_REG_SET_READ_PORT    0x00
#define ISAPNP_REG_ISOLATION        0x01
#define ISAPNP_REG_CONFIG_CONTROL   0x02
#define ISAPNP_REG_WAKE             0x03
#define ISAPNP_REG_RESOURCE_DATA    0x04
#define ISAPNP_REG_STATUS           0x05
#define ISAPNP_REG_CSN              0x06
#define ISAPNP_REG_LOGICAL_DEVICE   0x07

// The logical device registers
#define ISAPNP_REG_ACTIVATE         0x30
#define ISAPNP_REG_IO_BASE          0x60    // 8 bases of 2 bytes, high byte first
#define ISAPNP_REG_IRQ              0x70    // 2 of 2 bytes: level, type
#define ISAPNP_REG_DMA              0x74    // 2 of 1 byte

// The IRQ type that isapnp_activate() writes: edge-triggered, active high,
// as on the ISA bus
#define ISAPNP_IRQ_TYPE_EDGE_HIGH   0x02

// The bits of the Config Control register. E93 never sets
// ISAPNP_CONTROL_RESET, which would reset the configuration.
#define ISAPNP_CONTROL_RESET        0x01
#define ISAPNP_CONTROL_WAIT_FOR_KEY 0x02
#define ISAPNP_CONTROL_RESET_CSN    0x04

// The bytes of the initiation key, and the first of them
#define ISAPNP_KEY_LENGTH       32
#define ISAPNP_LFSR_SEED        0x6A

// The serial identifier: the vendor ID (4 bytes), the serial number (4
// bytes, little endian) and the checksum, sent as 72 bits from bit 0 of
// byte 0 on
#define ISAPNP_SERIAL_ID_LENGTH 9

// The delays of the isolation, in microseconds: before the first pair of
// reads and after each pair
#define ISAPNP_ISOLATION_DELAY  1000
#define ISAPNP_PAIR_DELAY       250

// How many times the status register is read for each byte of resource
// data, ISAPNP_STATUS_DELAY microseconds apart, before giving up
#define ISAPNP_STATUS_TRIES     200
#define ISAPNP_STATUS_DELAY     10

// The read ports that isapnp_scan() tries at most, at least
// ISAPNP_READ_PORT_SPACING apart
#define ISAPNP_MAX_READ_PORTS   4
#define ISAPNP_READ_PORT_SPACING 0x40

#define ISAPNP_MAX_CARDS        8
#define ISAPNP_MAX_DEVICES      8       // Logical devices of a card that are kept
#define ISAPNP_NAME_SIZE        64
#define ISAPNP_ID_SIZE          8       // "PNP0A03" and the NUL
#define ISAPNP_IO_COUNT         8
#define ISAPNP_IRQ_COUNT        2
#define ISAPNP_DMA_COUNT        2
#define ISAPNP_NO_DMA           4       // DMA channel 4 means none

// The resource data that is read of each card at most
#define ISAPNP_RESOURCE_MAX     2048

// Problems with the resource data (bits)
#define ISAPNP_RESOURCE_NO_END       0x01   // Ended without the end tag
#define ISAPNP_RESOURCE_BAD_LENGTH   0x02   // A tag goes past the end of the data
#define ISAPNP_RESOURCE_BAD_CHECKSUM 0x04   // The checksum of the end tag is wrong
#define ISAPNP_RESOURCE_TOO_MANY     0x08   // More than ISAPNP_MAX_DEVICES logical devices
#define ISAPNP_RESOURCE_TIMEOUT      0x10   // The card did not give the next byte in time
#define ISAPNP_RESOURCE_TOO_LONG     0x20   // More than ISAPNP_RESOURCE_MAX bytes
#define ISAPNP_RESOURCE_ID_MISMATCH  0x40   // The serial identifier differs from the isolated one

// How the scan ended
#define ISAPNP_STATUS_NO_CARDS      0   // No card answered the isolation
#define ISAPNP_STATUS_CARDS         1   // Cards were found
#define ISAPNP_STATUS_NO_READ_PORT  2   // No free read port could be found
#define ISAPNP_STATUS_BAD_CHECKSUM  3   // Only bad checksums: a conflict at each read port

// The port I/O and the delays that the protocol needs
struct isapnp_bus
{
    void (* out)(void * context, uint16_t port, uint8_t value);
    uint8_t (* in)(void * context, uint16_t port);
    void (* delay_us)(void * context, uint32_t microseconds);
    void * context;
};

// A logical device: its IDs from the resource data and its configuration
// registers as the card has them (by the BIOS or as the card started)
struct isapnp_device
{
    char id[ISAPNP_ID_SIZE];
    char compatible_id[ISAPNP_ID_SIZE];     // The first compatible ID, or ""
    char name[ISAPNP_NAME_SIZE];            // Its ANSI identifier string, or ""
    boolean active;
    uint16_t io[ISAPNP_IO_COUNT];           // 0 means not used
    uint8_t irq[ISAPNP_IRQ_COUNT];          // 0 means not used
    uint8_t dma[ISAPNP_DMA_COUNT];          // ISAPNP_NO_DMA means not used
};

struct isapnp_card
{
    uint8_t csn;
    uint8_t serial_id[ISAPNP_SERIAL_ID_LENGTH];
    char vendor_id[ISAPNP_ID_SIZE];
    uint32_t serial_number;
    char name[ISAPNP_NAME_SIZE];            // The card's ANSI identifier string, or ""
    uint8_t pnp_version;                    // BCD, such as 0x10 for 1.0; 0 without the tag
    uint8_t resource_problems;              // ISAPNP_RESOURCE_ bits
    uint32_t resource_length;               // Bytes of resource data read
    uint8_t device_count;                   // Logical devices in the resource data
    struct isapnp_device devices[ISAPNP_MAX_DEVICES];
};

struct isapnp_result
{
    uint8_t status;                 // ISAPNP_STATUS_
    uint16_t read_port;             // The last read port tried, 0 for none
    uint8_t ports_tried;            // Read ports that the isolation was run at
    uint8_t ports_skipped;          // Free read ports skipped as something answered there
    uint8_t checksum_errors;        // Isolations that ended with a bad checksum
    boolean more_cards;             // Cards were left out after ISAPNP_MAX_CARDS
    uint8_t card_count;
    struct isapnp_card cards[ISAPNP_MAX_CARDS];
};

// One step of the LFSR of the initiation key and of the checksum: shifts
// right, with bit 0 XOR bit 1 XOR the input bit going into bit 7
uint8_t isapnp_lfsr_step(uint8_t lfsr, uint8_t bit);

// Writes the 32 bytes of the initiation key
void isapnp_initiation_key(uint8_t key[ISAPNP_KEY_LENGTH]);

// Returns the checksum of the first 8 bytes of a serial identifier
uint8_t isapnp_checksum(const uint8_t serial_id[8]);

// Writes a compressed EISA ID (4 bytes as the card sends them) as three
// letters and four hex digits, such as "PNP0A03". Needs 8 bytes.
void isapnp_decode_id(const uint8_t id[4], char text[ISAPNP_ID_SIZE]);

// Reads the resource data (after the serial identifier) into the card:
// its name and version, and the IDs and names of its logical devices.
// Sets card->resource_problems for what is wrong; what was read before a
// problem is kept.
void isapnp_parse_resources(const uint8_t * data, uint32_t length, struct isapnp_card * card);

// Writes the read ports to try, in order, into ports (at most max): ports
// of the READ_DATA range whose 4-byte block is not in a used range, at
// least ISAPNP_READ_PORT_SPACING apart, so that a card that is not known
// cannot be in the way of all of them. Returns how many it wrote.
uint8_t isapnp_choose_read_ports(const struct isa_port_range * used, uint32_t used_count, uint16_t * ports,
                                 uint8_t max);

// Finds the ISA Plug and Play cards: chooses a read port that avoids the
// used ports, isolates the cards and gives them CSNs from 1, reads their
// resource data (into buffer, of size bytes, which is used again for each
// card) and the configuration of their logical devices, and puts them
// back into the Wait for Key state. A read port where something answers
// before the isolation, or where the isolation gives a bad checksum, is
// left for the next one.
void isapnp_scan(struct isapnp_bus * bus, const struct isa_port_range * used, uint32_t used_count,
                 uint8_t * buffer, uint32_t size, struct isapnp_result * result);

// Configures a logical device (number, from 0) of the card with the CSN
// that isapnp_scan() gave it: its I/O bases, IRQs and DMA channels from
// settings (the io, irq and dma fields), and activates it. The device is
// deactivated while it changes. The cards must be in Wait for Key, and
// are again afterwards.
void isapnp_activate(struct isapnp_bus * bus, uint8_t csn, uint8_t number, const struct isapnp_device * settings);

#endif
