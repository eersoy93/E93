/* DESCRIPTION: E93 Standard C Library Floating-Point Parsing Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <stdint.h>
#include <stdlib.h>

#include "clib.h"

// The decimal numbers are read into a 64-bit integer (at most 19 digits,
// which a long double holds exactly) and a power of 10, and multiplied
// with the powers of float.c; the hexadecimal ones ("0x1.8p3") into a
// 64-bit integer and a power of 2.

#define DECIMAL_DIGITS_MAX 19
#define HEX_DIGITS_MAX 16

// value * 10 ^ power
static long double scale_decimal(long double value, int power)
{
    int negative = (power < 0);
    unsigned int magnitude = negative ? (unsigned int) -power : (unsigned int) power;

    if (value == 0.0L)
    {
        return value;
    }

    if (magnitude >= (1U << CLIB_POWER_COUNT))
    {
        return negative ? 0.0L : __builtin_huge_vall();
    }

    for (int i = 0; i < CLIB_POWER_COUNT; i++)
    {
        if (magnitude & (1U << i))
        {
            value = negative ? value / clib_powers_of_ten[i] : value * clib_powers_of_ten[i];
        }
    }

    return value;
}

// value * 2 ^ power
static long double scale_binary(long double value, long power)
{
    while (power >= 32 && value != 0.0L && !__builtin_isinf(value))
    {
        value *= 4294967296.0L;
        power -= 32;
    }

    while (power <= -32 && value != 0.0L)
    {
        value /= 4294967296.0L;
        power += 32;
    }

    return (power >= 0) ? value * (long double) (1UL << power) : value / (long double) (1UL << -power);
}

static int hex_value(int c)
{
    if (c >= '0' && c <= '9')
    {
        return c - '0';
    }

    c = tolower(c);
    return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}

// "inf", "infinity" or "nan" (any case): the characters, or 0
static int match_word(const char * text, const char * word)
{
    int i = 0;

    for (; word[i] != '\0'; i++)
    {
        if (tolower((unsigned char) text[i]) != word[i])
        {
            return 0;
        }
    }

    return i;
}

// The exponent after "e" or "p": adds it to *power and returns the
// characters, or 0 without one
static int read_exponent(const char * text, long * power)
{
    const char * p = text + 1;
    int negative = 0;
    long value = 0;

    if (*p == '+' || *p == '-')
    {
        negative = (*p == '-');
        p++;
    }

    if (!isdigit((unsigned char) *p))
    {
        return 0;
    }

    while (isdigit((unsigned char) *p))
    {
        if (value < 100000)
        {
            value = value * 10 + (*p - '0');
        }

        p++;
    }

    *power += negative ? -value : value;
    return (int) (p - text);
}

long double strtold(const char * text, char ** end)
{
    const char * p = text;
    int negative = 0;
    long double value;

    while (isspace((unsigned char) *p))
    {
        p++;
    }

    if (*p == '+' || *p == '-')
    {
        negative = (*p == '-');
        p++;
    }

    int length;

    if ((length = match_word(p, "inf")) != 0)
    {
        p += length;
        p += match_word(p, "inity");
        value = __builtin_huge_vall();
    }
    else if ((length = match_word(p, "nan")) != 0)
    {
        p += length;
        value = __builtin_nanl("");
    }
    else
    {
        int hex = (p[0] == '0' && (p[1] == 'x' || p[1] == 'X') &&
                   (hex_value(p[2]) >= 0 || (p[2] == '.' && hex_value(p[3]) >= 0)));
        unsigned int base = hex ? 16 : 10;
        int kept_max = hex ? HEX_DIGITS_MAX : DECIMAL_DIGITS_MAX;
        uint64_t mantissa = 0;
        long power = 0;
        int digits = 0;
        int kept = 0;
        int point = 0;

        if (hex)
        {
            p += 2;
        }

        for (;; p++)
        {
            int digit = hex ? hex_value(*p) : (isdigit((unsigned char) *p) ? *p - '0' : -1);

            if (*p == '.' && !point)
            {
                point = 1;
                continue;
            }

            if (digit < 0)
            {
                break;
            }

            digits++;

            // The digits that are not kept still count before the point,
            // and the kept ones after it lower the power
            if (kept < kept_max && (kept > 0 || digit != 0))
            {
                mantissa = mantissa * base + (unsigned int) digit;
                kept++;
                power -= point ? 1 : 0;
            }
            else if (kept >= kept_max)
            {
                power += point ? 0 : 1;
            }
            else
            {
                power -= point ? 1 : 0;
            }
        }

        if (digits == 0)
        {
            if (end != NULL)
            {
                *end = (char *) text;
            }

            return 0.0L;
        }

        if (hex)
        {
            power *= 4;

            if (*p == 'p' || *p == 'P')
            {
                p += read_exponent(p, &power);
            }

            value = scale_binary((long double) mantissa, power);
        }
        else
        {
            if (*p == 'e' || *p == 'E')
            {
                p += read_exponent(p, &power);
            }

            if (power > 100000)
            {
                power = 100000;
            }
            else if (power < -100000)
            {
                power = -100000;
            }

            value = scale_decimal((long double) mantissa, (int) power);
        }

        if (__builtin_isinf(value) || (value == 0.0L && mantissa != 0))
        {
            errno = ERANGE;
        }
    }

    if (end != NULL)
    {
        *end = (char *) p;
    }

    return negative ? -value : value;
}

double strtod(const char * text, char ** end)
{
    long double value = strtold(text, end);
    long double magnitude = (value < 0) ? -value : value;

    if (magnitude > DBL_MAX && !__builtin_isinf(value))
    {
        errno = ERANGE;
        return (value < 0) ? -__builtin_huge_val() : __builtin_huge_val();
    }

    if (magnitude != 0.0L && magnitude < DBL_MIN)
    {
        errno = ERANGE;
    }

    return (double) value;
}

float strtof(const char * text, char ** end)
{
    long double value = strtold(text, end);
    long double magnitude = (value < 0) ? -value : value;

    if (magnitude > FLT_MAX && !__builtin_isinf(value))
    {
        errno = ERANGE;
        return (value < 0) ? -__builtin_huge_valf() : __builtin_huge_valf();
    }

    if (magnitude != 0.0L && magnitude < FLT_MIN)
    {
        errno = ERANGE;
    }

    return (float) value;
}

double atof(const char * text)
{
    return strtod(text, NULL);
}
