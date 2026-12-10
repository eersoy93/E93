/* DESCRIPTION: E93 Standard C Library Character Types Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <ctype.h>

// The classes of the ASCII characters
#define C_CONTROL 0x01
#define C_SPACE   0x02
#define C_BLANK   0x04
#define C_PUNCT   0x08
#define C_DIGIT   0x10
#define C_UPPER   0x20
#define C_LOWER   0x40
#define C_HEX     0x80

static int class_of(int c)
{
    if (c < 0 || c > 0x7F)
    {
        return 0;
    }

    if (c == ' ')
    {
        return C_SPACE | C_BLANK;
    }

    if (c == '\t')
    {
        return C_CONTROL | C_SPACE | C_BLANK;
    }

    if (c >= '\n' && c <= '\r')
    {
        return C_CONTROL | C_SPACE;
    }

    if (c < 0x20 || c == 0x7F)
    {
        return C_CONTROL;
    }

    if (c >= '0' && c <= '9')
    {
        return C_DIGIT | C_HEX;
    }

    if (c >= 'A' && c <= 'Z')
    {
        return C_UPPER | ((c <= 'F') ? C_HEX : 0);
    }

    if (c >= 'a' && c <= 'z')
    {
        return C_LOWER | ((c <= 'f') ? C_HEX : 0);
    }

    return C_PUNCT;
}

int isalnum(int c)
{
    return (class_of(c) & (C_DIGIT | C_UPPER | C_LOWER)) != 0;
}

int isalpha(int c)
{
    return (class_of(c) & (C_UPPER | C_LOWER)) != 0;
}

int isblank(int c)
{
    return (class_of(c) & C_BLANK) != 0;
}

int iscntrl(int c)
{
    return (class_of(c) & C_CONTROL) != 0;
}

int isdigit(int c)
{
    return (class_of(c) & C_DIGIT) != 0;
}

int isgraph(int c)
{
    return (class_of(c) & (C_PUNCT | C_DIGIT | C_UPPER | C_LOWER)) != 0;
}

int islower(int c)
{
    return (class_of(c) & C_LOWER) != 0;
}

int isprint(int c)
{
    return c == ' ' || isgraph(c);
}

int ispunct(int c)
{
    return (class_of(c) & C_PUNCT) != 0;
}

int isspace(int c)
{
    return (class_of(c) & C_SPACE) != 0;
}

int isupper(int c)
{
    return (class_of(c) & C_UPPER) != 0;
}

int isxdigit(int c)
{
    return (class_of(c) & C_HEX) != 0;
}

int tolower(int c)
{
    return isupper(c) ? c - 'A' + 'a' : c;
}

int toupper(int c)
{
    return islower(c) ? c - 'a' + 'A' : c;
}
