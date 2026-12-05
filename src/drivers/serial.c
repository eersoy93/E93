/* DESCRIPTION: E93 Serial Port Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "serial.h"

#include "display.h"
#include "keyboard.h"
#include "screen.h"
#include "../cpu/drvutils.h"
#include "../cpu/isr.h"
#include "../cpu/ports.h"

#include <stddef.h>

// The registers of a UART, from its base port. With DLAB (bit 7 of the
// line control register) set, the first two are the divisor latch.
#define UART_DATA           0   // Receive buffer (read), transmit holding (write)
#define UART_IER            1   // Interrupt enable
#define UART_IIR            2   // Interrupt identification (read)
#define UART_FCR            2   // FIFO control (write)
#define UART_LCR            3   // Line control
#define UART_MCR            4   // Modem control
#define UART_LSR            5   // Line status
#define UART_MSR            6   // Modem status
#define UART_SCRATCH        7
#define UART_DLL            0
#define UART_DLM            1

#define LCR_DLAB            0x80
#define LCR_8N1             0x03
#define LSR_DATA_READY      0x01
#define LSR_THR_EMPTY       0x20
#define IIR_NO_INTERRUPT    0x01
#define IER_RECEIVED_DATA   0x01
#define MCR_LOOPBACK        0x10
// In loopback, these four outputs come back as the four modem inputs
#define MCR_ALL_OUTPUTS     0x0F
// DTR, RTS and OUT2, which lets the UART's interrupt reach the IRQ line
#define MCR_CONSOLE         0x0B
#define MCR_DTR_RTS         0x03
#define MCR_OUT2            0x08
#define MSR_INPUTS          0xF0
// Enable and clear the FIFOs; the 64-byte bit and an interrupt at 14 bytes
#define FCR_PROBE           0xE7
// Enable and clear the FIFOs, an interrupt at 14 bytes
#define FCR_CONSOLE         0xC7
#define FIFO_SIZE           16

// How many times the line status is read before a byte is sent anyway;
// a UART sends without a cable (CTS is not looked at), so only a broken
// one waits this long. At 1 us a read, more than a byte at 50 baud.
#define TRANSMIT_WAIT       300000

// The IRQ handler empties at most this many interrupts at once
#define INTERRUPT_LOOPS     32

static const uint16_t standard_bases[SERIAL_MAX_PORTS] = { 0x3F8, 0x2F8, 0x3E8, 0x2E8 };

static struct serial_port ports[SERIAL_MAX_PORTS];
static uint8_t port_count = 0;

// The console: its port, its settings and where the terminal's cursor is
static int console_index = -1;
static uint16_t console_base = 0;
static uint32_t console_baud = 0;
static boolean console_fifo = FALSE;
static boolean console_broken = FALSE;  // The UART did not take a byte
static uint8_t transmit_room = 0;
static int terminal_col = 0;
static int terminal_row = 0;
static int terminal_attribute = -1;     // Not known after a reset
static struct uart_input input;

// The port of the other device (its index is -1 if it is not one of
// ports[]), what it had before and who gets its bytes
static boolean device_open = FALSE;
static int device_index = -1;
static uint16_t device_base = 0;
static uint8_t device_irq = 0;
static uint8_t device_saved_ier = 0;
static uint8_t device_saved_lcr = 0;
static uint8_t device_saved_mcr = 0;
static uint16_t device_saved_divisor = 0;
static serial_receiver device_receiver = NULL;

// Reads a word of the BIOS data area, in the first page, which GCC would
// take as a null pointer
static uint16_t bios_data_word(uint32_t address)
{
    asm("" : "+r"(address));
    return *(volatile uint16_t *) address;
}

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

static uint8_t uart_in(uint16_t base, uint8_t reg)
{
    return port_byte_in((uint16_t) (base + reg));
}

static void uart_out(uint16_t base, uint8_t reg, uint8_t value)
{
    port_byte_out((uint16_t) (base + reg), value);
}

// A UART answers in loopback: its four modem outputs come back as the
// modem inputs, all off and then all on. The modem control register is
// put back.
static boolean uart_present(uint16_t base)
{
    if (uart_in(base, UART_LSR) == 0xFF)
    {
        return FALSE;
    }

    uint8_t saved = uart_in(base, UART_MCR);
    boolean present = FALSE;

    uart_out(base, UART_MCR, MCR_LOOPBACK);

    if ((uart_in(base, UART_MSR) & MSR_INPUTS) == 0)
    {
        uart_out(base, UART_MCR, MCR_LOOPBACK | MCR_ALL_OUTPUTS);
        present = (uart_in(base, UART_MSR) & MSR_INPUTS) == MSR_INPUTS;
    }

    uart_out(base, UART_MCR, saved);
    return present;
}

static boolean scratch_works(uint16_t base)
{
    static const uint8_t patterns[2] = { 0x55, 0xAA };
    uint8_t saved = uart_in(base, UART_SCRATCH);
    boolean works = TRUE;

    for (uint8_t i = 0; i < 2; i++)
    {
        uart_out(base, UART_SCRATCH, patterns[i]);

        if (uart_in(base, UART_SCRATCH) != patterns[i])
        {
            works = FALSE;
        }
    }

    uart_out(base, UART_SCRATCH, saved);
    return works;
}

// The FIFO is turned on to see whether the UART has one, and off again
static uint8_t uart_type(uint16_t base)
{
    boolean scratch = scratch_works(base);

    uart_out(base, UART_FCR, FCR_PROBE);
    uint8_t iir = uart_in(base, UART_IIR);
    uart_out(base, UART_FCR, 0);

    return uart_type_from_probe(scratch, iir);
}

static boolean listed(uint16_t base)
{
    for (uint8_t i = 0; i < port_count; i++)
    {
        if (ports[i].base == base)
        {
            return TRUE;
        }
    }

    return FALSE;
}

static void add_port(uint16_t base, boolean in_bios)
{
    if (port_count >= SERIAL_MAX_PORTS || listed(base) || !uart_present(base))
    {
        return;
    }

    struct serial_port * port = &ports[port_count];

    port->base = base;
    port->in_bios = in_bios;
    port->type = uart_type(base);

    // The standard ports have their IRQs; the others (such as those of
    // the Micro Channel) get the one of their COM number
    if (base == 0x3F8 || base == 0x3E8)
    {
        port->irq = 4;
    }
    else if (base == 0x2F8 || base == 0x2E8)
    {
        port->irq = 3;
    }
    else
    {
        port->irq = (port_count % 2 == 0) ? 4 : 3;
    }

    port_count++;
}

void serial_init(void)
{
    port_count = 0;

    for (uint8_t i = 0; i < 4; i++)
    {
        uint16_t base = bios_data_word(BDA_COM_PORTS + 2 * i);

        if (base != 0 && base <= 0xFFF8)
        {
            add_port(base, TRUE);
        }
    }

    // 2E8h-2EFh are also ports of the 8514/A (and of the XGA's 8514/A
    // emulation), which the probe would write to
    boolean skip_2e8 = display_get_device(VIDEO_DEVICE_8514)->found || display_get_device(VIDEO_DEVICE_XGA)->found;

    for (uint8_t i = 0; i < SERIAL_MAX_PORTS; i++)
    {
        if (!(standard_bases[i] == 0x2E8 && skip_2e8))
        {
            add_port(standard_bases[i], FALSE);
        }
    }
}

uint8_t serial_port_count(void)
{
    return port_count;
}

const struct serial_port * serial_get_port(uint8_t index)
{
    return (index < port_count) ? &ports[index] : NULL;
}

void serial_read_settings(uint8_t index, uint32_t * baud, uint8_t * lcr)
{
    if ((int) index == console_index)
    {
        *baud = console_baud;
        *lcr = LCR_8N1;
        return;
    }

    uint16_t base = ports[index].base;
    uint32_t eflags = interrupts_off();
    uint8_t line = uart_in(base, UART_LCR);

    uart_out(base, UART_LCR, (uint8_t) (line | LCR_DLAB));
    uint16_t divisor = (uint16_t) (uart_in(base, UART_DLL) | (uart_in(base, UART_DLM) << 8));
    uart_out(base, UART_LCR, line);
    interrupts_restore(eflags);

    *baud = (divisor == 0) ? 0 : UART_BASE_RATE / divisor;
    *lcr = (uint8_t) (line & 0x7F);
}

// Takes what the terminal sent; the keys go to the keyboard's buffer
static void receive(uint8_t byte)
{
    char key = uart_input_byte(&input, byte);

    if (key != 0)
    {
        keyboard_put_char(key);
    }
}

// Each cause of the console's interrupt is cleared by reading its
// register, until none is left
static void service_console(void)
{
    for (uint8_t loop = 0; loop < INTERRUPT_LOOPS; loop++)
    {
        uint8_t iir = uart_in(console_base, UART_IIR);

        if (iir & IIR_NO_INTERRUPT)
        {
            break;
        }

        switch (iir & 0x06)
        {
            case 0x06:  // Line status: an error or a break
                uart_in(console_base, UART_LSR);
                break;
            case 0x04:  // Received data, or a time-out of the FIFO
                for (uint8_t i = 0; i < FIFO_SIZE && (uart_in(console_base, UART_LSR) & LSR_DATA_READY); i++)
                {
                    receive(uart_in(console_base, UART_DATA));
                }
                break;
            case 0x02:  // Transmitter empty: cleared by reading the IIR
                break;
            default:    // Modem status
                uart_in(console_base, UART_MSR);
                break;
        }
    }
}

// The other device's port has only the interrupt of a received byte,
// which reading the byte clears
static void service_device(void)
{
    for (uint8_t i = 0; i < FIFO_SIZE && (uart_in(device_base, UART_LSR) & LSR_DATA_READY); i++)
    {
        device_receiver(uart_in(device_base, UART_DATA));
    }
}

// The console's port and the device's may share an IRQ (COM1 and COM3,
// COM2 and COM4), so both are looked at
static void serial_interrupt(registers_struct_type * registers)
{
    UNUSED(registers);

    if (console_index >= 0)
    {
        service_console();
    }

    if (device_receiver != NULL)
    {
        service_device();
    }
}

static void write_divisor(uint16_t base, uint16_t divisor, uint8_t lcr)
{
    uart_out(base, UART_LCR, LCR_DLAB);
    uart_out(base, UART_DLL, (uint8_t) (divisor & 0xFF));
    uart_out(base, UART_DLM, (uint8_t) (divisor >> 8));
    uart_out(base, UART_LCR, lcr);
}

#define IER_TRANSMIT_EMPTY  0x02

static boolean open_device(uint16_t base, uint32_t baud, uint8_t lcr)
{
    uint16_t divisor = uart_divisor(baud);

    if (device_open || divisor == 0)
    {
        return FALSE;
    }

    device_saved_ier = uart_in(base, UART_IER);
    device_saved_lcr = (uint8_t) (uart_in(base, UART_LCR) & ~LCR_DLAB);
    device_saved_mcr = uart_in(base, UART_MCR);
    uart_out(base, UART_IER, 0);
    uart_out(base, UART_LCR, LCR_DLAB);
    device_saved_divisor = (uint16_t) (uart_in(base, UART_DLL) | (uart_in(base, UART_DLM) << 8));
    write_divisor(base, divisor, (uint8_t) (lcr & ~LCR_DLAB));
    uart_out(base, UART_FCR, 0);
    uart_out(base, UART_MCR, 0);

    device_base = base;
    device_open = TRUE;
    return TRUE;
}

boolean serial_device_open(uint8_t index, uint32_t baud, uint8_t lcr)
{
    if (index >= port_count || (int) index == console_index || !open_device(ports[index].base, baud, lcr))
    {
        return FALSE;
    }

    device_index = index;
    device_irq = ports[index].irq;
    return TRUE;
}

boolean serial_device_open_at(uint16_t base, uint32_t baud, uint8_t lcr)
{
    if (listed(base) || !uart_present(base) || !open_device(base, baud, lcr))
    {
        return FALSE;
    }

    device_index = -1;
    device_irq = 0;
    return TRUE;
}

void serial_device_close(void)
{
    if (!device_open)
    {
        return;
    }

    uart_out(device_base, UART_IER, 0);
    device_receiver = NULL;
    write_divisor(device_base, device_saved_divisor, device_saved_lcr);
    uart_out(device_base, UART_MCR, device_saved_mcr);
    uart_out(device_base, UART_IER, device_saved_ier);
    device_open = FALSE;
    device_index = -1;
}

void serial_device_lines(boolean on)
{
    if (device_open)
    {
        uint8_t mcr = (uint8_t) (uart_in(device_base, UART_MCR) & MCR_OUT2);

        uart_out(device_base, UART_MCR, (uint8_t) (mcr | (on ? MCR_DTR_RTS : 0)));
    }
}

boolean serial_device_read(uint8_t * byte)
{
    if (!device_open || !(uart_in(device_base, UART_LSR) & LSR_DATA_READY))
    {
        return FALSE;
    }

    *byte = uart_in(device_base, UART_DATA);
    return TRUE;
}

void serial_device_raise_interrupt(boolean on)
{
    if (!device_open)
    {
        return;
    }

    if (on)
    {
        // An empty transmitter interrupts as soon as it may
        uart_out(device_base, UART_MCR, (uint8_t) (uart_in(device_base, UART_MCR) | MCR_OUT2));
        uart_out(device_base, UART_IER, IER_TRANSMIT_EMPTY);
    }
    else
    {
        uart_out(device_base, UART_IER, 0);
        uart_in(device_base, UART_IIR);
    }
}

void serial_device_set_irq(uint8_t irq)
{
    device_irq = irq;
}

void serial_device_listen(serial_receiver receiver)
{
    if (!device_open || receiver == NULL || device_irq == 0)
    {
        return;
    }

    uint32_t eflags = interrupts_off();

    uart_in(device_base, UART_IIR);
    uart_in(device_base, UART_MSR);
    device_receiver = receiver;
    register_interrupt_handler((uint8_t) (IRQ0 + device_irq), serial_interrupt);
    uart_out(device_base, UART_MCR, (uint8_t) (uart_in(device_base, UART_MCR) | MCR_OUT2));
    uart_out(device_base, UART_IER, IER_RECEIVED_DATA);
    interrupts_restore(eflags);
}

int serial_device_port(void)
{
    return (device_receiver != NULL) ? device_index : -1;
}

uint8_t serial_console_start(const char * value)
{
    uint8_t number;
    uint32_t baud;

    if (!uart_parse_console(value, &number, &baud))
    {
        return SERIAL_CONSOLE_BAD;
    }

    if (number > port_count)
    {
        return SERIAL_CONSOLE_NO_PORT;
    }

    const struct serial_port * port = &ports[number - 1];
    uint16_t base = port->base;
    uint16_t divisor = uart_divisor(baud);

    uart_out(base, UART_IER, 0);
    write_divisor(base, divisor, LCR_8N1);
    console_fifo = (port->type == UART_16550A);
    uart_out(base, UART_FCR, console_fifo ? FCR_CONSOLE : 0);
    uart_out(base, UART_MCR, MCR_CONSOLE);

    // What came before is not for E93
    for (uint8_t i = 0; i < FIFO_SIZE && (uart_in(base, UART_LSR) & LSR_DATA_READY); i++)
    {
        uart_in(base, UART_DATA);
    }

    uart_in(base, UART_IIR);
    uart_in(base, UART_MSR);

    console_base = base;
    console_baud = baud;
    console_index = number - 1;
    transmit_room = 0;
    register_interrupt_handler((uint8_t) (IRQ0 + port->irq), serial_interrupt);
    uart_out(base, UART_IER, IER_RECEIVED_DATA);
    return SERIAL_CONSOLE_OK;
}

int serial_console_port(void)
{
    return console_index;
}

boolean serial_console_on(void)
{
    return console_index >= 0 && !console_broken;
}

static void send_byte(uint8_t byte)
{
    if (transmit_room == 0)
    {
        uint32_t wait = 0;

        while (!(uart_in(console_base, UART_LSR) & LSR_THR_EMPTY))
        {
            if (++wait >= TRANSMIT_WAIT)
            {
                console_broken = TRUE;
                return;
            }
        }

        // An empty FIFO takes 16 bytes at once
        transmit_room = console_fifo ? FIFO_SIZE : 1;
    }

    uart_out(console_base, UART_DATA, byte);
    transmit_room--;
}

static void send_text(const char * text)
{
    for (; *text != '\0' && !console_broken; text++)
    {
        send_byte((uint8_t) *text);
    }
}

// A code point as UTF-8; the control characters as '?'
static void send_character(uint32_t character)
{
    if (character < 0x20 || character == 0x7F)
    {
        send_byte('?');
    }
    else if (character < 0x80)
    {
        send_byte((uint8_t) character);
    }
    else if (character < 0x800)
    {
        send_byte((uint8_t) (0xC0 | (character >> 6)));
        send_byte((uint8_t) (0x80 | (character & 0x3F)));
    }
    else if (character < 0x10000)
    {
        send_byte((uint8_t) (0xE0 | (character >> 12)));
        send_byte((uint8_t) (0x80 | ((character >> 6) & 0x3F)));
        send_byte((uint8_t) (0x80 | (character & 0x3F)));
    }
    else
    {
        send_byte((uint8_t) (0xF0 | ((character >> 18) & 0x07)));
        send_byte((uint8_t) (0x80 | ((character >> 12) & 0x3F)));
        send_byte((uint8_t) (0x80 | ((character >> 6) & 0x3F)));
        send_byte((uint8_t) (0x80 | (character & 0x3F)));
    }
}

static void send_move(int count, char direction)
{
    char text[UART_ANSI_SIZE];

    uart_ansi_move(count, direction, text);
    send_text(text);
}

void serial_console_cursor(int col, int row)
{
    if (!serial_console_on() || col < 0 || row < 0 || col >= screen_get_cols() || row >= screen_get_rows())
    {
        return;
    }

    // After the last column of a row the terminal waits to wrap; a CR
    // ends that
    if (terminal_col >= screen_get_cols())
    {
        send_byte('\r');
        terminal_col = 0;
    }

    if (row < terminal_row)
    {
        send_move(terminal_row - row, 'A');
    }
    else if (row > terminal_row)
    {
        send_move(row - terminal_row, 'B');
    }

    if (col == 0 && terminal_col != 0)
    {
        send_byte('\r');
    }
    else if (col < terminal_col)
    {
        send_move(terminal_col - col, 'D');
    }
    else if (col > terminal_col)
    {
        send_move(col - terminal_col, 'C');
    }

    terminal_col = col;
    terminal_row = row;
}

void serial_console_cell(int col, int row, uint32_t character, uint8_t attribute)
{
    if (!serial_console_on())
    {
        return;
    }

    serial_console_cursor(col, row);

    if (terminal_attribute != attribute)
    {
        char text[UART_ANSI_SIZE];

        uart_ansi_color(attribute, text);
        send_text(text);
        terminal_attribute = attribute;
    }

    send_character(character);
    terminal_col++;
}

void serial_console_newline(void)
{
    if (!serial_console_on())
    {
        return;
    }

    send_text("\r\n");
    terminal_col = 0;

    if (terminal_row < screen_get_rows() - 1)
    {
        terminal_row++;
    }
}

void serial_console_clear(void)
{
    if (!serial_console_on())
    {
        return;
    }

    send_text("\x1B[0m\x1B[2J\x1B[H");
    terminal_col = 0;
    terminal_row = 0;
    terminal_attribute = -1;
}

void serial_tick(void)
{
    // As below, for a byte of the other device
    if (device_receiver != NULL)
    {
        service_device();
    }

    if (console_index < 0)
    {
        return;
    }

    // The IRQ is edge-triggered: a byte that came while the interrupt
    // controller was set up at startup would keep the line up without an
    // edge. The timer takes what is waiting then, which lowers the line.
    if ((uart_in(console_base, UART_IIR) & IIR_NO_INTERRUPT) == 0)
    {
        service_console();
    }

    char key = uart_input_tick(&input);

    if (key != 0)
    {
        keyboard_put_char(key);
    }
}
