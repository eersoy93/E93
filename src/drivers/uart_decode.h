/* DESCRIPTION: E93 Serial Port Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef UART_DECODE_H
#define UART_DECODE_H

#include <stdint.h>

#include "../libc/boolean.h"

// The pure part of the serial port driver (serial.c): the type of a UART
// from its probe, the divisors of the baud rates, the console= parameter,
// the line settings, the ANSI sequences that the serial console sends for
// the screen and the decoder of what a terminal sends for its keys. It does
// not touch the hardware, so the host unit tests can check it.

// The UARTs that the probe tells apart
#define UART_8250           0   // No scratch register (8250, 8250B)
#define UART_16450          1   // Scratch register, no FIFO (also the 8250A)
#define UART_16550          2   // FIFO that does not work (the first 16550)
#define UART_16550A         3   // Working 16-byte FIFO (16550A and later)

// The clock of the divisor: 1.8432 MHz / 16
#define UART_BASE_RATE      115200
#define UART_RATE_MIN       50

// The type from the probe: whether the scratch register kept what was
// written to it, and the interrupt identification register (bits 7-6)
// after the FIFO was enabled
uint8_t uart_type_from_probe(boolean scratch_works, uint8_t iir_after_fifo);

// "8250", "16450", "16550" or "16550A"
const char * uart_type_name(uint8_t type);

// The divisor of a baud rate, or 0 if the rate is not 50 to 115200 or the
// clock cannot make it exactly
uint16_t uart_divisor(uint32_t baud);

// Reads the value of console= (such as "com2,19200"; the end is a space or
// the end of the text): the port 1-4 and the baud rate, 9600 without one.
// Returns FALSE if the text is not such a value.
boolean uart_parse_console(const char * text, uint8_t * port, uint32_t * baud);

// The line settings of the line control register, such as "8N1" (5-8 data
// bits; parity N, O, E, M or S; 1, 1.5 or 2 stop bits). text has room for
// 5 characters.
void uart_format_line(uint8_t lcr, char * text);

// The longest sequence of uart_ansi_color() and uart_ansi_move(), with the
// terminating zero
#define UART_ANSI_SIZE      16

// The SGR sequence that sets the colors of a text mode attribute: always
// a reset first, then bold for a bright foreground, then the foreground
// and the background (the CGA order of blue, green and red is the other
// way round in ANSI). Light gray on black is only the reset. The blink or
// bright background bit is left out. Returns the length.
int uart_ansi_color(uint8_t attribute, char * text);

// The sequence that moves the cursor count cells (1-999) in a direction:
// 'A' up, 'B' down, 'C' right or 'D' left. Returns the length, or 0 for
// another count.
int uart_ansi_move(int count, char direction, char * text);

// The decoder of the bytes from a terminal: the keys that VT100, VT220 and
// xterm send are turned into E93's key characters (keyboard.h). Start with
// all fields 0.
struct uart_input
{
    uint8_t state;
    uint8_t parameter;      // The first number of a CSI sequence (at most 209)
    uint8_t more_numbers;   // A ';' came after it
    uint8_t after_cr;       // The last byte was CR: an LF after it is dropped
    uint8_t ticks;          // Timer ticks since the sequence started
};

// Takes a byte. Returns the key character, or 0 if the byte gives none
// (yet), or is dropped.
char uart_input_byte(struct uart_input * input, uint8_t byte);

// Ticks of the timer after which an Escape that no other byte followed
// is the Escape key (at 50 Hz, 40-60 ms)
#define UART_ESCAPE_TICKS   3

// Called on each timer tick. Returns the Escape key when an Escape has
// waited for UART_ESCAPE_TICKS without the rest of a sequence; an
// unfinished sequence is dropped then. Returns 0 otherwise.
char uart_input_tick(struct uart_input * input);

#endif
