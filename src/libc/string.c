/* DESCRIPTION: E93 C Library String Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "string.h"

#include <stddef.h>

static const char hex_digits[] = "0123456789ABCDEF";

static int is_space(char character)
{
    return character == ' ' || character == '\t' || character == '\n' ||
           character == '\v' || character == '\f' || character == '\r';
}

// Returns 1 if str begins with prefix
static int starts_with(const char * str, const char * prefix)
{
    for (; *prefix != '\0'; str++, prefix++)
    {
        if (*str != *prefix)
        {
            return 0;
        }
    }

    return 1;
}

void int_to_ascii(int32_t n, char str[])
{
    // The digits come out lowest first, so collect them in a scratch buffer
    // and copy them out in reverse. 2^31 has 10 decimal digits.
    char digits[10];
    uint32_t digit_count = 0;

    // Work on the unsigned magnitude so that INT32_MIN does not overflow
    uint32_t magnitude = (n < 0) ? 0u - (uint32_t) n : (uint32_t) n;

    do
    {
        digits[digit_count++] = (char) ('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude != 0);

    char * out = str;

    if (n < 0)
    {
        *out++ = '-';
    }

    while (digit_count > 0)
    {
        *out++ = digits[--digit_count];
    }

    *out = '\0';
}

void hex_to_ascii(uint32_t n, char str[])
{
    char * out = str;

    *out++ = '0';
    *out++ = 'x';

    // Skip leading zero nibbles, but always print the lowest one
    int shift = 28;
    while (shift > 0 && ((n >> shift) & 0xF) == 0)
    {
        shift -= 4;
    }

    for (; shift >= 0; shift -= 4)
    {
        *out++ = hex_digits[(n >> shift) & 0xF];
    }

    *out = '\0';
}

void reverse(char str[])
{
    uint16_t length = strlen(str);

    if (length < 2)
    {
        return;
    }

    char * left = str;
    char * right = str + length - 1;

    while (left < right)
    {
        char swapped = *left;
        *left++ = *right;
        *right-- = swapped;
    }
}

uint16_t strlen(char str[])
{
    const char * end = str;

    while (*end != '\0')
    {
        end++;
    }

    return (uint16_t) (end - str);
}

void append(char str[], char n)
{
    char * end = str + strlen(str);

    end[0] = n;
    end[1] = '\0';
}

void strcat(char str_1[], char str_2[])
{
    char * out = str_1 + strlen(str_1);

    while ((*out++ = *str_2++) != '\0')
    {
    }
}

void backspace(char str[])
{
    uint16_t length = strlen(str);

    if (length > 0)
    {
        str[length - 1] = '\0';
    }
}

int32_t strcmp(char str_1[], char str_2[])
{
    const unsigned char * a = (const unsigned char *) str_1;
    const unsigned char * b = (const unsigned char *) str_2;

    while (*a != '\0' && *a == *b)
    {
        a++;
        b++;
    }

    return (int32_t) *a - (int32_t) *b;
}

char * strstr(char str[], char substr[])
{
    // Try every start position, including the terminator so that an empty
    // substr matches an empty str
    for (char * start = str; ; start++)
    {
        if (starts_with(start, substr))
        {
            return start;
        }

        if (*start == '\0')
        {
            return NULL;
        }
    }
}

int atoi(char str[])
{
    const char * cursor = str;
    int negative = 0;
    uint32_t value = 0;

    while (is_space(*cursor))
    {
        cursor++;
    }

    if (*cursor == '-' || *cursor == '+')
    {
        negative = (*cursor == '-');
        cursor++;
    }

    // Stop at the first character that is not a digit
    while (*cursor >= '0' && *cursor <= '9')
    {
        value = value * 10 + (uint32_t) (*cursor - '0');
        cursor++;
    }

    return (int) (negative ? 0u - value : value);
}

void str_to_upper(char str[])
{
    for (char * cursor = str; *cursor != '\0'; cursor++)
    {
        if (*cursor >= 'a' && *cursor <= 'z')
        {
            *cursor = (char) (*cursor - 'a' + 'A');
        }
    }
}
