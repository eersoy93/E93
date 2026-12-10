/* DESCRIPTION: E93 Standard C Library Integer Parsing Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdlib.h>

#include "clib.h"

// The value of a digit in bases up to 36, or 36 for another character
static int digit_value(int c)
{
    if (c >= '0' && c <= '9')
    {
        return c - '0';
    }

    if (c >= 'a' && c <= 'z')
    {
        return c - 'a' + 10;
    }

    if (c >= 'A' && c <= 'Z')
    {
        return c - 'A' + 10;
    }

    return 36;
}

unsigned long long clib_parse_integer(const char * text, char ** end, int base, int * negative, int * overflow)
{
    const char * p = text;
    unsigned long long value = 0;
    int digits = 0;

    *negative = 0;
    *overflow = 0;

    if (base < 0 || base == 1 || base > 36)
    {
        errno = EINVAL;

        if (end != NULL)
        {
            *end = (char *) text;
        }

        return 0;
    }

    while (isspace((unsigned char) *p))
    {
        p++;
    }

    if (*p == '+' || *p == '-')
    {
        *negative = (*p == '-');
        p++;
    }

    // "0x" only when a hexadecimal digit follows; else the "0" is the number
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && digit_value(p[2]) < 16)
    {
        p += 2;
        base = 16;
    }
    else if (base == 0)
    {
        base = (p[0] == '0') ? 8 : 10;
    }

    unsigned long long cutoff = ULLONG_MAX / (unsigned int) base;
    int last_digit = (int) (ULLONG_MAX % (unsigned int) base);

    for (int d = digit_value(*p); d < base; d = digit_value(*++p))
    {
        digits++;

        if (value > cutoff || (value == cutoff && d > last_digit))
        {
            *overflow = 1;
        }
        else
        {
            value = value * (unsigned int) base + (unsigned int) d;
        }
    }

    if (end != NULL)
    {
        *end = (char *) ((digits > 0) ? p : text);
    }

    return (digits > 0) ? value : 0;
}

// A signed value within min and max (min is -max - 1)
static long long signed_value(const char * text, char ** end, int base, long long max)
{
    int negative;
    int overflow;
    unsigned long long value = clib_parse_integer(text, end, base, &negative, &overflow);
    unsigned long long limit = (unsigned long long) max + (negative ? 1 : 0);

    if (overflow || value > limit)
    {
        errno = ERANGE;
        return negative ? -max - 1 : max;
    }

    return negative ? (long long) (0 - value) : (long long) value;
}

// An unsigned value up to max; a "-" negates it as an unsigned value
static unsigned long long unsigned_value(const char * text, char ** end, int base, unsigned long long max)
{
    int negative;
    int overflow;
    unsigned long long value = clib_parse_integer(text, end, base, &negative, &overflow);

    if (overflow || value > max)
    {
        errno = ERANGE;
        return max;
    }

    return negative ? (0 - value) & max : value;
}

long strtol(const char * text, char ** end, int base)
{
    return (long) signed_value(text, end, base, LONG_MAX);
}

unsigned long strtoul(const char * text, char ** end, int base)
{
    return (unsigned long) unsigned_value(text, end, base, ULONG_MAX);
}

long long strtoll(const char * text, char ** end, int base)
{
    return signed_value(text, end, base, LLONG_MAX);
}

unsigned long long strtoull(const char * text, char ** end, int base)
{
    return unsigned_value(text, end, base, ULLONG_MAX);
}

intmax_t strtoimax(const char * text, char ** end, int base)
{
    return signed_value(text, end, base, INTMAX_MAX);
}

uintmax_t strtoumax(const char * text, char ** end, int base)
{
    return unsigned_value(text, end, base, UINTMAX_MAX);
}

int atoi(const char * text)
{
    return (int) strtol(text, NULL, 10);
}

long atol(const char * text)
{
    return strtol(text, NULL, 10);
}

long long atoll(const char * text)
{
    return strtoll(text, NULL, 10);
}
