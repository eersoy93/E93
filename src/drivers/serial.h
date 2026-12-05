/* DESCRIPTION: E93 Serial Port Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SERIAL_H
#define SERIAL_H

#include <stdint.h>

#include "../libc/boolean.h"
#include "uart_decode.h"

// The serial ports (8250, 16450, 16550 and 16550A UARTs) and the serial
// console. The ports are the ones of the BIOS data area first, then the
// standard ones (3F8h, 2F8h, 3E8h, 2E8h) that it does not list; they are
// COM1-COM4 in that order. With console=comN[,baud] on the command line,
// the screen's text is sent to the port with ANSI sequences, and what the
// terminal sends is typed as if on the keyboard.

// The BIOS data area: the base ports of COM1-COM4 that the BIOS found
// (words, 0 for none)
#define BDA_COM_PORTS           0x400

#define SERIAL_MAX_PORTS        4

struct serial_port
{
    uint16_t base;
    uint8_t irq;            // 4 for COM1 and COM3, 3 for COM2 and COM4
    uint8_t type;           // UART_ of uart_decode.h
    boolean in_bios;        // The BIOS data area lists it
};

// The results of serial_console_start()
#define SERIAL_CONSOLE_OK       0
#define SERIAL_CONSOLE_BAD      1   // Not comN[,baud] with a rate that the UART can make
#define SERIAL_CONSOLE_NO_PORT  2   // There is no such port

// Looks for the ports. Call it after display_init(): 2E8h is not probed
// when an 8514/A or XGA was found (its ports overlap with the UART's), unless the
// BIOS data area lists it.
void serial_init(void);

uint8_t serial_port_count(void);
const struct serial_port * serial_get_port(uint8_t index);

// The baud rate (0 if the divisor is 0) and the line control register of
// a port. The console's are the ones that it set.
void serial_read_settings(uint8_t index, uint32_t * baud, uint8_t * lcr);

// Starts the console on a port of serial_init(): value is what follows
// console=. The port gets the baud rate and 8N1, and its IRQ handler.
uint8_t serial_console_start(const char * value);

// The index of the console's port, or -1 without the console
int serial_console_port(void);

boolean serial_console_on(void);

// The screen driver's calls (screen.c), which do nothing without the
// console: a cell was written, the cursor went to the start of the next
// row (the screen scrolls at its last row), the cursor moved, the screen
// was cleared. The terminal's cursor follows the screen's with relative
// moves, so the terminal should have at least the screen's columns.
void serial_console_cell(int col, int row, uint32_t character, uint8_t attribute);
void serial_console_newline(void);
void serial_console_cursor(int col, int row);
void serial_console_clear(void);

// A port for a device other than the console (the serial mouse), one at a
// time. serial_device_open() takes a port that is not the console's: its
// interrupts go off, it gets the baud rate and the line control value,
// its FIFO goes off and DTR and RTS go low (which turns a mouse off).
// FALSE if there is no such port, it is the console's or the UART cannot
// make the rate. serial_device_close() puts back what the port had.
typedef void (* serial_receiver)(uint8_t byte);

boolean serial_device_open(uint8_t index, uint32_t baud, uint8_t lcr);
void serial_device_close(void);

// The same for a UART at a base port that is not one of the serial ports
// (the adapter of the Mouse Systems bus mouse); FALSE if no UART answers
// there. Its IRQ is not known: serial_device_raise_interrupt() makes the
// UART interrupt (TRUE) and stop again (FALSE), so that the caller can see
// which line it is and give it with serial_device_set_irq().
boolean serial_device_open_at(uint16_t base, uint32_t baud, uint8_t lcr);
void serial_device_raise_interrupt(boolean on);
void serial_device_set_irq(uint8_t irq);

// DTR and RTS, both on or both off
void serial_device_lines(boolean on);

// A byte that the device sent, without the interrupt; FALSE if none waits
boolean serial_device_read(uint8_t * byte);

// From here on the port's interrupt gives each byte to the receiver
void serial_device_listen(serial_receiver receiver);

// The index of the device's port while it listens, or -1 (also for a UART
// that is not one of the serial ports)
int serial_device_port(void);

// Called by the timer interrupt: an Escape that no sequence followed is
// the Escape key after a short time, and a byte whose interrupt was lost
// is taken
void serial_tick(void);

#endif
