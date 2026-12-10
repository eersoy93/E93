/* DESCRIPTION: E93 Standard C Library Formatted Input Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "clib.h"

// The conversions of scanf(): "*", the width, the sizes hh, h, l, ll, j, z,
// t and L, and d i u o x X p c s [ ] e f g E G a n and %. A number is
// read into a text of at most FIELD_SIZE - 1 characters first, which
// clib_parse_integer() or strtold() then converts.

#define FIELD_SIZE 128

#define SIZE_CHAR      1
#define SIZE_SHORT     2
#define SIZE_LONG      3
#define SIZE_LONG_LONG 4
#define SIZE_LONG_DOUBLE 5

struct input
{
    struct clib_scan_source * source;
    int consumed;
};

static int next(struct input * in)
{
    int c = in->source->get(in->source->context);

    if (c != EOF)
    {
        in->consumed++;
    }

    return c;
}

static void back(struct input * in, int c)
{
    if (c != EOF)
    {
        in->source->unget(c, in->source->context);
        in->consumed--;
    }
}

// Skips white space; returns the next character, which stays to be read
static int skip_space(struct input * in)
{
    int c;

    do
    {
        c = next(in);
    }
    while (c != EOF && isspace(c));

    back(in, c);
    return c;
}

static void store_integer(void * where, int size, unsigned long long value)
{
    switch (size)
    {
        case SIZE_CHAR:
            *(unsigned char *) where = (unsigned char) value;
            break;

        case SIZE_SHORT:
            *(unsigned short *) where = (unsigned short) value;
            break;

        case SIZE_LONG:
            *(unsigned long *) where = (unsigned long) value;
            break;

        case SIZE_LONG_LONG:
            *(unsigned long long *) where = value;
            break;

        default:
            *(unsigned int *) where = (unsigned int) value;
            break;
    }
}

static int is_digit_of(int c, unsigned int base)
{
    if (base == 16)
    {
        return isxdigit(c);
    }

    return c >= '0' && c < '0' + (int) base;
}

// The characters of an integer to field: returns their number
static int read_integer(struct input * in, char * field, int width, unsigned int base)
{
    int length = 0;
    int c = next(in);

    if ((c == '+' || c == '-') && length < width)
    {
        field[length++] = (char) c;
        c = next(in);
    }

    if (c == '0' && length < width && (base == 0 || base == 16))
    {
        field[length++] = (char) c;
        c = next(in);

        if ((c == 'x' || c == 'X') && length < width)
        {
            field[length++] = (char) c;
            c = next(in);
            base = 16;
        }
        else if (base == 0)
        {
            base = 8;
        }
    }

    if (base == 0)
    {
        base = 10;
    }

    while (c != EOF && length < width && is_digit_of(c, base))
    {
        field[length++] = (char) c;
        c = next(in);
    }

    back(in, c);
    field[length] = '\0';
    return length;
}

// The characters of a floating-point number to field
static int read_float(struct input * in, char * field, int width)
{
    int length = 0;
    int c = next(in);
    int point = 0;
    int digits = 0;

    if ((c == '+' || c == '-') && length < width)
    {
        field[length++] = (char) c;
        c = next(in);
    }

    // "inf", "infinity" and "nan" as letters
    if (c != EOF && (tolower(c) == 'i' || tolower(c) == 'n'))
    {
        while (c != EOF && isalpha(c) && length < width)
        {
            field[length++] = (char) c;
            c = next(in);
        }

        back(in, c);
        field[length] = '\0';
        return length;
    }

    while (c != EOF && length < width && (isdigit(c) || (c == '.' && !point)))
    {
        point |= (c == '.');
        digits += (c != '.');
        field[length++] = (char) c;
        c = next(in);
    }

    if (digits > 0 && (c == 'e' || c == 'E') && length < width)
    {
        field[length++] = (char) c;
        c = next(in);

        if ((c == '+' || c == '-') && length < width)
        {
            field[length++] = (char) c;
            c = next(in);
        }

        while (c != EOF && length < width && isdigit(c))
        {
            field[length++] = (char) c;
            c = next(in);
        }
    }

    back(in, c);
    field[length] = '\0';
    return length;
}

// The set of a %[ conversion, from after the "[": the characters in it,
// and the end of the conversion
static const char * read_set(const char * format, unsigned char set[32])
{
    int negate = 0;

    memset(set, 0, 32);

    if (*format == '^')
    {
        negate = 1;
        format++;
    }

    // A "]" at the start is in the set
    if (*format == ']')
    {
        set[']' / 8] |= (unsigned char) (1 << (']' % 8));
        format++;
    }

    for (; *format != '\0' && *format != ']'; format++)
    {
        unsigned char first = (unsigned char) *format;
        unsigned char last = first;

        if (format[1] == '-' && format[2] != ']' && format[2] != '\0')
        {
            last = (unsigned char) format[2];
            format += 2;
        }

        for (unsigned int c = first; c <= last; c++)
        {
            set[c / 8] |= (unsigned char) (1 << (c % 8));
        }
    }

    if (negate)
    {
        for (int i = 0; i < 32; i++)
        {
            set[i] = (unsigned char) ~set[i];
        }
    }

    return (*format == ']') ? format + 1 : format;
}

int clib_scan(struct clib_scan_source * source, const char * format, va_list arguments)
{
    struct input in = { source, 0 };
    int assigned = 0;
    int converted = 0;
    char field[FIELD_SIZE];

    while (*format != '\0')
    {
        if (isspace((unsigned char) *format))
        {
            skip_space(&in);
            format++;
            continue;
        }

        if (*format != '%' || format[1] == '%')
        {
            if (*format == '%')
            {
                format++;
                skip_space(&in);
            }

            int c = next(&in);

            if (c != (unsigned char) *format)
            {
                back(&in, c);
                return (c == EOF && converted == 0) ? EOF : assigned;
            }

            format++;
            continue;
        }

        format++;

        int suppress = 0;
        int width = 0;
        int size = 0;

        if (*format == '*')
        {
            suppress = 1;
            format++;
        }

        while (isdigit((unsigned char) *format))
        {
            width = width * 10 + (*format++ - '0');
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

        if (conversion == '\0')
        {
            break;
        }

        if (conversion == 'n')
        {
            if (!suppress)
            {
                store_integer(va_arg(arguments, void *), size, (unsigned long long) in.consumed);
            }

            continue;
        }

        if (conversion != 'c' && conversion != '[' && skip_space(&in) == EOF)
        {
            return (converted == 0) ? EOF : assigned;
        }

        switch (conversion)
        {
            case 'd':
            case 'i':
            case 'u':
            case 'o':
            case 'x':
            case 'X':
            case 'p':
            {
                unsigned int base = 10;

                if (conversion == 'i')
                {
                    base = 0;
                }
                else if (conversion == 'o')
                {
                    base = 8;
                }
                else if (conversion != 'd' && conversion != 'u')
                {
                    base = 16;
                }

                int limit = (width > 0 && width < FIELD_SIZE) ? width : FIELD_SIZE - 1;

                if (read_integer(&in, field, limit, base) == 0)
                {
                    return assigned;
                }

                int negative;
                int overflow;
                char * end;
                unsigned long long value = clib_parse_integer(field, &end, (int) base, &negative, &overflow);

                if (end == field)
                {
                    return assigned;
                }

                if (negative)
                {
                    value = 0 - value;
                }

                if (!suppress)
                {
                    void * where = va_arg(arguments, void *);
                    store_integer(where, (conversion == 'p') ? SIZE_LONG : size, value);
                    assigned++;
                }

                break;
            }

            case 'e':
            case 'E':
            case 'f':
            case 'F':
            case 'g':
            case 'G':
            case 'a':
            case 'A':
            {
                int limit = (width > 0 && width < FIELD_SIZE) ? width : FIELD_SIZE - 1;
                char * end;

                if (read_float(&in, field, limit) == 0)
                {
                    return assigned;
                }

                long double value = strtold(field, &end);

                if (end == field)
                {
                    return assigned;
                }

                if (!suppress)
                {
                    if (size == SIZE_LONG_DOUBLE)
                    {
                        *va_arg(arguments, long double *) = value;
                    }
                    else if (size == SIZE_LONG)
                    {
                        *va_arg(arguments, double *) = (double) value;
                    }
                    else
                    {
                        *va_arg(arguments, float *) = (float) value;
                    }

                    assigned++;
                }

                break;
            }

            case 'c':
            case 's':
            case '[':
            {
                unsigned char set[32];
                char * where = suppress ? NULL : va_arg(arguments, char *);
                int count = 0;
                int at_end = 0;

                if (conversion == '[')
                {
                    format = read_set(format, set);
                }

                if (width == 0)
                {
                    width = (conversion == 'c') ? 1 : 0x7FFFFFFF;
                }

                while (count < width)
                {
                    int c = next(&in);

                    at_end = (c == EOF);

                    if (c == EOF || (conversion == 's' && isspace(c)) ||
                        (conversion == '[' && !(set[c / 8] & (1 << (c % 8)))))
                    {
                        back(&in, c);
                        break;
                    }

                    if (where != NULL)
                    {
                        where[count] = (char) c;
                    }

                    count++;
                }

                if (count == 0 || (conversion == 'c' && count < width))
                {
                    return (count == 0 && converted == 0 && at_end) ? EOF : assigned;
                }

                if (where != NULL)
                {
                    if (conversion != 'c')
                    {
                        where[count] = '\0';
                    }

                    assigned++;
                }

                break;
            }

            default:
                return assigned;
        }

        converted++;
    }

    return assigned;
}
