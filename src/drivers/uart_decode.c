/* DESCRIPTION: E93 Serial Port Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "uart_decode.h"

#include "keyboard.h"

#include <stddef.h>

// The states of the input decoder
#define INPUT_TEXT          0
#define INPUT_ESCAPE        1   // After ESC
#define INPUT_CSI           2   // After ESC [ (and its numbers)
#define INPUT_SS3           3   // After ESC O

#define ESC                 0x1B

uint8_t uart_type_from_probe(boolean scratch_works, uint8_t iir_after_fifo)
{
    if (!scratch_works)
    {
        return UART_8250;
    }

    switch (iir_after_fifo & 0xC0)
    {
        case 0xC0:
            return UART_16550A;
        case 0x80:
            return UART_16550;
        default:
            return UART_16450;
    }
}

const char * uart_type_name(uint8_t type)
{
    static const char * names[] = { "8250", "16450", "16550", "16550A" };

    return (type <= UART_16550A) ? names[type] : "?";
}

uint16_t uart_divisor(uint32_t baud)
{
    if (baud < UART_RATE_MIN || baud > UART_BASE_RATE || UART_BASE_RATE % baud != 0)
    {
        return 0;
    }

    return (uint16_t) (UART_BASE_RATE / baud);
}

static boolean parameter_end(char character)
{
    return character == '\0' || character == ' ';
}

boolean uart_parse_console(const char * text, uint8_t * port, uint32_t * baud)
{
    static const char com[3] = { 'c', 'o', 'm' };

    for (int i = 0; i < 3; i++)
    {
        // Upper or lower case
        if ((text[i] | 0x20) != com[i])
        {
            return FALSE;
        }
    }

    if (text[3] < '1' || text[3] > '4')
    {
        return FALSE;
    }

    *port = (uint8_t) (text[3] - '0');
    *baud = 9600;

    if (parameter_end(text[4]))
    {
        return TRUE;
    }

    if (text[4] != ',')
    {
        return FALSE;
    }

    uint32_t rate = 0;
    int digits = 0;

    for (const char * digit = text + 5; !parameter_end(*digit); digit++)
    {
        if (*digit < '0' || *digit > '9' || digits >= 6)
        {
            return FALSE;
        }

        rate = rate * 10 + (uint32_t) (*digit - '0');
        digits++;
    }

    if (uart_divisor(rate) == 0)
    {
        return FALSE;
    }

    *baud = rate;
    return TRUE;
}

void uart_format_line(uint8_t lcr, char * text)
{
    static const char parities[4] = { 'O', 'E', 'M', 'S' };
    uint8_t data_bits = (uint8_t) (5 + (lcr & 0x03));
    int length = 0;

    text[length++] = (char) ('0' + data_bits);
    // Bit 3 enables the parity; bits 4 (even) and 5 (stick) tell which
    text[length++] = (lcr & 0x08) ? parities[(lcr >> 4) & 0x03] : 'N';

    if ((lcr & 0x04) == 0)
    {
        text[length++] = '1';
    }
    else if (data_bits == 5)
    {
        text[length++] = '1';
        text[length++] = '.';
        text[length++] = '5';
    }
    else
    {
        text[length++] = '2';
    }

    text[length] = '\0';
}

// Writes a number of up to 3 digits, returns its length
static int put_number(int number, char * text)
{
    int length = 0;

    if (number >= 100)
    {
        text[length++] = (char) ('0' + number / 100);
    }

    if (number >= 10)
    {
        text[length++] = (char) ('0' + (number / 10) % 10);
    }

    text[length++] = (char) ('0' + number % 10);
    return length;
}

// The CGA has blue in bit 0 and red in bit 2, ANSI the other way round
static uint8_t ansi_color(uint8_t cga)
{
    return (uint8_t) (((cga & 0x01) << 2) | (cga & 0x02) | ((cga & 0x04) >> 2));
}

int uart_ansi_color(uint8_t attribute, char * text)
{
    uint8_t foreground = attribute & 0x07;
    uint8_t background = (attribute >> 4) & 0x07;
    boolean bright = (attribute & 0x08) != 0;
    int length = 0;

    text[length++] = ESC;
    text[length++] = '[';
    text[length++] = '0';

    if (bright || foreground != 7 || background != 0)
    {
        if (bright)
        {
            text[length++] = ';';
            text[length++] = '1';
        }

        text[length++] = ';';
        text[length++] = '3';
        text[length++] = (char) ('0' + ansi_color(foreground));

        if (background != 0)
        {
            text[length++] = ';';
            text[length++] = '4';
            text[length++] = (char) ('0' + ansi_color(background));
        }
    }

    text[length++] = 'm';
    text[length] = '\0';
    return length;
}

int uart_ansi_move(int count, char direction, char * text)
{
    if (count < 1 || count > 999 || direction < 'A' || direction > 'D')
    {
        text[0] = '\0';
        return 0;
    }

    int length = 0;

    text[length++] = ESC;
    text[length++] = '[';
    length += put_number(count, text + length);
    text[length++] = direction;
    text[length] = '\0';
    return length;
}

// The keys of the final letters of ESC [ and ESC O: the arrow keys, Home
// and End, and F1 to F4 (ESC O P to S, and ESC [ 1 ; n P to S with
// modifiers)
static char letter_key(uint8_t letter)
{
    switch (letter)
    {
        case 'A':
            return KEY_CHAR_UP;
        case 'B':
            return KEY_CHAR_DOWN;
        case 'C':
            return KEY_CHAR_RIGHT;
        case 'D':
            return KEY_CHAR_LEFT;
        case 'H':
            return KEY_CHAR_HOME;
        case 'F':
            return KEY_CHAR_END;
        case 'P':
        case 'Q':
        case 'R':
        case 'S':
            return (char) (KEY_CHAR_F1 + (letter - 'P'));
        default:
            return 0;
    }
}

// The keys of ESC [ n ~ (VT220 and xterm)
static char tilde_key(uint8_t number)
{
    switch (number)
    {
        case 1:
        case 7:
            return KEY_CHAR_HOME;
        case 2:
            return KEY_CHAR_INSERT;
        case 3:
            return KEY_CHAR_DELETE;
        case 4:
        case 8:
            return KEY_CHAR_END;
        case 5:
            return KEY_CHAR_PAGE_UP;
        case 6:
            return KEY_CHAR_PAGE_DOWN;
        case 11:
        case 12:
        case 13:
        case 14:
            return (char) (KEY_CHAR_F1 + (number - 11));
        default:
            return 0;
    }
}

static char csi_byte(struct uart_input * input, uint8_t byte)
{
    if (byte >= '0' && byte <= '9')
    {
        // Only the first number tells the key; the others (after ';') are
        // the modifiers, which are left out
        if (!input->more_numbers && input->parameter < 20)
        {
            input->parameter = (uint8_t) (input->parameter * 10 + (byte - '0'));
        }

        return 0;
    }

    if (byte == ';')
    {
        input->more_numbers = 1;
        return 0;
    }

    // Other parameter and intermediate bytes go on; a final byte ends it
    if (byte < 0x40 || byte > 0x7E)
    {
        return 0;
    }

    input->state = INPUT_TEXT;
    return (byte == '~') ? tilde_key(input->parameter) : letter_key(byte);
}

char uart_input_byte(struct uart_input * input, uint8_t byte)
{
    boolean after_cr = input->after_cr;

    input->after_cr = 0;

    switch (input->state)
    {
        case INPUT_ESCAPE:
            input->ticks = 0;

            if (byte == '[')
            {
                input->state = INPUT_CSI;
                input->parameter = 0;
                input->more_numbers = 0;
                return 0;
            }

            if (byte == 'O')
            {
                input->state = INPUT_SS3;
                return 0;
            }

            if (byte == ESC)
            {
                // The first one was the Escape key
                return KEY_CHAR_ESCAPE;
            }

            // Alt and a key, or a sequence that E93 does not know
            input->state = INPUT_TEXT;
            return 0;

        case INPUT_CSI:
            return csi_byte(input, byte);

        case INPUT_SS3:
            input->state = INPUT_TEXT;
            return letter_key(byte);

        default:
            break;
    }

    if (byte >= 0x20 && byte < 0x7F)
    {
        return (char) byte;
    }

    switch (byte)
    {
        case '\r':
            input->after_cr = 1;
            return KEY_CHAR_ENTER;
        case '\n':
            return after_cr ? 0 : KEY_CHAR_ENTER;
        case 0x7F:
        case 0x08:
            return KEY_CHAR_BACKSPACE;
        case '\t':
            return '\t';
        case 0x03:
            return KEY_CHAR_BREAK;
        case ESC:
            input->state = INPUT_ESCAPE;
            input->ticks = 0;
            return 0;
        default:
            // The other control characters would be E93's key characters
            return 0;
    }
}

char uart_input_tick(struct uart_input * input)
{
    if (input->state == INPUT_TEXT)
    {
        return 0;
    }

    input->ticks++;

    if (input->ticks < UART_ESCAPE_TICKS)
    {
        return 0;
    }

    uint8_t state = input->state;

    input->state = INPUT_TEXT;
    input->ticks = 0;
    return (state == INPUT_ESCAPE) ? KEY_CHAR_ESCAPE : 0;
}
