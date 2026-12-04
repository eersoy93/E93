/* DESCRIPTION: E93 ISA Bus Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "isa.h"

#include "../cpu/cpu_decode.h"
#include "../cpu/ports.h"
#include "../cpu/timer.h"
#include "../libc/video.h"
#include "ide.h"
#include "pci.h"
#include "sb16.h"
#include "serial.h"

#include <stddef.h>

// The BIOS data area: the base ports of LPT1-LPT3 that the BIOS found, and
// the equipment word (the ports of COM1-COM4, BDA_COM_PORTS, are in
// serial.h)
#define BDA_LPT_PORTS       0x408
#define BDA_EQUIPMENT       0x410

// The EISA BIOS has "EISA" at this address of its ROM
#define EISA_SIGNATURE      0xFFFD9

// The CMOS index and data ports and registers. Bit 7 of the index is the
// NMI mask; E93 writes it as 0, as the BIOS leaves it.
#define CMOS_INDEX          0x70
#define CMOS_DATA           0x71
#define CMOS_STATUS_D       0x0D
#define CMOS_FLOPPY_TYPES   0x10

// The floppy disk controller: main status register and data FIFO
#define FDC_MSR             0x3F4
#define FDC_FIFO            0x3F5
#define FDC_MSR_RQM         0x80    // Ready for a byte
#define FDC_MSR_DIO         0x40    // The byte goes to the CPU
#define FDC_VERSION         0x10

// Bounds of the waits of the probes: tries, each after a short delay
#define WAIT_TRIES          100
#define WAIT_DELAY_US       10

// The ports that the probes keep away from: those of the devices found so
// far, and those of the parts that are not listed
#define MAX_RESERVED        64

static struct isa_scan_result scan_result;
static boolean scan_done = FALSE;
static struct isa_port_range reserved[MAX_RESERVED];
static uint32_t reserved_count;
static uint8_t pnp_buffer[ISAPNP_RESOURCE_MAX];

// The PIT clocks in a microsecond, as a fraction
#define PIT_CLOCKS(microseconds)  (((microseconds) * (CPU_PIT_FREQUENCY / 1000) + 999) / 1000)

void isa_delay_us(uint32_t microseconds)
{
    while (microseconds > 0)
    {
        // Each countdown lasts at most 65536 clocks (about 55 ms)
        uint32_t part = (microseconds > 50000) ? 50000 : microseconds;
        uint32_t clocks = PIT_CLOCKS(part);
        uint8_t port_61 = pit2_countdown_start();

        // Bounded too, in case channel 2 does not count
        for (uint32_t i = 0; i < 4000000; i++)
        {
            uint16_t elapsed = (uint16_t) (0 - pit2_countdown_read());

            if (pit2_countdown_ended() || elapsed >= clocks)
            {
                break;
            }
        }

        pit2_countdown_stop(port_61);
        microseconds -= part;
    }
}

// Disables the interrupts and returns EFLAGS as it was
static uint32_t interrupts_off(void)
{
    uint32_t eflags;

    asm volatile("pushfl\n\tpopl %0\n\tcli" : "=r"(eflags) : : "memory");
    return eflags;
}

static void interrupts_restore(uint32_t eflags)
{
    if (eflags & 0x200)
    {
        asm volatile("sti" : : : "memory");
    }
}

static uint8_t cmos_read(uint8_t reg)
{
    uint32_t eflags = interrupts_off();

    port_byte_out(CMOS_INDEX, reg);
    uint8_t value = port_byte_in(CMOS_DATA);

    // Status register D is where the BIOS leaves the index
    port_byte_out(CMOS_INDEX, CMOS_STATUS_D);
    interrupts_restore(eflags);
    return value;
}

// Reads a word of physical memory. The BIOS data area is in the first
// page, which GCC would take as a null pointer, so the read is in asm.
static uint16_t read_word(uint32_t address)
{
    uint16_t value;

    asm volatile("movw (%1), %0" : "=r"(value) : "r"(address) : "memory");
    return value;
}

// Bounded string helpers for the fixed-size texts of the result

static void text_copy(char * text, uint32_t size, const char * source)
{
    uint32_t i = 0;

    while (source[i] != '\0' && i < size - 1)
    {
        text[i] = source[i];
        i++;
    }

    text[i] = '\0';
}

static void text_append(char * text, uint32_t size, const char * source)
{
    uint32_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    text_copy(text + length, size - length, source);
}

static void text_append_hex(char * text, uint32_t size, uint32_t value, uint8_t digits)
{
    char hex[9];

    isa_format_hex(value, digits, hex);
    text_append(text, size, hex);
}

static void text_append_number(char * text, uint32_t size, uint32_t value)
{
    char digits[11];
    uint8_t count = 0;

    do
    {
        digits[count++] = (char) ('0' + value % 10);
        value /= 10;
    } while (value != 0);

    char reversed[11];

    for (uint8_t i = 0; i < count; i++)
    {
        reversed[i] = digits[count - 1 - i];
    }

    reversed[count] = '\0';
    text_append(text, size, reversed);
}

static void reserve(uint16_t first, uint16_t last)
{
    if (reserved_count < MAX_RESERVED)
    {
        reserved[reserved_count].first = first;
        reserved[reserved_count].last = last;
        reserved_count++;
    }
}

// Returns TRUE if a port of the range is reserved: a probe there is skipped
static boolean ports_used(uint16_t first, uint16_t last)
{
    return isa_range_in_list(first, last, reserved, reserved_count);
}

static struct isa_device * add_device(uint16_t first, uint16_t last, uint8_t irq, uint8_t dma, const char * name)
{
    reserve(first, last);

    if (scan_result.device_count == ISA_MAX_DEVICES)
    {
        return NULL;
    }

    struct isa_device * device = &scan_result.devices[scan_result.device_count++];

    device->range_count = 1;
    device->ranges[0].first = first;
    device->ranges[0].last = last;
    device->ranges[1].first = 0;
    device->ranges[1].last = 0;
    device->irq = irq;
    device->dma = dma;
    text_copy(device->name, ISA_NAME_SIZE, name);
    device->details[0] = '\0';
    return device;
}

static void set_details(struct isa_device * device, const char * details)
{
    if (device != NULL)
    {
        text_copy(device->details, ISA_DETAILS_SIZE, details);
    }
}

// The bus

boolean isa_pci_present(void)
{
    uint32_t eflags = interrupts_off();
    uint32_t saved = port_dword_in(0xCF8);

    // Only mechanism 1 keeps bit 31 and the address bits that are written
    port_dword_out(0xCF8, 0x80000000);
    uint32_t value = port_dword_in(0xCF8);

    port_dword_out(0xCF8, saved);
    interrupts_restore(eflags);
    return value == 0x80000000;
}

static void detect_bus(struct isa_bus_info * bus)
{
    bus->pci = isa_pci_present();
    bus->bridge = FALSE;

    const char * signature = (const char *) EISA_SIGNATURE;

    bus->eisa = signature[0] == 'E' && signature[1] == 'I' && signature[2] == 'S' && signature[3] == 'A';

    if (!bus->pci)
    {
        return;
    }

    for (uint32_t bus_number = 0; bus_number < 256; bus_number++)
    {
        for (uint8_t slot = 0; slot < 32; slot++)
        {
            if (pci_config_read_word((uint8_t) bus_number, slot, 0, 0) == 0xFFFF)
            {
                continue;
            }

            uint8_t functions = (pci_config_read_word((uint8_t) bus_number, slot, 0, 0x0E) & 0x80) ? 8 : 1;

            for (uint8_t function = 0; function < functions; function++)
            {
                uint16_t vendor_id = pci_config_read_word((uint8_t) bus_number, slot, function, 0);

                if (vendor_id == 0xFFFF)
                {
                    continue;
                }

                // Class 0x06 (bridge), subclass 0x01 (ISA) or 0x02 (EISA)
                uint16_t class_code = pci_config_read_word((uint8_t) bus_number, slot, function, 0x0A);

                if (class_code == 0x0601 || class_code == 0x0602)
                {
                    bus->bridge = TRUE;
                    bus->bridge_subclass = (uint8_t) (class_code & 0xFF);
                    bus->bridge_bus = (uint8_t) bus_number;
                    bus->bridge_slot = slot;
                    bus->bridge_function = function;
                    bus->bridge_vendor_id = vendor_id;
                    bus->bridge_device_id = pci_config_read_word((uint8_t) bus_number, slot, function, 2);
                    return;
                }
            }
        }
    }
}

// The parts of the motherboard, which are never ISA cards: the DMA
// controllers and page registers, the interrupt controllers, the timer,
// the keyboard controller with the PC speaker port, and the real-time
// clock. They are not listed or probed.

static void reserve_system_ports(void)
{
    static const struct isa_port_range system_ports[] = {
        { 0x000, 0x00F },   // DMA controller 1
        { 0x020, 0x021 },   // Interrupt controller 1
        { 0x040, 0x043 },   // Timer
        { 0x060, 0x064 },   // Keyboard controller and PC speaker
        { 0x070, 0x071 },   // Real-time clock and CMOS
        { 0x080, 0x08F },   // DMA page registers
        { 0x0A0, 0x0A1 },   // Interrupt controller 2
        { 0x0C0, 0x0DF },   // DMA controller 2
    };

    for (uint32_t i = 0; i < sizeof(system_ports) / sizeof(system_ports[0]); i++)
    {
        reserve(system_ports[i].first, system_ports[i].last);
    }
}

// The interfaces of the PC that are on the motherboard or on its
// multi-I/O card and cannot be told from a card in a slot: the IDE
// channels, the floppy disk controller, and the serial and parallel ports
// (the standard ones, and those in the tables of the BIOS). They are not
// listed or probed either.
static void reserve_interface_ports(void)
{
    static const struct isa_port_range interface_ports[] = {
        { ATA_PRIMARY_BASE, ATA_PRIMARY_BASE + 7 },
        { ATA_PRIMARY_CONTROL, ATA_PRIMARY_CONTROL },
        { ATA_SECONDARY_BASE, ATA_SECONDARY_BASE + 7 },
        { ATA_SECONDARY_CONTROL, ATA_SECONDARY_CONTROL },
        { 0x3F0, 0x3F7 },   // Floppy disk controller
        { 0x3F8, 0x3FF },   // COM1
        { 0x2F8, 0x2FF },   // COM2
        { 0x3E8, 0x3EF },   // COM3
        { 0x2E8, 0x2EF },   // COM4
        { 0x378, 0x37F },   // LPT1
        { 0x278, 0x27F },   // LPT2
        { 0x3BC, 0x3BE },   // The parallel port of MDA cards
    };

    for (uint32_t i = 0; i < sizeof(interface_ports) / sizeof(interface_ports[0]); i++)
    {
        reserve(interface_ports[i].first, interface_ports[i].last);
    }

    // The BIOS may have found serial and parallel ports at other bases
    for (uint8_t i = 0; i < 4; i++)
    {
        uint16_t base = read_word(BDA_COM_PORTS + 2 * i);

        if (base != 0 && base <= 0xFFF8)
        {
            reserve(base, (uint16_t) (base + 7));
        }
    }

    for (uint8_t i = 0; i < 3; i++)
    {
        uint16_t base = read_word(BDA_LPT_PORTS + 2 * i);

        if (base != 0 && base <= 0xFFF8)
        {
            reserve(base, (uint16_t) (base + 7));
        }
    }
}

// The video card is not listed: a VGA cannot be told to be an ISA card,
// and the others are known from the BIOS
static void reserve_video(void)
{
    switch (get_video_type())
    {
        case VIDEO_TYPE_VGA:
        case VIDEO_TYPE_EGA:
            reserve(0x3C0, 0x3DF);
            break;
        case VIDEO_TYPE_VGA_MONO:
            reserve(0x3B0, 0x3DF);  // The monochrome ports too
            break;
        case VIDEO_TYPE_EGA_MONO:
            reserve(0x3B0, 0x3CF);
            break;
        case VIDEO_TYPE_CGA:
        case VIDEO_TYPE_OLIVETTI:
            reserve(0x3D0, 0x3DF);
            break;
        case VIDEO_TYPE_MCGA:
        case VIDEO_TYPE_MCGA_MONO:
            reserve(0x3C6, 0x3C9);  // The DAC
            reserve(0x3D0, 0x3DF);
            break;
        case VIDEO_TYPE_MDA:
        case VIDEO_TYPE_HERCULES:
        case VIDEO_TYPE_HERCULES_INCOLOR:
            reserve(0x3B0, 0x3BF);
            break;
        default:
            break;
    }
}

// The floppy disk controller

// Waits until the main status register has the RQM and DIO bits as
// wanted; returns FALSE after the time is up
static boolean fdc_wait(uint8_t wanted)
{
    for (uint16_t i = 0; i < 10 * WAIT_TRIES; i++)
    {
        if ((port_byte_in(FDC_MSR) & (FDC_MSR_RQM | FDC_MSR_DIO)) == wanted)
        {
            return TRUE;
        }

        isa_delay_us(WAIT_DELAY_US);
    }

    return FALSE;
}

boolean isa_probe_floppy(struct isa_floppy_info * info)
{
    struct isa_equipment equipment;

    isa_decode_equipment(read_word(BDA_EQUIPMENT), &equipment);
    info->present = FALSE;
    info->version = 0;
    info->cmos_types = cmos_read(CMOS_FLOPPY_TYPES);
    info->bios_drives = equipment.floppy_drives;

    // 0xFF: nothing at the port. Otherwise the controller must be waiting
    // for a command; one that is busy or in reset is left alone.
    if (port_byte_in(FDC_MSR) == 0xFF || !fdc_wait(FDC_MSR_RQM))
    {
        return FALSE;
    }

    port_byte_out(FDC_FIFO, FDC_VERSION);

    if (!fdc_wait(FDC_MSR_RQM | FDC_MSR_DIO))
    {
        return FALSE;
    }

    info->version = port_byte_in(FDC_FIFO);
    info->present = TRUE;

    // VERSION has one result byte; take any others that a strange
    // controller gives, so that it waits for a command again
    for (uint8_t i = 0; i < 16 && fdc_wait(FDC_MSR_RQM | FDC_MSR_DIO); i++)
    {
        port_byte_in(FDC_FIFO);
    }

    return TRUE;
}

// The game port

static void add_game_port(void)
{
    if (ports_used(0x201, 0x201))
    {
        return;
    }

    uint8_t value = port_byte_in(0x201);
    boolean joystick = FALSE;

    if (value == 0xFF)
    {
        // A write starts the timers of the axes; they end soon with a
        // joystick, and never without one
        port_byte_out(0x201, 0);

        for (uint16_t i = 0; i < WAIT_TRIES && !joystick; i++)
        {
            isa_delay_us(100);
            joystick = (port_byte_in(0x201) & 0x0F) != 0x0F;
        }

        // A game port without a joystick looks like no port (FF)
        if (!joystick)
        {
            return;
        }
    }

    set_details(add_device(0x200, 0x207, ISA_NONE, ISA_NONE, "Game port"),
                joystick ? "joystick answers" : "");
}

// AdLib (OPL2 or OPL3 FM synthesizer)

static void opl_write(uint8_t reg, uint8_t value)
{
    // The OPL2 needs 3.3 us after the index and 23 us after the data
    port_byte_out(0x388, reg);
    isa_delay_us(4);
    port_byte_out(0x389, value);
    isa_delay_us(25);
}

static void add_adlib(void)
{
    if (ports_used(0x388, 0x389) || port_byte_in(0x388) == 0xFF)
    {
        return;
    }

    // Stop both timers and clear their flags, then run timer 1 from 0xFF:
    // it ends after 80 us and sets bits 7 and 6 of the status
    opl_write(0x04, 0x60);
    opl_write(0x04, 0x80);
    uint8_t before = port_byte_in(0x388);
    opl_write(0x02, 0xFF);
    opl_write(0x04, 0x21);
    isa_delay_us(100);
    uint8_t after = port_byte_in(0x388);
    opl_write(0x04, 0x60);
    opl_write(0x04, 0x80);

    if ((before & 0xE0) != 0x00 || (after & 0xE0) != 0xC0)
    {
        return;
    }

    // Bits 2-1 of the status read 1 on a real OPL2 and 0 on the OPL3; as
    // some compatible chips (and QEMU's OPL2) read them 0 too, 0 only
    // means that it may be an OPL3
    boolean opl2 = (before & 0x06) == 0x06;

    set_details(add_device(0x388, opl2 ? 0x389 : 0x38B, ISA_NONE, ISA_NONE, "FM synthesizer (AdLib compatible)"),
                opl2 ? "OPL2 (YM3812)" : "OPL2 or OPL3");
}

// Sound Blaster DSP, with the functions of the Sound Blaster driver

// The IRQ or DMA channel of the mixer, or ISA_NONE
static uint8_t isa_setting(uint8_t setting)
{
    return (setting == SB16_NONE) ? ISA_NONE : setting;
}

static void probe_sound_blaster(uint16_t base)
{
    if (ports_used(base, (uint16_t) (base + 0x0F)))
    {
        return;
    }

    // Resetting the DSP makes it give 0xAA
    if (!sb16_dsp_reset(base))
    {
        return;
    }

    uint8_t major = 0;
    uint8_t minor = 0;
    boolean version = sb16_dsp_write(base, 0xE1) && sb16_dsp_read(base, &major) && sb16_dsp_read(base, &minor);

    uint8_t irq = 5;
    uint8_t dma = 1;
    uint8_t dma16 = ISA_NONE;
    const struct sb16_info * driver = sb16_get_info();
    boolean tested = version && major < 4 && driver->found && driver->base == base && driver->irq_probed;

    if (tested)
    {
        // The driver found the IRQ and the DMA channel of the jumpers
        irq = isa_setting(driver->irq);
        dma = isa_setting(driver->dma8);
    }

    if (version && major >= 4)
    {
        // The mixer of the Sound Blaster 16 has the IRQ and DMA settings
        uint8_t dma_bits = sb16_mixer_read_at(base, SB16_MIXER_DMA);

        irq = isa_setting(sb16_decode_irq(sb16_mixer_read_at(base, SB16_MIXER_IRQ)));
        dma = isa_setting(sb16_decode_dma8(dma_bits));
        dma16 = isa_setting(sb16_decode_dma16(dma_bits));
    }

    struct isa_device * device = add_device(base, (uint16_t) (base + 0x0F), irq, dma,
                                            version ? isa_sound_blaster_name(major, minor) : "Sound Blaster");

    if (device == NULL)
    {
        return;
    }

    if (version)
    {
        text_copy(device->details, ISA_DETAILS_SIZE, "DSP ");
        text_append_number(device->details, ISA_DETAILS_SIZE, major);
        text_append(device->details, ISA_DETAILS_SIZE, (minor < 10) ? ".0" : ".");
        text_append_number(device->details, ISA_DETAILS_SIZE, minor);
    }

    if (dma16 != ISA_NONE)
    {
        text_append(device->details, ISA_DETAILS_SIZE, ", 16-bit DMA ");
        text_append_number(device->details, ISA_DETAILS_SIZE, dma16);
    }

    if (version && major >= 4)
    {
        text_append(device->details, ISA_DETAILS_SIZE, ", IRQ/DMA from its mixer");
    }

    if (tested)
    {
        text_append(device->details, ISA_DETAILS_SIZE, ", IRQ/DMA found by a test");
    }
}

// MPU-401 MIDI interface

static boolean mpu_reset(void)
{
    for (uint16_t i = 0; i < WAIT_TRIES && (port_byte_in(0x331) & 0x40); i++)
    {
        isa_delay_us(WAIT_DELAY_US);
    }

    if (port_byte_in(0x331) & 0x40)
    {
        return FALSE;
    }

    port_byte_out(0x331, 0xFF);

    // The answer to the reset is 0xFE; MIDI data may come before it
    for (uint16_t i = 0; i < 10 * WAIT_TRIES; i++)
    {
        if ((port_byte_in(0x331) & 0x80) == 0 && port_byte_in(0x330) == 0xFE)
        {
            return TRUE;
        }

        isa_delay_us(WAIT_DELAY_US);
    }

    return FALSE;
}

static void add_mpu401(void)
{
    if (ports_used(0x330, 0x331) || port_byte_in(0x331) == 0xFF)
    {
        return;
    }

    // In UART mode the first reset is not answered; the second one is
    if (!mpu_reset() && !mpu_reset())
    {
        return;
    }

    set_details(add_device(0x330, 0x331, ISA_NONE, ISA_NONE, "MIDI interface (MPU-401)"),
                "reset to intelligent mode");
}

// NE2000-compatible Ethernet cards (DP8390 network controller)

static void ne2000_write(uint16_t base, uint8_t reg, uint8_t value)
{
    port_byte_out((uint16_t) (base + reg), value);
}

static void probe_ne2000(uint16_t base)
{
    if (ports_used(base, (uint16_t) (base + 0x1F)))
    {
        return;
    }

    uint8_t command = port_byte_in(base);

    // Nothing is there (FF), or a controller runs (STA) or sends (TXP),
    // which is left alone. After a reset the DP8390 has STP set; QEMU's
    // model reads 0 until it is written.
    if (command == 0xFF || (command & 0x06) != 0)
    {
        return;
    }

    // The page bits of the command register can be read back on a DP8390
    ne2000_write(base, 0x00, 0x61);         // Page 1, no DMA, stop
    uint8_t page_1 = port_byte_in(base);
    ne2000_write(base, 0x00, 0x21);         // Page 0, no DMA, stop
    uint8_t page_0 = port_byte_in(base);

    if ((page_1 & 0xC1) != 0x41 || (page_0 & 0xC1) != 0x01)
    {
        ne2000_write(base, 0x00, command);
        return;
    }

    // Read the station address PROM with remote DMA: byte-wide transfers,
    // no packets kept (monitor mode) and none sent (internal loopback)
    uint8_t prom[32];

    ne2000_write(base, 0x0E, 0x48);         // DCR: byte-wide, normal, 8-byte FIFO threshold
    ne2000_write(base, 0x0A, 0x00);         // Remote byte count
    ne2000_write(base, 0x0B, 0x00);
    ne2000_write(base, 0x0C, 0x20);         // RCR: monitor mode
    ne2000_write(base, 0x0D, 0x02);         // TCR: internal loopback
    ne2000_write(base, 0x0A, sizeof(prom));
    ne2000_write(base, 0x0B, 0x00);
    ne2000_write(base, 0x08, 0x00);         // Remote start address 0
    ne2000_write(base, 0x09, 0x00);
    ne2000_write(base, 0x00, 0x0A);         // Remote read, start

    for (uint8_t i = 0; i < sizeof(prom); i++)
    {
        prom[i] = port_byte_in((uint16_t) (base + 0x10));
    }

    // Wait for the end of the remote DMA, then stop and clear its flag
    for (uint16_t i = 0; i < WAIT_TRIES && (port_byte_in((uint16_t) (base + 0x07)) & 0x40) == 0; i++)
    {
        isa_delay_us(WAIT_DELAY_US);
    }

    ne2000_write(base, 0x00, 0x21);
    ne2000_write(base, 0x07, 0x40);

    // Each PROM byte comes twice on 16-bit cards
    boolean doubled = TRUE;

    for (uint8_t i = 0; i < 12; i += 2)
    {
        doubled = doubled && prom[i] == prom[i + 1];
    }

    struct isa_device * device = add_device(base, (uint16_t) (base + 0x1F), ISA_NONE, ISA_NONE,
                                            "Ethernet (NE2000 compatible)");

    if (device == NULL)
    {
        return;
    }

    text_copy(device->details, ISA_DETAILS_SIZE, "MAC ");

    for (uint8_t i = 0; i < 6; i++)
    {
        if (i > 0)
        {
            text_append(device->details, ISA_DETAILS_SIZE, ":");
        }

        text_append_hex(device->details, ISA_DETAILS_SIZE, doubled ? prom[2 * i] : prom[i], 2);
    }
}

// ISA Plug and Play

static void pnp_out(void * context, uint16_t port, uint8_t value)
{
    (void) context;
    port_byte_out(port, value);
}

static uint8_t pnp_in(void * context, uint16_t port)
{
    (void) context;
    return port_byte_in(port);
}

static void pnp_delay(void * context, uint32_t microseconds)
{
    (void) context;
    isa_delay_us(microseconds);
}

// Ports that the read port of the isolation keeps away from even when no
// device was found there, as cards that were not found may be there
static const struct isa_port_range well_known_ports[] = {
    { 0x200, 0x207 },   // Game port
    { 0x220, 0x22F },   // Sound Blaster
    { 0x240, 0x26F },   // Sound Blaster, Gravis Ultrasound
    { 0x278, 0x27F },   // LPT
    { 0x280, 0x29F },   // NE2000
    { 0x2E8, 0x2EF },   // COM4, 8514/A
    { 0x2F8, 0x2FF },   // COM2
    { 0x300, 0x36F },   // NE2000, MPU-401, Gravis Ultrasound
    { 0x370, 0x37F },   // Secondary floppy and IDE, LPT
    { 0x388, 0x38B },   // AdLib
    { 0x3B0, 0x3DF },   // Video
    { 0x3E8, 0x3FF },   // COM3, floppy, IDE, COM1
};

#define WELL_KNOWN_COUNT (sizeof(well_known_ports) / sizeof(well_known_ports[0]))

static void scan_pnp(void)
{
    struct isa_port_range used[WELL_KNOWN_COUNT + MAX_RESERVED];
    uint32_t count = 0;

    for (uint32_t i = 0; i < WELL_KNOWN_COUNT; i++)
    {
        used[count++] = well_known_ports[i];
    }

    for (uint32_t i = 0; i < reserved_count; i++)
    {
        used[count++] = reserved[i];
    }

    struct isapnp_bus bus = { pnp_out, pnp_in, pnp_delay, NULL };

    isapnp_scan(&bus, used, count, pnp_buffer, sizeof(pnp_buffer), &scan_result.pnp);
}

static void sort_devices(void)
{
    for (uint8_t i = 1; i < scan_result.device_count; i++)
    {
        struct isa_device device = scan_result.devices[i];
        uint8_t j = i;

        while (j > 0 && scan_result.devices[j - 1].ranges[0].first > device.ranges[0].first)
        {
            scan_result.devices[j] = scan_result.devices[j - 1];
            j--;
        }

        scan_result.devices[j] = device;
    }
}

struct isa_scan_result * isa_scan(void)
{
    if (scan_done)
    {
        return &scan_result;
    }

    scan_done = TRUE;
    scan_result.device_count = 0;
    reserved_count = 0;
    detect_bus(&scan_result.bus);

    // The ports of the PC itself come first, so that the probes of the
    // cards keep away from them
    reserve_system_ports();
    reserve_interface_ports();
    reserve_video();
    add_game_port();
    add_adlib();

    // The NE2000 probe comes before the probes at 0x330, which would be
    // its data port if it were at 0x320
    probe_ne2000(0x300);
    probe_ne2000(0x280);
    probe_ne2000(0x320);
    probe_ne2000(0x340);

    // NE2000 cards at 0x240 and 0x360 are not probed: their ports overlap
    // the Sound Blaster, LPT1 and the secondary IDE channel
    probe_sound_blaster(0x220);
    probe_sound_blaster(0x240);
    add_mpu401();

    scan_pnp();
    sort_devices();
    return &scan_result;
}

void isa_pnp_activate(struct isapnp_card * card, uint8_t number, const struct isapnp_device * settings)
{
    if (number >= card->device_count || number >= ISAPNP_MAX_DEVICES)
    {
        return;
    }

    struct isapnp_bus bus = { pnp_out, pnp_in, pnp_delay, NULL };
    struct isapnp_device * device = &card->devices[number];

    isapnp_activate(&bus, card->csn, number, settings);

    for (uint8_t i = 0; i < ISAPNP_IO_COUNT; i++)
    {
        device->io[i] = settings->io[i];
    }

    for (uint8_t i = 0; i < ISAPNP_IRQ_COUNT; i++)
    {
        device->irq[i] = settings->irq[i];
    }

    for (uint8_t i = 0; i < ISAPNP_DMA_COUNT; i++)
    {
        device->dma[i] = settings->dma[i];
    }

    device->active = TRUE;
}
