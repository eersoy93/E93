/* DESCRIPTION: E93 IDE Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "../cpu/drvutils.h"
#include "../cpu/gdt.h"
#include "../cpu/isr.h"
#include "../cpu/ports.h"
#include "../cpu/timer.h"
#include "isa.h"
#include "pci.h"
#include "screen.h"

#include "ide.h"

struct IDEChannelRegisters IDEChannels[2];
struct ide_controller IDEController;
struct ide_device IDEDevices[IDE_DEVICE_SLOTS];

uint8_t ide_buffer[2048] = { 0 };

volatile uint8_t ide_irq_invoked = 0;

uint8_t atapi_packet[12] = {0xA8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

uint8_t error_package = 0;

// Read words from a data port into selector:offset.
// ES is switched only inside this single asm statement.
static void ide_insw(uint16_t port, uint16_t selector, uint32_t offset, uint32_t words)
{
    asm volatile("pushw %%es\n\t"
                 "movw %w3, %%es\n\t"
                 "rep insw\n\t"
                 "popw %%es"
                 : "+c"(words), "+D"(offset)
                 : "d"(port), "r"(selector)
                 : "memory");
}

// Write words from selector:offset to a data port.
// DS is switched only inside this single asm statement.
static void ide_outsw(uint16_t port, uint16_t selector, uint32_t offset, uint32_t words)
{
    asm volatile("pushw %%ds\n\t"
                 "movw %w3, %%ds\n\t"
                 "rep outsw\n\t"
                 "popw %%ds"
                 : "+c"(words), "+S"(offset)
                 : "d"(port), "r"(selector)
                 : "memory");
}

static void ide_irq_callback(registers_struct_type * registers);

// Wait until all bits in mask are clear in the status register.
// Returns 0 on success, or 1 on timeout.
static uint8_t ide_wait_status_clear(uint8_t channel, uint8_t mask)
{
    uint32_t ticks_start = timer_get_ticks();

    while (ide_read(channel, ATA_REG_STATUS) & mask)
    {
        if ((uint32_t)(timer_get_ticks() - ticks_start) >= IDE_TIMEOUT_TICKS)
        {
            return 1;
        }
    }

    return 0;
}

// Send the 12-byte ATAPI packet to a data port.
static void ide_send_atapi_packet(uint16_t port)
{
    uint32_t words = 6;
    uint8_t * packet = atapi_packet;

    asm volatile("rep outsw"
                 : "+c"(words), "+S"(packet)
                 : "d"(port)
                 : "memory");
}

// Reads the alternate status register four times, which takes at least
// the 400 ns that a device may need to show its status after a command
// or a drive select. The alternate status register does not acknowledge
// an interrupt, as the status register does.
static void ide_delay_400ns(uint8_t channel)
{
    for (int i = 0; i < 4; i++)
    {
        ide_read(channel, ATA_REG_ALTSTATUS);
    }
}

uint8_t ide_read(uint8_t channel, uint8_t reg)
{
    uint8_t result = 0;

    // The high bytes of the 48-bit registers are read with HOB set
    if (reg > 0x07 && reg < 0x0C)
    {
        ide_write(channel, ATA_REG_CONTROL, ATA_CONTROL_HOB | IDEChannels[channel].nIEN);
    }
    if (reg < 0x08)
    {
        result = port_byte_in(IDEChannels[channel].base + reg - 0x00);
    }
    else if (reg < 0x0C)
    {
        result = port_byte_in(IDEChannels[channel].base + reg - 0x06);
    }
    else if (reg < 0x0E)
    {
        // ctrl is the alternate status register itself (3F6h, 376h or
        // BAR1/BAR3 + 2); the drive address register follows it
        result = port_byte_in(IDEChannels[channel].ctrl + reg - 0x0C);
    }
    else if (reg < 0x16)
    {
        result = port_byte_in(IDEChannels[channel].bmide + reg - 0x0E);
    }
    if (reg > 0x07 && reg < 0x0C)
    {
        ide_write(channel, ATA_REG_CONTROL, IDEChannels[channel].nIEN);
    }

    return result;
}

void ide_write(uint8_t channel, uint8_t reg, uint8_t data)
{
    // Writing a command block register clears HOB; it is set before and
    // cleared after, as for the reads
    if (reg > 0x07 && reg < 0x0C)
    {
        ide_write(channel, ATA_REG_CONTROL, ATA_CONTROL_HOB | IDEChannels[channel].nIEN);
    }
    if (reg < 0x08)
    {
        port_byte_out(IDEChannels[channel].base + reg - 0x00, data);
    }
    else if (reg < 0x0C)
    {
        port_byte_out(IDEChannels[channel].base + reg - 0x06, data);
    }
    else if (reg < 0x0E)
    {
        port_byte_out(IDEChannels[channel].ctrl + reg - 0x0C, data);
    }
    else if (reg < 0x16)
    {
        port_byte_out(IDEChannels[channel].bmide + reg - 0x0E, data);
    }
    if (reg > 0x07 && reg < 0x0C)
    {
        ide_write(channel, ATA_REG_CONTROL, IDEChannels[channel].nIEN);
    }
}

uint8_t ide_polling(uint8_t channel, uint8_t advanced_check)
{
    ide_delay_400ns(channel);

    if (ide_wait_status_clear(channel, ATA_SR_BSY))
    {
        return IDE_ERROR_TIMEOUT;
    }

    if (advanced_check)
    {
        uint8_t state = ide_read(channel, ATA_REG_STATUS);

        if (state & ATA_SR_ERR)
        {
            return 2;
        }

        if (state & ATA_SR_DF)
        {
            return 1;
        }

        if ((state & ATA_SR_DRQ) == 0)
        {
            return 3;
        }
    }

    return 0;
}

uint8_t ide_print_error(uint32_t drive, uint8_t error)
{
    if (error == 0)
    {
        return error;
    }

    printl_color("IDE Error:\n", ERROR_COLOR);

    if (error == 1)
    {
        printl_color("- Device Fault!\n", ERROR_COLOR);
        error = 19;
    }
    else if (error == 2)
    {
        uint8_t status = ide_read(IDEDevices[drive].Channel, ATA_REG_ERROR);
        if (status & ATA_ER_AMNF)
        {
            printl_color("- No Address Mark Found!\n", ERROR_COLOR);
            error = 7;
        }
        if (status & ATA_ER_TK0NF)
        {
            printl_color("- No Media or Media Error!\n", ERROR_COLOR);
            error = 3;
        }
        if (status & ATA_ER_ABRT)
        {
            printl_color("- Command Aborted!\n", ERROR_COLOR);
            error = 20;
        }
        if (status & ATA_ER_MCR)
        {
            printl_color("- No Media or Media Error!\n", ERROR_COLOR);
            error = 3;

        }
        if (status & ATA_ER_IDNF)
        {
            printl_color("- ID mark not Found!\n", ERROR_COLOR);
            error = 21;
        }
        if (status & ATA_ER_MC)
        {
            printl_color("- No Media or Media Error!\n", ERROR_COLOR);
            error = 3;
        }
        if (status & ATA_ER_UNC)
        {
            printl_color("- Uncorrectable Data Error!\n", ERROR_COLOR);
            error = 22;
        }
        if (status & ATA_ER_BBK)
        {
            printl_color("- Bad Sectors!\n", ERROR_COLOR);
            error = 13;
        }
    }
    else if (error == 3)
    {
        printl_color("- Reads Nothing!\n", ERROR_COLOR);
        error = 23;
    }
    else if (error == IDE_ERROR_TIMEOUT)
    {
        printl_color("- Timeout!\n", ERROR_COLOR);
        error = 24;
    }
    else if (error == 4)
    {
        printl_color("- Write Protected!\n", ERROR_COLOR);
        error = 8;
    }

    char ide_device_number_str[12] = { 0 };

    int_to_ascii(drive, ide_device_number_str);

    printl_color("\n", ERROR_COLOR);
    printl_color("- Error at device: ", ERROR_COLOR);
    printl_color(ide_device_number_str, ERROR_COLOR);

    printl_color("\n", ERROR_COLOR);
    printl_color("- Error at channel: ", ERROR_COLOR);
    if (IDEDevices[drive].Channel == 0)
    {
        printl_color("Primary\n", ERROR_COLOR);
    }
    else if (IDEDevices[drive].Channel == 1)
    {
        printl_color("Secondary\n", ERROR_COLOR);
    }
    else
    {
        printl_color("Unknown\n", ERROR_COLOR);
    }

    printl_color("\n", ERROR_COLOR);
    printl_color("- Error at drive: ", ERROR_COLOR);
    if (IDEDevices[drive].Drive == 0)
    {
        printl_color("Master\n", ERROR_COLOR);
    }
    else if (IDEDevices[drive].Drive == 1)
    {
        printl_color("Slave\n", ERROR_COLOR);
    }
    else
    {
        printl_color("Unknown\n", ERROR_COLOR);
    }

    printl_color("\n", ERROR_COLOR);

    return error;
}

// Finds the first PCI IDE controller (class 01h, subclass 01h)
static void ide_find_controller(void)
{
    struct ide_controller * controller = &IDEController;

    controller->pci = FALSE;

    if (!isa_pci_present()
        || !pci_find_class(0x01, 0x01, &controller->bus, &controller->slot, &controller->function))
    {
        return;
    }

    uint8_t bus = controller->bus;
    uint8_t slot = controller->slot;
    uint8_t function = controller->function;
    uint32_t ids = pci_config_read_dword(bus, slot, function, 0x00);

    controller->pci = TRUE;
    controller->vendor_id = (uint16_t) ids;
    controller->device_id = (uint16_t) (ids >> 16);
    controller->prog_if = (uint8_t) (pci_config_read_dword(bus, slot, function, 0x08) >> 8);
    controller->interrupt_line = (uint8_t) pci_config_read_dword(bus, slot, function, 0x3C);

    for (uint8_t i = 0; i < 5; i++)
    {
        controller->bars[i] = pci_config_read_dword(bus, slot, function, (uint8_t) (0x10 + 4 * i));
    }
}

// Returns the I/O port base of an I/O BAR, or 0 if it is not one
static uint16_t ide_io_bar(uint32_t bar)
{
    if (!(bar & 0x01) || (bar & 0xFFFF0000))
    {
        return 0;
    }

    return (uint16_t) (bar & 0xFFFC);
}

// Sets up the ports and the IRQ of a channel: the legacy ones, or in PCI
// native mode the BARs and the interrupt line of the controller
static void ide_setup_channel(uint8_t channel)
{
    struct IDEChannelRegisters * registers = &IDEChannels[channel];
    struct ide_controller * controller = &IDEController;
    uint8_t native_bit = (channel == ATA_PRIMARY) ? IDE_PROG_IF_PRIMARY_NATIVE : IDE_PROG_IF_SECONDARY_NATIVE;

    registers->native = controller->pci && (controller->prog_if & native_bit);
    registers->usable = TRUE;
    registers->bmide = 0;
    registers->nIEN = ATA_CONTROL_NIEN;

    if (registers->native)
    {
        uint16_t base = ide_io_bar(controller->bars[2 * channel]);
        uint16_t control = ide_io_bar(controller->bars[2 * channel + 1]);
        uint8_t line = controller->interrupt_line;

        registers->usable = base != 0 && control != 0;
        registers->base = base;
        registers->ctrl = (control != 0) ? (uint16_t) (control + ATA_NATIVE_CONTROL_OFFSET) : 0;

        // IRQs 0-2 are the timer, the keyboard and the cascade, and 8 is the
        // real-time clock; a PCI device is not on them
        registers->irq = (line >= 3 && line <= 15 && line != 8) ? line : IDE_NO_IRQ;
    }
    else if (channel == ATA_PRIMARY)
    {
        registers->base = ATA_PRIMARY_BASE;
        registers->ctrl = ATA_PRIMARY_CONTROL;
        registers->irq = ATA_PRIMARY_IRQ;
    }
    else
    {
        registers->base = ATA_SECONDARY_BASE;
        registers->ctrl = ATA_SECONDARY_CONTROL;
        registers->irq = ATA_SECONDARY_IRQ;
    }

    // BAR4 has the bus master registers of both channels, 8 ports each
    if (controller->pci)
    {
        uint16_t bus_master = ide_io_bar(controller->bars[4]);

        if (bus_master != 0)
        {
            registers->bmide = (uint16_t) (bus_master + 8 * channel);
        }
    }

    if (registers->usable)
    {
        // No interrupts until a command wants them
        ide_write(channel, ATA_REG_CONTROL, registers->nIEN);

        if (registers->irq != IDE_NO_IRQ)
        {
            register_interrupt_handler((uint8_t) (IRQ0 + registers->irq), ide_irq_callback);
        }
    }
}

// Waits until the status has BSY clear and DRQ or ERR set. Returns the
// status, or 0 on timeout.
static uint8_t ide_wait_data(uint8_t channel)
{
    uint32_t ticks_start = timer_get_ticks();

    while (1)
    {
        uint8_t status = ide_read(channel, ATA_REG_STATUS);

        if (!(status & ATA_SR_BSY) && (status & (ATA_SR_DRQ | ATA_SR_ERR)))
        {
            return status;
        }

        if ((uint32_t) (timer_get_ticks() - ticks_start) >= IDE_TIMEOUT_TICKS)
        {
            return 0;
        }
    }
}

// Sends IDENTIFY DEVICE to a device, and IDENTIFY PACKET DEVICE when its
// signature is that of an ATAPI device, and reads the 256 words. Returns
// FALSE if there is no device that answers.
static boolean ide_identify(uint8_t channel, uint8_t drive, uint16_t words[ATA_IDENTIFY_WORDS], uint16_t * type)
{
    ide_write(channel, ATA_REG_HDDEVSEL, (uint8_t) (0xA0 | (drive << 4)));
    ide_delay_400ns(channel);

    // An ATAPI device leaves its signature in these registers when it
    // aborts IDENTIFY DEVICE; an ATA device does not change them
    ide_write(channel, ATA_REG_SECCOUNT0, 0);
    ide_write(channel, ATA_REG_LBA0, 0);
    ide_write(channel, ATA_REG_LBA1, 0);
    ide_write(channel, ATA_REG_LBA2, 0);

    ide_write(channel, ATA_REG_COMMAND, ATA_CMD_IDENTIFY);
    ide_delay_400ns(channel);

    // 0 is a missing device, FFh a bus that nothing drives
    uint8_t status = ide_read(channel, ATA_REG_STATUS);

    if (status == 0x00 || status == 0xFF)
    {
        return FALSE;
    }

    if (ide_wait_status_clear(channel, ATA_SR_BSY))
    {
        return FALSE;
    }

    uint8_t signature_low = ide_read(channel, ATA_REG_LBA1);
    uint8_t signature_high = ide_read(channel, ATA_REG_LBA2);

    *type = IDE_ATA;

    if ((signature_low == 0x14 && signature_high == 0xEB) || (signature_low == 0x69 && signature_high == 0x96))
    {
        *type = IDE_ATAPI;
        ide_write(channel, ATA_REG_COMMAND, ATA_CMD_IDENTIFY_PACKET);
        ide_delay_400ns(channel);
    }
    else if (signature_low != 0 || signature_high != 0)
    {
        // Another kind of device (such as a SATA device that is not in
        // legacy emulation), or a bus that nothing drives
        return FALSE;
    }

    status = ide_wait_data(channel);

    if (status == 0 || (status & ATA_SR_ERR))
    {
        return FALSE;
    }

    ide_insw(IDEChannels[channel].base, KERNEL_DATA_SELECTOR, (uint32_t) words, ATA_IDENTIFY_WORDS);
    return TRUE;
}

void ide_init(void)
{
    printl_color("Detecting the IDE devices...\n", OUTPUT_COLOR);

    ide_find_controller();

    for (uint8_t channel = 0; channel < 2; channel++)
    {
        ide_setup_channel(channel);
    }

    for (uint8_t slot = 0; slot < IDE_DEVICE_SLOTS; slot++)
    {
        struct ide_device * device = &IDEDevices[slot];
        uint8_t channel = slot / 2;
        uint8_t drive = slot % 2;
        uint16_t type = IDE_ATA;

        device->Reserved = 0;
        device->Channel = channel;
        device->Drive = drive;

        if (!IDEChannels[channel].usable || !ide_identify(channel, drive, device->identify, &type))
        {
            continue;
        }

        ata_identify_decode(device->identify, type == IDE_ATAPI, &device->identity);

        device->Reserved = 1;
        device->Type = type;
        device->Signature = device->identify[0];
        device->Capabilities = device->identify[49];
        device->CommandSets = (uint32_t) device->identify[82] | ((uint32_t) device->identify[83] << 16);
        device->Size = (device->identity.sectors > 0xFFFFFFFFULL) ? 0xFFFFFFFF : (uint32_t) device->identity.sectors;

        for (uint8_t k = 0; k < sizeof(device->Model); k++)
        {
            device->Model[k] = device->identity.model[k];
        }
    }
}

uint8_t ide_ata_access(uint8_t direction, uint8_t drive, uint32_t lba, uint8_t numsects, uint16_t selector, uint32_t edi)
{
    uint8_t lba_mode = 0;
    uint8_t dma = 0;
    uint8_t cmd = 0;
    uint8_t lba_io[6] = { 0 };
    uint32_t channel = IDEDevices[drive].Channel;
    uint32_t slavebit = IDEDevices[drive].Drive;
    uint32_t bus = IDEChannels[channel].base;
    uint32_t words = 256;
    uint16_t cyl = 0;
    uint8_t head = 0;
    uint8_t sector = 0;
    uint8_t error = 0;

    struct ata_identity * identity = &IDEDevices[drive].identity;

    // A sector count of 0 would mean 256 sectors to the device
    if (numsects == 0)
    {
        return 3;
    }

    // Polling, without interrupts
    ide_irq_invoked = 0;
    IDEChannels[channel].nIEN = ATA_CONTROL_NIEN;
    ide_write(channel, ATA_REG_CONTROL, IDEChannels[channel].nIEN);

    // Select the LBA mode: LBA48 for sectors that 28 bits do not reach
    // (the last of them is 0FFFFFFFh), LBA28, or CHS for devices without LBA
    if (identity->lba48 && (uint64_t) lba + numsects > 0x0FFFFFFF)
    {
        lba_mode  = 2;
        lba_io[0] = (lba & 0x000000FF) >> 0;
        lba_io[1] = (lba & 0x0000FF00) >> 8;
        lba_io[2] = (lba & 0x00FF0000) >> 16;
        lba_io[3] = (lba & 0xFF000000) >> 24;
        lba_io[4] = 0;
        lba_io[5] = 0;
        head      = 0;
    }
    else if (identity->lba)
    {
        lba_mode  = 1;
        lba_io[0] = (lba & 0x000000FF) >> 0;
        lba_io[1] = (lba & 0x0000FF00) >> 8;
        lba_io[2] = (lba & 0x00FF0000) >> 16;
        lba_io[3] = 0;
        lba_io[4] = 0;
        lba_io[5] = 0;
        head      = (lba & 0x0F000000) >> 24;
    }
    else
    {
        // The current geometry of the device, or its default one
        uint32_t heads = identity->current_chs ? identity->current_heads : identity->heads;
        uint32_t sectors_per_track = identity->current_chs ? identity->current_sectors_per_track
                                                           : identity->sectors_per_track;

        if (heads == 0 || sectors_per_track == 0)
        {
            return 3;
        }

        lba_mode  = 0;
        sector    = (uint8_t) (lba % sectors_per_track + 1);
        cyl       = (uint16_t) (lba / sectors_per_track / heads);
        lba_io[0] = sector;
        lba_io[1] = (cyl >> 0) & 0xFF;
        lba_io[2] = (cyl >> 8) & 0xFF;
        lba_io[3] = 0;
        lba_io[4] = 0;
        lba_io[5] = 0;
        head      = (uint8_t) (lba / sectors_per_track % heads);
    }

    // Select the drive (bit 6 is LBA), then wait until it is not busy
    if (lba_mode == 0)
    {
        ide_write(channel, ATA_REG_HDDEVSEL, 0xA0 | (slavebit << 4) | head);
    }
    else
    {
        ide_write(channel, ATA_REG_HDDEVSEL, 0xE0 | (slavebit << 4) | head);
    }

    ide_delay_400ns(channel);

    if (ide_wait_status_clear(channel, ATA_SR_BSY))
    {
        return IDE_ERROR_TIMEOUT;
    }

    // Write parameters (LBA48 needs the high bytes first, then the low bytes)
    if (lba_mode == 2)
    {
        ide_write(channel, ATA_REG_SECCOUNT1, 0);
        ide_write(channel, ATA_REG_LBA3, lba_io[3]);
        ide_write(channel, ATA_REG_LBA4, lba_io[4]);
        ide_write(channel, ATA_REG_LBA5, lba_io[5]);
    }
    ide_write(channel, ATA_REG_SECCOUNT0, numsects);
    ide_write(channel, ATA_REG_LBA0, lba_io[0]);
    ide_write(channel, ATA_REG_LBA1, lba_io[1]);
    ide_write(channel, ATA_REG_LBA2, lba_io[2]);

    // Select the command and send to the drive
    if (direction == ATA_READ)
    {
        if (dma)
        {
            cmd = (lba_mode == 2) ? ATA_CMD_READ_DMA_EXT : ATA_CMD_READ_DMA;
        }
        else
        {
            cmd = (lba_mode == 2) ? ATA_CMD_READ_PIO_EXT : ATA_CMD_READ_PIO;
        }
    }
    else
    {
        if (dma)
        {
            cmd = (lba_mode == 2) ? ATA_CMD_WRITE_DMA_EXT : ATA_CMD_WRITE_DMA;
        }
        else
        {
            cmd = (lba_mode == 2) ? ATA_CMD_WRITE_PIO_EXT : ATA_CMD_WRITE_PIO;
        }
    }
    ide_write(channel, ATA_REG_COMMAND, cmd);

    if (dma)
    {
        if (direction == 0)
        {
            // DMA Read
            ide_write(channel, ATA_REG_CONTROL, 0);
        }
        else
        {
            // DMA Write
            ide_write(channel, ATA_REG_CONTROL, 0x8);
        }
    }
    else {
        if (direction == 0)
        {
            // PIO Read
            for (int i = 0; i < numsects; i++)
            {
                if ((error = ide_polling(channel, 1)))
                {
                    return error;
                }
                ide_insw(bus, selector, edi, words);
                edi += (words * 2);
            }
        }
        else
        {
            // PIO Write: each sector when the device asks for it (DRQ)
            for (int i = 0; i < numsects; i++)
            {
                if ((error = ide_polling(channel, 1)))
                {
                    return error;
                }
                ide_outsw(bus, selector, edi, words);
                edi += (words * 2);
            }

            // The device is busy with the last sector, then tells how the
            // write went
            if ((error = ide_polling(channel, 0)))
            {
                return error;
            }

            uint8_t status = ide_read(channel, ATA_REG_STATUS);

            if (status & ATA_SR_ERR)
            {
                return 2;
            }
            if (status & ATA_SR_DF)
            {
                return 1;
            }

            // Write the cache of the device to the media. A device without
            // FLUSH CACHE aborts it, which is not an error of the write.
            ide_write(channel, ATA_REG_COMMAND, (lba_mode == 2) ? ATA_CMD_CACHE_FLUSH_EXT : ATA_CMD_CACHE_FLUSH);

            if ((error = ide_polling(channel, 0)))
            {
                return error;
            }
            if (ide_read(channel, ATA_REG_STATUS) & ATA_SR_DF)
            {
                return 1;
            }
        }
    }

    return 0;
}

uint8_t ide_wait_irq(uint8_t channel)
{
    // Without an IRQ, the end of BSY is what the IRQ would tell
    if (IDEChannels[channel].irq == IDE_NO_IRQ)
    {
        ide_delay_400ns(channel);
        return ide_wait_status_clear(channel, ATA_SR_BSY) ? IDE_ERROR_TIMEOUT : 0;
    }

    uint32_t ticks_start = timer_get_ticks();

    while (!ide_irq_invoked)
    {
        if ((uint32_t)(timer_get_ticks() - ticks_start) >= IDE_TIMEOUT_TICKS)
        {
            return IDE_ERROR_TIMEOUT;
        }

        // Sleep until the next interrupt (the IDE IRQ or the timer)
        asm volatile("hlt");
    }

    ide_irq_invoked = 0;
    return 0;
}

void ide_irq_handler(void)
{
    ide_irq_invoked = 1;
}

static void ide_irq_callback(registers_struct_type * registers)
{
    uint8_t irq = (uint8_t) (registers->interrupt_no - IRQ0);

    // Reading the status register acknowledges the interrupt of the device.
    // A PCI interrupt is level-triggered and shared by both channels in
    // native mode, so it would come again if it were not acknowledged.
    for (uint8_t channel = 0; channel < 2; channel++)
    {
        if (IDEChannels[channel].usable && IDEChannels[channel].irq == irq)
        {
            port_byte_in((uint16_t) (IDEChannels[channel].base + ATA_REG_STATUS));
        }
    }

    ide_irq_handler();
}

uint8_t ide_atapi_read(uint8_t drive, uint32_t lba, uint8_t numsects, uint16_t selector, uint32_t edi)
{
    unsigned int channel  = IDEDevices[drive].Channel;
    unsigned int slavebit = IDEDevices[drive].Drive;
    unsigned int bus      = IDEChannels[channel].base;
    unsigned int words    = 1024;
    uint8_t error         = 0;

    // Enable IRQs
    ide_write(channel, ATA_REG_CONTROL, IDEChannels[channel].nIEN = (ide_irq_invoked = 0x00));

    // Setup SCSI packet
    atapi_packet[0] = ATAPI_CMD_READ;
    atapi_packet[1] = 0x00;
    atapi_packet[2] = (lba >> 24) & 0xFF;
    atapi_packet[3] = (lba >> 16) & 0xFF;
    atapi_packet[4] = (lba >> 8) & 0xFF;
    atapi_packet[5] = (lba >> 0) & 0xFF;
    atapi_packet[6] = 0x00;
    atapi_packet[7] = 0x00;
    atapi_packet[8] = 0x00;
    atapi_packet[9] = numsects;
    atapi_packet[10] = 0x00;
    atapi_packet[11] = 0x00;

    // Select the drive
    ide_write(channel, ATA_REG_HDDEVSEL, slavebit << 4);

    // Delay 400 nanoseconds for select to complete
    ide_delay_400ns(channel);

    // Inform the controller that we use PIO mode
    ide_write(channel, ATA_REG_FEATURES, 0);

    // Tell the controller the size of buffer
    ide_write(channel, ATA_REG_LBA1, (words * 2) & 0xFF);
    ide_write(channel, ATA_REG_LBA2, (words * 2) >> 8);

    // Send the packet command
    ide_write(channel, ATA_REG_COMMAND, ATA_CMD_PACKET);

    // Wait for the drive to be ready
    if ((error = ide_polling(channel, 1)))
    {
        return error;
    }

    // Send the packet data
    ide_send_atapi_packet(bus);

    // Receive data
    for (int i = 0; i < numsects; i++)
    {
        if ((error = ide_wait_irq(channel)))
        {
            return error;
        }
        if ((error = ide_polling(channel, 1)))
        {
            return error;
        }
        ide_insw(bus, selector, edi, words);
        edi += (words * 2);
    }

    // Waiting for an IRQ
    if ((error = ide_wait_irq(channel)))
    {
        return error;
    }

    // Waiting for BSY and DRQ to clear
    if (ide_wait_status_clear(channel, ATA_SR_BSY | ATA_SR_DRQ))
    {
        return IDE_ERROR_TIMEOUT;
    }

    return 0;
}

// One try of READ CAPACITY (10), which sends 8 bytes back
static uint8_t ide_atapi_capacity_once(uint8_t drive, uint16_t selector, uint32_t edi)
{
    unsigned int channel  = IDEDevices[drive].Channel;
    unsigned int slavebit = IDEDevices[drive].Drive;
    unsigned int bus      = IDEChannels[channel].base;
    uint8_t error         = 0;

    // Enable IRQs
    ide_write(channel, ATA_REG_CONTROL, IDEChannels[channel].nIEN = (ide_irq_invoked = 0x00));

    for (int i = 0; i < 12; i++)
    {
        atapi_packet[i] = 0;
    }
    atapi_packet[0] = ATAPI_CMD_READ_CAPACITY;

    ide_write(channel, ATA_REG_HDDEVSEL, slavebit << 4);
    ide_delay_400ns(channel);

    // PIO, and 8 bytes at most in one data block
    ide_write(channel, ATA_REG_FEATURES, 0);
    ide_write(channel, ATA_REG_LBA1, 8);
    ide_write(channel, ATA_REG_LBA2, 0);
    ide_write(channel, ATA_REG_COMMAND, ATA_CMD_PACKET);

    if ((error = ide_polling(channel, 1)))
    {
        return error;
    }

    ide_send_atapi_packet(bus);

    if ((error = ide_wait_irq(channel)))
    {
        return error;
    }
    if ((error = ide_polling(channel, 1)))
    {
        return error;
    }
    ide_insw(bus, selector, edi, 4);

    // The interrupt and the status at the end of the command
    if ((error = ide_wait_irq(channel)))
    {
        return error;
    }
    if (ide_wait_status_clear(channel, ATA_SR_BSY | ATA_SR_DRQ))
    {
        return IDE_ERROR_TIMEOUT;
    }

    return 0;
}

uint8_t ide_atapi_read_capacity(uint8_t drive, uint16_t selector, uint32_t edi)
{
    uint8_t error = ide_atapi_capacity_once(drive, selector, edi);

    // The first command after a reset or a new disc may only report it
    if (error != 0)
    {
        error = ide_atapi_capacity_once(drive, selector, edi);
    }

    return error;
}

void ide_read_sectors(uint8_t drive, uint8_t numsects, uint32_t lba, uint16_t es, uint32_t edi)
{
    if (drive > 3 || IDEDevices[drive].Reserved == 0)  // Check if the drive presents
    {
        error_package = 1;
    }
    else if (((lba + numsects) > IDEDevices[drive].Size) && (IDEDevices[drive].Type == IDE_ATA))  // Check if inputs are valid
    {
        error_package = 2;
    }
    else  // Read in PIO mode through polling an IRQs
    {
        uint8_t error = 0;
        if (IDEDevices[drive].Type == IDE_ATA)
        {
            error = ide_ata_access(ATA_READ, drive, lba, numsects, es, edi);
        }
        else if (IDEDevices[drive].Type == IDE_ATAPI)
        {
            for (int i = 0; i < numsects; i++)
            {
                error = ide_atapi_read(drive, lba + i, 1, es, edi + (i * 2048));
                if (error)
                {
                    break;
                }
            }
        }
        error_package = ide_print_error(drive, error);
    }
}

void ide_write_sectors(uint8_t drive, uint8_t numsects, uint32_t lba, uint16_t es, uint32_t edi)
{
    if (drive > 3 || IDEDevices[drive].Reserved == 0)  // Check if the drive presents
    {
        error_package = 1;
    }
    else if (((lba + numsects) > IDEDevices[drive].Size) && (IDEDevices[drive].Type == IDE_ATA))  // Check if inputs are valid
    {
        error_package = 2;
    }
    else  // Write in PIO mode through polling an IRQs
    {
        uint8_t error = 0;
        if (IDEDevices[drive].Type == IDE_ATA)
        {
            error = ide_ata_access(ATA_WRITE, drive, lba, numsects, es, edi);
        }
        else if (IDEDevices[drive].Type == IDE_ATAPI)
        {
            error = 4;  // Write-protected
        }
        error_package = ide_print_error(drive, error);
    }
}

void ide_atapi_eject(uint8_t drive)
{
    if (drive > 3 || IDEDevices[drive].Reserved == 0)  // Check if the drive presents
    {
        error_package = 1;
        return;
    }

    uint32_t channel = IDEDevices[drive].Channel;
    uint32_t slavebit = IDEDevices[drive].Drive;
    uint32_t bus = IDEChannels[channel].base;
    uint32_t words = 2048;
    uint8_t error = 0;

    ide_irq_invoked = 0;

    if (IDEDevices[drive].Type == IDE_ATA)  // Check the drive isn't ATAPI
    {
        error_package = 20;
    }
    else {  // Eject the drive
        // Enable IRQs
        ide_write(channel, ATA_REG_CONTROL, IDEChannels[channel].nIEN = (ide_irq_invoked = 0x00));

        // Select SCSI packet
        atapi_packet[0] = ATAPI_CMD_EJECT;
        atapi_packet[1] = 0x00;
        atapi_packet[2] = 0x00;
        atapi_packet[3] = 0x00;
        atapi_packet[4] = 0x02;
        atapi_packet[5] = 0x00;
        atapi_packet[6] = 0x00;
        atapi_packet[7] = 0x00;
        atapi_packet[8] = 0x00;
        atapi_packet[9] = 0x00;
        atapi_packet[10] = 0x00;
        atapi_packet[11] = 0x00;

        // Select the drive
        ide_write(channel, ATA_REG_HDDEVSEL, slavebit << 4);

        // Delay 400 nanoseconds for select to complete
        ide_delay_400ns(channel);

        // Send the packet command
        ide_write(channel, ATA_REG_COMMAND, ATA_CMD_PACKET);

        if ((error = ide_polling(channel, 1)))  // Waiting the driver to finish or invoke an error
        {
            error_package = error;
        }
        else {  // Send the packet data
            ide_send_atapi_packet(bus);
            if ((error = ide_wait_irq(channel)) == 0)
            {
                error = ide_polling(channel, 1);
                if ((error == 3))
                {
                    error = 0;
                }
            }
        }

        error_package = ide_print_error(drive, error);

        UNUSED(words);
    }
}

char * ide_position_name(uint8_t slot)
{
    static char * names[IDE_DEVICE_SLOTS] = { "Primary master", "Primary slave", "Secondary master",
                                              "Secondary slave" };

    return (slot < IDE_DEVICE_SLOTS) ? names[slot] : "Unknown";
}
