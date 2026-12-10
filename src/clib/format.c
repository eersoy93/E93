/* DESCRIPTION: E93 Standard C Library Formatted Output Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stdint.h>
#include <string.h>

#include "clib.h"

// The conversions of printf(): flags "-+ #0", the width and the precision
// (or "*"), the sizes hh, h, l, ll, j, z, t and L, and d i u o x X c s p n
// f F e E g G and %. The floating-point numbers have at most
// CLIB_FLOAT_DIGITS digits that are not 0, and at most FLOAT_PRECISION_MAX
// digits after the point.

#define FLAG_LEFT  0x01
#define FLAG_PLUS  0x02
#define FLAG_SPACE 0x04
#define FLAG_ALT   0x08
#define FLAG_ZERO  0x10

#define SIZE_CHAR      1
#define SIZE_SHORT     2
#define SIZE_LONG      3
#define SIZE_LONG_LONG 4
#define SIZE_LONG_DOUBLE 5

#define FLOAT_PRECISION_MAX 100

// The longest number: the digits of a long double before the point (at
// most 4933), the point and the precision
#define NUMBER_SIZE 5100

struct output
{
    clib_put_function put;
    void * context;
    int count;
};

static void emit(struct output * out, const char * text, size_t length)
{
    if (length > 0)
    {
        out->put(out->context, text, length);
        out->count += (int) length;
    }
}

static void emit_repeated(struct output * out, char c, int count)
{
    char block[16];

    memset(block, c, sizeof(block));

    while (count > 0)
    {
        int part = (count > (int) sizeof(block)) ? (int) sizeof(block) : count;
        emit(out, block, (size_t) part);
        count -= part;
    }
}

// A converted value: the prefix (sign or 0x), the zeros that the precision
// asks for, and the digits, within the width
static void emit_field(struct output * out, int flags, int width, const char * prefix, int zeros,
                       const char * digits, int length)
{
    int prefix_length = (int) strlen(prefix);
    int padding = width - prefix_length - zeros - length;

    if (padding < 0)
    {
        padding = 0;
    }

    if (!(flags & (FLAG_LEFT | FLAG_ZERO)))
    {
        emit_repeated(out, ' ', padding);
    }

    emit(out, prefix, (size_t) prefix_length);

    if ((flags & FLAG_ZERO) && !(flags & FLAG_LEFT))
    {
        emit_repeated(out, '0', padding);
    }

    emit_repeated(out, '0', zeros);
    emit(out, digits, (size_t) length);

    if (flags & FLAG_LEFT)
    {
        emit_repeated(out, ' ', padding);
    }
}

// The digits of value in the base, to the end of the buffer; returns where
// they start. 32-bit values are divided without the 64-bit division.
static char * integer_digits(unsigned long long value, unsigned int base, int upper, char * end)
{
    const char * digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char * p = end;

    while ((value >> 32) != 0)
    {
        *--p = digits[value % base];
        value /= base;
    }

    unsigned long small = (unsigned long) value;

    while (small != 0)
    {
        *--p = digits[small % base];
        small /= base;
    }

    return p;
}

static void format_integer(struct output * out, unsigned long long value, int negative, char conversion,
                           int flags, int width, int precision)
{
    char buffer[24];
    char prefix[3] = "";
    unsigned int base = 10;

    if (conversion == 'o')
    {
        base = 8;
    }
    else if (conversion == 'x' || conversion == 'X' || conversion == 'p')
    {
        base = 16;
    }

    char * end = buffer + sizeof(buffer);
    char * digits = integer_digits(value, base, conversion == 'X', end);
    int length = (int) (end - digits);

    if (negative)
    {
        prefix[0] = '-';
    }
    else if ((conversion == 'd' || conversion == 'i') && (flags & (FLAG_PLUS | FLAG_SPACE)))
    {
        prefix[0] = (flags & FLAG_PLUS) ? '+' : ' ';
    }
    else if ((flags & FLAG_ALT) && value != 0 && base == 16)
    {
        prefix[0] = '0';
        prefix[1] = (conversion == 'X') ? 'X' : 'x';
    }

    // A precision turns the 0 flag off; without one, a number has a digit
    if (precision >= 0)
    {
        flags &= ~FLAG_ZERO;
    }
    else
    {
        precision = 1;
    }

    int zeros = (precision > length) ? precision - length : 0;

    // "#" for octal: the first digit is 0
    if (base == 8 && (flags & FLAG_ALT) && zeros == 0 && (length == 0 || digits[0] != '0'))
    {
        zeros = 1;
    }

    emit_field(out, flags, width, prefix, zeros, digits, length);
}

// The digit at a power of 10 of the digits of clib_float_digits()
static char digit_at(const char * digits, int count, int exponent, int power)
{
    int index = exponent - power;

    return (index >= 0 && index < count) ? digits[index] : '0';
}

// The number in %f style to text: returns its length
static int fixed_text(const char * digits, int count, int exponent, int precision, int alt, char * text)
{
    int length = 0;

    if (exponent < 0)
    {
        text[length++] = '0';
    }

    for (int power = exponent; power >= 0; power--)
    {
        text[length++] = digit_at(digits, count, exponent, power);
    }

    if (precision > 0 || alt)
    {
        text[length++] = '.';
    }

    for (int power = -1; power >= -precision; power--)
    {
        text[length++] = digit_at(digits, count, exponent, power);
    }

    return length;
}

// The number in %e style to text: returns its length
static int exponent_text(const char * digits, int count, int exponent, int precision, int alt, int upper,
                         char * text)
{
    int length = 0;

    text[length++] = (count > 0) ? digits[0] : '0';

    if (precision > 0 || alt)
    {
        text[length++] = '.';
    }

    for (int i = 1; i <= precision; i++)
    {
        text[length++] = (i < count) ? digits[i] : '0';
    }

    text[length++] = upper ? 'E' : 'e';
    text[length++] = (exponent < 0) ? '-' : '+';

    int magnitude = (exponent < 0) ? -exponent : exponent;
    char exponent_digits[8];
    int exponent_length = 0;

    do
    {
        exponent_digits[exponent_length++] = (char) ('0' + magnitude % 10);
        magnitude /= 10;
    }
    while (magnitude != 0);

    if (exponent_length < 2)
    {
        exponent_digits[exponent_length++] = '0';
    }

    while (exponent_length > 0)
    {
        text[length++] = exponent_digits[--exponent_length];
    }

    return length;
}

// %g without "#": the zeros at the end of the fraction, and then the point,
// are left out
static int strip_zeros(char * text, int length)
{
    char * point = memchr(text, '.', (size_t) length);

    if (point == NULL)
    {
        return length;
    }

    char * exponent = memchr(text, 'e', (size_t) length);

    if (exponent == NULL)
    {
        exponent = memchr(text, 'E', (size_t) length);
    }

    char * fraction_end = (exponent != NULL) ? exponent : text + length;
    char * end = fraction_end;

    while (end > point + 1 && end[-1] == '0')
    {
        end--;
    }

    if (end == point + 1)
    {
        end = point;
    }

    size_t rest = (size_t) (text + length - fraction_end);
    memmove(end, fraction_end, rest);
    return (int) (end - text) + (int) rest;
}

static void format_float(struct output * out, long double value, char conversion, int flags, int width,
                         int precision)
{
    static char text[NUMBER_SIZE];
    char digits[FLOAT_PRECISION_MAX + 8];
    char prefix[2] = "";
    int upper = (conversion == 'F' || conversion == 'E' || conversion == 'G');
    int alt = (flags & FLAG_ALT) != 0;

    if (__builtin_signbit(value))
    {
        prefix[0] = '-';
        value = -value;
    }
    else if (flags & (FLAG_PLUS | FLAG_SPACE))
    {
        prefix[0] = (flags & FLAG_PLUS) ? '+' : ' ';
    }

    if (__builtin_isnan(value) || __builtin_isinf(value))
    {
        const char * name = __builtin_isnan(value) ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf");
        emit_field(out, flags & ~FLAG_ZERO, width, prefix, 0, name, 3);
        return;
    }

    if (precision < 0)
    {
        precision = 6;
    }

    if (precision > FLOAT_PRECISION_MAX)
    {
        precision = FLOAT_PRECISION_MAX;
    }

    int exponent = (value != 0) ? clib_float_exponent(value) : 0;
    int count;
    int length;

    if (conversion == 'g' || conversion == 'G')
    {
        int significant = (precision == 0) ? 1 : precision;

        count = (value != 0) ? clib_float_digits(value, significant, digits, &exponent) : 0;

        if (exponent < -4 || exponent >= significant)
        {
            length = exponent_text(digits, count, exponent, significant - 1, alt, upper, text);
        }
        else
        {
            length = fixed_text(digits, count, exponent, significant - 1 - exponent, alt, text);
        }

        if (!alt)
        {
            length = strip_zeros(text, length);
        }
    }
    else if (conversion == 'e' || conversion == 'E')
    {
        count = (value != 0) ? clib_float_digits(value, precision + 1, digits, &exponent) : 0;
        length = exponent_text(digits, count, exponent, precision, alt, upper, text);
    }
    else
    {
        int wanted = exponent + 1 + precision;

        if (wanted > (int) sizeof(digits) - 1)
        {
            wanted = (int) sizeof(digits) - 1;
        }

        count = (value != 0 && wanted >= 0) ? clib_float_digits(value, wanted, digits, &exponent) : 0;
        length = fixed_text(digits, count, exponent, precision, alt, text);
    }

    emit_field(out, flags, width, prefix, 0, text, length);
}

int clib_format(clib_put_function put, void * context, const char * format, va_list arguments)
{
    struct output out = { put, context, 0 };

    while (*format != '\0')
    {
        if (*format != '%')
        {
            const char * text = format;

            while (*format != '\0' && *format != '%')
            {
                format++;
            }

            emit(&out, text, (size_t) (format - text));
            continue;
        }

        const char * start = format++;
        int flags = 0;
        int width = 0;
        int precision = -1;
        int size = 0;

        for (;; format++)
        {
            if (*format == '-')
            {
                flags |= FLAG_LEFT;
            }
            else if (*format == '+')
            {
                flags |= FLAG_PLUS;
            }
            else if (*format == ' ')
            {
                flags |= FLAG_SPACE;
            }
            else if (*format == '#')
            {
                flags |= FLAG_ALT;
            }
            else if (*format == '0')
            {
                flags |= FLAG_ZERO;
            }
            else
            {
                break;
            }
        }

        if (*format == '*')
        {
            width = va_arg(arguments, int);
            format++;

            if (width < 0)
            {
                flags |= FLAG_LEFT;
                width = -width;
            }
        }
        else
        {
            while (*format >= '0' && *format <= '9')
            {
                width = width * 10 + (*format++ - '0');
            }
        }

        if (*format == '.')
        {
            format++;
            precision = 0;

            if (*format == '*')
            {
                precision = va_arg(arguments, int);
                format++;
            }
            else
            {
                while (*format >= '0' && *format <= '9')
                {
                    precision = precision * 10 + (*format++ - '0');
                }
            }
        }

        switch (*format)
        {
            case 'h':
                size = (format[1] == 'h') ? SIZE_CHAR : SIZE_SHORT;
                format += (size == SIZE_CHAR) ? 2 : 1;
                break;

            case 'l':
                size = (format[1] == 'l') ? SIZE_LONG_LONG : SIZE_LONG;
                format += (size == SIZE_LONG_LONG) ? 2 : 1;
                break;

            case 'j':
                size = SIZE_LONG_LONG;
                format++;
                break;

            case 'z':
            case 't':
                size = SIZE_LONG;
                format++;
                break;

            case 'L':
                size = SIZE_LONG_DOUBLE;
                format++;
                break;

            default:
                break;
        }

        char conversion = *format++;

        switch (conversion)
        {
            case 'd':
            case 'i':
            {
                long long value;

                if (size == SIZE_LONG_LONG)
                {
                    value = va_arg(arguments, long long);
                }
                else if (size == SIZE_LONG)
                {
                    value = va_arg(arguments, long);
                }
                else
                {
                    value = va_arg(arguments, int);

                    if (size == SIZE_CHAR)
                    {
                        value = (signed char) value;
                    }
                    else if (size == SIZE_SHORT)
                    {
                        value = (short) value;
                    }
                }

                unsigned long long magnitude = (value < 0) ? 0 - (unsigned long long) value
                                                           : (unsigned long long) value;
                format_integer(&out, magnitude, value < 0, conversion, flags, width, precision);
                break;
            }

            case 'u':
            case 'o':
            case 'x':
            case 'X':
            {
                unsigned long long value;

                if (size == SIZE_LONG_LONG)
                {
                    value = va_arg(arguments, unsigned long long);
                }
                else if (size == SIZE_LONG)
                {
                    value = va_arg(arguments, unsigned long);
                }
                else
                {
                    value = va_arg(arguments, unsigned int);

                    if (size == SIZE_CHAR)
                    {
                        value = (unsigned char) value;
                    }
                    else if (size == SIZE_SHORT)
                    {
                        value = (unsigned short) value;
                    }
                }

                format_integer(&out, value, 0, conversion, flags, width, precision);
                break;
            }

            case 'p':
            {
                uintptr_t value = (uintptr_t) va_arg(arguments, void *);
                format_integer(&out, value, 0, 'p', flags | FLAG_ALT, width, 8);
                break;
            }

            case 'c':
            {
                char c = (char) va_arg(arguments, int);
                emit_field(&out, flags & ~FLAG_ZERO, width, "", 0, &c, 1);
                break;
            }

            case 's':
            {
                const char * text = va_arg(arguments, const char *);

                if (text == NULL)
                {
                    text = "(null)";
                }

                int length = (precision >= 0) ? (int) strnlen(text, (size_t) precision) : (int) strlen(text);
                emit_field(&out, flags & ~FLAG_ZERO, width, "", 0, text, length);
                break;
            }

            case 'f':
            case 'F':
            case 'e':
            case 'E':
            case 'g':
            case 'G':
            {
                long double value = (size == SIZE_LONG_DOUBLE) ? va_arg(arguments, long double)
                                                               : va_arg(arguments, double);
                format_float(&out, value, conversion, flags, width, precision);
                break;
            }

            case 'n':
            {
                void * where = va_arg(arguments, void *);

                if (size == SIZE_LONG_LONG)
                {
                    *(long long *) where = out.count;
                }
                else if (size == SIZE_LONG)
                {
                    *(long *) where = out.count;
                }
                else if (size == SIZE_SHORT)
                {
                    *(short *) where = (short) out.count;
                }
                else if (size == SIZE_CHAR)
                {
                    *(signed char *) where = (signed char) out.count;
                }
                else
                {
                    *(int *) where = out.count;
                }

                break;
            }

            case '%':
                emit(&out, "%", 1);
                break;

            default:
                // An unknown conversion is written as it is
                if (conversion == '\0')
                {
                    format--;
                }

                emit(&out, start, (size_t) (format - start));
                break;
        }
    }

    return out.count;
}
