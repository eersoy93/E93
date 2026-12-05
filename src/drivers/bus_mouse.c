/* DESCRIPTION: E93 Bus Mouse Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "bus_mouse.h"

#include "mouse.h"
#include "serial.h"
#include "serial_mouse.h"
#include "../cpu/isr.h"
#include "../cpu/ports.h"
#include "../cpu/timer.h"
#include "../libc/function.h"

// The Logitech adapter: four ports of an 8255
#define LOGITECH_DATA           0   // The nibble that the control port chose
#define LOGITECH_SIGNATURE      1   // Keeps what is written to it
#define LOGITECH_CONTROL        2
#define LOGITECH_CONFIG         3   // The mode of the 8255

#define LOGITECH_CONFIG_VALUE   0x91
// The control port: bit 7 holds the counters while they are read, bits
// 6-5 choose the nibble (X low, X high, Y low, Y high) and bit 4 keeps
// the adapter from raising its IRQ
#define LOGITECH_HOLD           0x80
#define LOGITECH_NIBBLE_SHIFT   5
#define LOGITECH_NO_IRQ         0x10

// The InPort chip: a register is chosen at the address port and read or
// written at the data port
#define INPORT_ADDRESS          0
#define INPORT_DATA             1
#define INPORT_IDENTITY         2   // The signature and the version in turn

#define INPORT_SIGNATURE        0xDE
#define INPORT_RESET            0x80   // Written to the address port
#define INPORT_STATUS           0
#define INPORT_X                1
#define INPORT_Y                2
#define INPORT_MODE             7
// The mode register: bit 5 holds the counters while they are read, bit 4
// lets the chip's timer interrupt and bits 2-0 are its rate (1 is 30 Hz)
#define INPORT_MODE_HOLD        0x20
#define INPORT_MODE_TIMER       0x11
#define INPORT_MODE_IDLE        0x00

// How long an adapter has to interrupt when its IRQ is looked for: a
// tenth of a second, three periods of the InPort chip
#define IRQ_WAIT_TICKS          (TIMER_FREQUENCY / 10)

// The IRQ lines that the adapters' jumpers can choose (2 is 9 on an AT)
static const uint8_t irq_lines[] = { 9, 3, 4, 5, 7, 10, 11, 12 };

#define IRQ_LINE_COUNT          (sizeof(irq_lines) / sizeof(irq_lines[0]))

static uint8_t kind = BUS_MOUSE_NONE;
static uint16_t base = 0;
static uint8_t irq = 0;
static uint8_t inport_mode = INPORT_MODE_IDLE;

// The lines that interrupted while they were watched, a bit each
static volatile uint16_t answered = 0;
static boolean watched[IRQ_LINE_COUNT];

static uint8_t adapter_in(uint16_t port_base, uint8_t reg)
{
    return port_byte_in((uint16_t) (port_base + reg));
}

static void adapter_out(uint16_t port_base, uint8_t reg, uint8_t value)
{
    port_byte_out((uint16_t) (port_base + reg), value);
}

static void watch_interrupt(registers_struct_type * registers)
{
    answered |= (uint16_t) (1u << (registers->interrupt_no - IRQ0));
}

// Puts a handler on each line that has none
static void watch_start(void)
{
    answered = 0;

    for (uint8_t i = 0; i < IRQ_LINE_COUNT; i++)
    {
        uint8_t vector = (uint8_t) (IRQ0 + irq_lines[i]);

        watched[i] = get_interrupt_handler(vector) == 0;

        if (watched[i])
        {
            register_interrupt_handler(vector, watch_interrupt);
        }
    }
}

// Takes the handlers off again. Returns the line that answered, or 0;
// IRQ 7, which the interrupt controller also raises by itself, only if
// it is the only one.
static uint8_t watch_end(void)
{
    uint8_t found = 0;

    for (uint8_t i = 0; i < IRQ_LINE_COUNT; i++)
    {
        if (!watched[i])
        {
            continue;
        }

        register_interrupt_handler((uint8_t) (IRQ0 + irq_lines[i]), 0);

        if ((answered & (1u << irq_lines[i])) && (found == 0 || found == 7))
        {
            found = irq_lines[i];
        }
    }

    return found;
}

// The identity port of the InPort chip gives its signature at every
// other read, and something else between
static boolean inport_present(uint16_t port_base)
{
    uint8_t reads[4];

    for (uint8_t i = 0; i < 4; i++)
    {
        reads[i] = adapter_in(port_base, INPORT_IDENTITY);
    }

    return reads[0] == reads[2] && reads[1] == reads[3] && reads[0] != reads[1] &&
           (reads[0] == INPORT_SIGNATURE || reads[1] == INPORT_SIGNATURE);
}

static void inport_write(uint8_t reg, uint8_t value)
{
    adapter_out(base, INPORT_ADDRESS, reg);
    adapter_out(base, INPORT_DATA, value);
}

static uint8_t inport_read(uint8_t reg)
{
    adapter_out(base, INPORT_ADDRESS, reg);
    return adapter_in(base, INPORT_DATA);
}

// The counters are held while the status and the two movements are read
static void inport_take(void)
{
    struct mouse_packet packet;

    inport_write(INPORT_MODE, inport_mode | INPORT_MODE_HOLD);

    uint8_t status = inport_read(INPORT_STATUS);
    uint8_t x = inport_read(INPORT_X);
    uint8_t y = inport_read(INPORT_Y);

    inport_write(INPORT_MODE, inport_mode);
    mouse_bus_inport(status, x, y, &packet);
    mouse_report(&packet);
}

static void inport_interrupt(registers_struct_type * registers)
{
    UNUSED(registers);
    inport_take();
}

// Lets the chip's timer interrupt to see which line it has, and goes on
// with that; without one, the timer reads the chip
static void inport_start(void)
{
    adapter_out(base, INPORT_ADDRESS, INPORT_RESET);
    inport_write(INPORT_MODE, INPORT_MODE_IDLE);

    watch_start();
    inport_write(INPORT_MODE, INPORT_MODE_TIMER);
    wait_timer(IRQ_WAIT_TICKS);
    // Writing the mode takes the interrupt back
    inport_write(INPORT_MODE, INPORT_MODE_IDLE);
    irq = watch_end();

    if (irq != 0)
    {
        inport_mode = INPORT_MODE_TIMER;
        register_interrupt_handler((uint8_t) (IRQ0 + irq), inport_interrupt);
        inport_write(INPORT_MODE, inport_mode);
    }
}

// The signature port of the Logitech adapter keeps two different values
static boolean logitech_present(uint16_t port_base)
{
    static const uint8_t patterns[2] = { 0xA5, 0x5A };

    adapter_out(port_base, LOGITECH_CONFIG, LOGITECH_CONFIG_VALUE);

    for (uint8_t i = 0; i < 2; i++)
    {
        adapter_out(port_base, LOGITECH_SIGNATURE, patterns[i]);

        if (adapter_in(port_base, LOGITECH_SIGNATURE) != patterns[i])
        {
            return FALSE;
        }
    }

    return TRUE;
}

static uint8_t logitech_nibble(uint8_t number)
{
    adapter_out(base, LOGITECH_CONTROL,
                (uint8_t) (LOGITECH_HOLD | LOGITECH_NO_IRQ | (number << LOGITECH_NIBBLE_SHIFT)));
    return adapter_in(base, LOGITECH_DATA);
}

// A UART at the port that is no serial port is the Mouse Systems bus
// mouse: its transmitter interrupts to show the IRQ line, and the mouse
// behind it is started as a serial one
static boolean systems_start(uint16_t port_base)
{
    if (!serial_device_open_at(port_base, SERIAL_MOUSE_BAUD, SERIAL_MOUSE_LINE_8N1))
    {
        return FALSE;
    }

    watch_start();
    serial_device_raise_interrupt(TRUE);
    wait_timer(IRQ_WAIT_TICKS);
    serial_device_raise_interrupt(FALSE);
    irq = watch_end();

    if (irq == 0)
    {
        serial_device_close();
        return FALSE;
    }

    serial_device_set_irq(irq);
    serial_device_lines(TRUE);
    serial_mouse_listen(MOUSE_PROTOCOL_MOUSE_SYSTEMS, FALSE);
    return TRUE;
}

// The InPort chip is looked for first, as its ports are only read, and
// the UART before the Logitech adapter: the UART's registers would keep
// that adapter's signature as well, and the adapter is not taken for a
// UART.
uint8_t bus_mouse_find(void)
{
    static const uint16_t adapter_bases[] = { 0x23C, 0x238 };
    static const uint16_t uart_bases[] = { 0x238, 0x338 };
    uint8_t found = BUS_MOUSE_NONE;

    for (uint8_t i = 0; i < 2 && found == BUS_MOUSE_NONE; i++)
    {
        if (inport_present(adapter_bases[i]))
        {
            base = adapter_bases[i];
            inport_start();
            found = BUS_MOUSE_INPORT;
        }
    }

    for (uint8_t i = 0; i < 2 && found == BUS_MOUSE_NONE; i++)
    {
        if (systems_start(uart_bases[i]))
        {
            base = uart_bases[i];
            found = BUS_MOUSE_SYSTEMS;
        }
    }

    for (uint8_t i = 0; i < 2 && found == BUS_MOUSE_NONE; i++)
    {
        if (logitech_present(adapter_bases[i]))
        {
            base = adapter_bases[i];
            adapter_out(base, LOGITECH_CONTROL, LOGITECH_NO_IRQ);
            found = BUS_MOUSE_LOGITECH;
        }
    }

    // The timer reads the adapter from here on, if it has no IRQ
    kind = found;
    return found;
}

uint16_t bus_mouse_base(void)
{
    return base;
}

uint8_t bus_mouse_irq(void)
{
    return irq;
}

void bus_mouse_poll(void)
{
    if (kind == BUS_MOUSE_INPORT && irq == 0)
    {
        inport_take();
    }
    else if (kind == BUS_MOUSE_LOGITECH)
    {
        struct mouse_packet packet;
        uint8_t x_low = logitech_nibble(0);
        uint8_t x_high = logitech_nibble(1);
        uint8_t y_low = logitech_nibble(2);
        uint8_t y_high = logitech_nibble(3);

        // Without the hold bit the adapter counts again
        adapter_out(base, LOGITECH_CONTROL, LOGITECH_NO_IRQ);
        mouse_bus_logitech(x_low, x_high, y_low, y_high, &packet);
        mouse_report(&packet);
    }
}
