/* DESCRIPTION: E93 IDE Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef IDE_H
#define IDE_H

#include <stdint.h>

#include "../cpu/timer.h"
#include "../libc/boolean.h"
#include "ata_identify.h"

// ATA Command Registers

#define ATA_CMD_READ_PIO          0x20
#define ATA_CMD_READ_PIO_EXT      0x24
#define ATA_CMD_READ_DMA          0xC8
#define ATA_CMD_READ_DMA_EXT      0x25
#define ATA_CMD_WRITE_PIO         0x30
#define ATA_CMD_WRITE_PIO_EXT     0x34
#define ATA_CMD_WRITE_DMA         0xCA
#define ATA_CMD_WRITE_DMA_EXT     0x35
#define ATA_CMD_CACHE_FLUSH       0xE7
#define ATA_CMD_CACHE_FLUSH_EXT   0xEA
#define ATA_CMD_PACKET            0xA0
#define ATA_CMD_IDENTIFY_PACKET   0xA1
#define ATA_CMD_IDENTIFY          0xEC

#define ATAPI_CMD_READ            0xA8
#define ATAPI_CMD_EJECT           0x1B
#define ATAPI_CMD_READ_CAPACITY   0x25

// Timeout for waiting on the drive (5 seconds), in timer ticks
#define IDE_TIMEOUT_TICKS         (TIMER_FREQUENCY * 5)

// Driver error code returned when the drive does not answer in time
#define IDE_ERROR_TIMEOUT         5

#define IDE_ATA                   0x00
#define IDE_ATAPI                 0x01

#define ATA_MASTER                0x00
#define ATA_SLAVE                 0x01

#define ATA_PRIMARY               0x00
#define ATA_SECONDARY             0x01

#define ATA_READ                  0x00
#define ATA_WRITE                 0x01

#define ATA_REG_DATA              0x00
#define ATA_REG_ERROR             0x01
#define ATA_REG_FEATURES          0x01
#define ATA_REG_SECCOUNT0         0x02
#define ATA_REG_LBA0              0x03
#define ATA_REG_LBA1              0x04
#define ATA_REG_LBA2              0x05
#define ATA_REG_HDDEVSEL          0x06
#define ATA_REG_COMMAND           0x07
#define ATA_REG_STATUS            0x07
#define ATA_REG_SECCOUNT1         0x08
#define ATA_REG_LBA3              0x09
#define ATA_REG_LBA4              0x0A
#define ATA_REG_LBA5              0x0B
#define ATA_REG_CONTROL           0x0C
#define ATA_REG_ALTSTATUS         0x0C
#define ATA_REG_DEVADDRESS        0x0D

// ATA Error Registers
#define ATA_ER_BBK                0x80
#define ATA_ER_UNC                0x40
#define ATA_ER_MC                 0x20
#define ATA_ER_IDNF               0x10
#define ATA_ER_MCR                0x08
#define ATA_ER_ABRT               0x04
#define ATA_ER_TK0NF              0x02
#define ATA_ER_AMNF               0x01

// ATA Status Registers
#define ATA_SR_BSY                0x80
#define ATA_SR_DRDY               0x40
#define ATA_SR_DF                 0x20
#define ATA_SR_DSC                0x10
#define ATA_SR_DRQ                0x08
#define ATA_SR_CORR               0x04
#define ATA_SR_IDX                0x02
#define ATA_SR_ERR                0x01

// The device control register (ATA_REG_CONTROL)
#define ATA_CONTROL_NIEN          0x02   // No interrupts from the device
#define ATA_CONTROL_SRST          0x04   // Software reset of both devices
#define ATA_CONTROL_HOB           0x80   // Read the high bytes of the 48-bit registers

// The ports of the legacy (compatibility mode) channels: the command
// block, the device control / alternate status register and the IRQ
#define ATA_PRIMARY_BASE          0x1F0
#define ATA_PRIMARY_CONTROL       0x3F6
#define ATA_PRIMARY_IRQ           14
#define ATA_SECONDARY_BASE        0x170
#define ATA_SECONDARY_CONTROL     0x376
#define ATA_SECONDARY_IRQ         15

// In PCI native mode, BAR1 and BAR3 point to 4 ports; the device control
// register is the third of them
#define ATA_NATIVE_CONTROL_OFFSET 2

// The programming interface of a PCI IDE controller (class 01h, subclass 01h)
#define IDE_PROG_IF_PRIMARY_NATIVE      0x01
#define IDE_PROG_IF_PRIMARY_SWITCHABLE  0x02
#define IDE_PROG_IF_SECONDARY_NATIVE    0x04
#define IDE_PROG_IF_SECONDARY_SWITCHABLE 0x08
#define IDE_PROG_IF_BUS_MASTER          0x80

#define IDE_NO_IRQ                0xFF

// The device slots: IDEDevices[channel * 2 + drive]
#define IDE_DEVICE_SLOTS          4

// IDE Channel Register Struct
struct IDEChannelRegisters {
   uint16_t base;     // The command block (8 ports): data ... status/command
   uint16_t ctrl;     // The device control (write) / alternate status (read)
                      // register: 3F6h, 376h, or BAR1/BAR3 + 2 in native mode
   uint16_t bmide;    // The 8 bus master IDE registers of the channel, or 0
   uint8_t  nIEN;     // 0 or ATA_CONTROL_NIEN, as last written to ctrl
   uint8_t  irq;      // The IRQ of the channel, or IDE_NO_IRQ
   boolean  native;   // PCI native mode: the ports and the IRQ are the PCI function's
   boolean  usable;   // The channel has ports (a native channel needs its BARs)
};

extern struct IDEChannelRegisters IDEChannels[2];

// The PCI IDE controller, if one was found (the first of class 01h,
// subclass 01h). Without one, the channels are at the legacy ports.
struct ide_controller {
   boolean  pci;
   uint8_t  bus;
   uint8_t  slot;
   uint8_t  function;
   uint16_t vendor_id;
   uint16_t device_id;
   uint8_t  prog_if;          // IDE_PROG_IF_*
   uint8_t  interrupt_line;   // The IRQ of native mode (PCI register 3Ch)
   uint32_t bars[5];          // BAR0-BAR4, as read
};

extern struct ide_controller IDEController;

// IDE Device Information Struct
struct ide_device {
   uint8_t  Reserved;       // 1 if the slot has a device
   uint8_t  Channel;        // ATA_PRIMARY or ATA_SECONDARY
   uint8_t  Drive;          // ATA_MASTER or ATA_SLAVE
   uint16_t Type;           // IDE_ATA or IDE_ATAPI
   uint16_t Signature;      // IDENTIFY word 0
   uint16_t Capabilities;   // IDENTIFY word 49
   uint32_t CommandSets;    // IDENTIFY words 82-83
   uint32_t Size;           // The sectors that a 32-bit LBA reaches (identity.sectors, at most FFFFFFFFh)
   char     Model[41];      // identity.model
   // The 256 words of IDENTIFY DEVICE (ATA) or IDENTIFY PACKET DEVICE
   // (ATAPI) as the device gave them, and what ata_identify_decode() made
   // of them: the capacity, the geometry, the sector sizes, ...
   uint16_t identify[ATA_IDENTIFY_WORDS];
   struct ata_identity identity;
};

extern struct ide_device IDEDevices[IDE_DEVICE_SLOTS];

// IDE Variables

extern uint8_t ide_buffer[2048];

extern volatile uint8_t ide_irq_invoked;

extern uint8_t atapi_packet[12];

extern uint8_t error_package;

// IDE Functions

uint8_t ide_read(uint8_t channel, uint8_t reg);
void ide_write(uint8_t channel, uint8_t reg, uint8_t data);

uint8_t ide_polling(uint8_t channel, uint8_t advanced_check);

uint8_t ide_print_error(uint32_t drive, uint8_t error);

// Finds the PCI IDE controller, sets up the channels, and sends IDENTIFY
// DEVICE (or IDENTIFY PACKET DEVICE) to each of the four devices
void ide_init(void);

uint8_t ide_ata_access(uint8_t direction, uint8_t drive, uint32_t lba, uint8_t numsects, uint16_t selector, uint32_t edi);

// Waits for the IRQ of the channel, or on a channel without an IRQ for BSY
// to clear. Returns 0, or IDE_ERROR_TIMEOUT.
uint8_t ide_wait_irq(uint8_t channel);
void ide_irq_handler(void);

uint8_t ide_atapi_read(uint8_t drive, uint32_t lba, uint8_t numsects, uint16_t selector, uint32_t edi);
// READ CAPACITY (10): writes its 8 bytes to selector:edi
uint8_t ide_atapi_read_capacity(uint8_t drive, uint16_t selector, uint32_t edi);

void ide_read_sectors(uint8_t drive, uint8_t numsects, uint32_t lba, uint16_t es, uint32_t edi);
void ide_write_sectors(uint8_t drive, uint8_t numsects, uint32_t lba, uint16_t es, uint32_t edi);
void ide_atapi_eject(uint8_t drive);

// Returns "Primary master", "Primary slave", "Secondary master" or
// "Secondary slave" for a device slot
char * ide_position_name(uint8_t slot);

#endif