/* DESCRIPTION: E93 Standard C Library General Utilities Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

int abs(int value)
{
    return (value < 0) ? -value : value;
}

long labs(long value)
{
    return (value < 0) ? -value : value;
}

long long llabs(long long value)
{
    return (value < 0) ? -value : value;
}

intmax_t imaxabs(intmax_t value)
{
    return (value < 0) ? -value : value;
}

div_t div(int numerator, int denominator)
{
    div_t result = { numerator / denominator, numerator % denominator };
    return result;
}

ldiv_t ldiv(long numerator, long denominator)
{
    ldiv_t result = { numerator / denominator, numerator % denominator };
    return result;
}

lldiv_t lldiv(long long numerator, long long denominator)
{
    lldiv_t result = { numerator / denominator, numerator % denominator };
    return result;
}

imaxdiv_t imaxdiv(intmax_t numerator, intmax_t denominator)
{
    imaxdiv_t result = { numerator / denominator, numerator % denominator };
    return result;
}

// The generator of the example of the C standard
static unsigned long random_next = 1;

int rand(void)
{
    random_next = random_next * 1103515245UL + 12345UL;
    return (int) ((random_next / 65536UL) % 32768UL);
}

void srand(unsigned int seed)
{
    random_next = seed;
}

static void swap(unsigned char * a, unsigned char * b, size_t size)
{
    for (size_t i = 0; i < size; i++)
    {
        unsigned char byte = a[i];
        a[i] = b[i];
        b[i] = byte;
    }
}

// Moves the element at root down the heap of count elements until it is
// not smaller than its children
static void sift_down(unsigned char * base, size_t root, size_t count, size_t size,
                      int (* compare)(const void *, const void *))
{
    while (2 * root + 1 < count)
    {
        size_t child = 2 * root + 1;

        if (child + 1 < count && compare(base + child * size, base + (child + 1) * size) < 0)
        {
            child++;
        }

        if (compare(base + root * size, base + child * size) >= 0)
        {
            return;
        }

        swap(base + root * size, base + child * size, size);
        root = child;
    }
}

// Heapsort: no recursion and no memory of its own
void qsort(void * base, size_t count, size_t size, int (* compare)(const void *, const void *))
{
    unsigned char * bytes = (unsigned char *) base;

    if (count < 2 || size == 0)
    {
        return;
    }

    for (size_t i = count / 2; i > 0; i--)
    {
        sift_down(bytes, i - 1, count, size, compare);
    }

    for (size_t end = count - 1; end > 0; end--)
    {
        swap(bytes, bytes + end * size, size);
        sift_down(bytes, 0, end, size, compare);
    }
}

void * bsearch(const void * key, const void * base, size_t count, size_t size,
               int (* compare)(const void *, const void *))
{
    const unsigned char * bytes = (const unsigned char *) base;
    size_t low = 0;
    size_t high = count;

    while (low < high)
    {
        size_t middle = low + (high - low) / 2;
        int order = compare(key, bytes + middle * size);

        if (order == 0)
        {
            return (void *) (bytes + middle * size);
        }

        if (order < 0)
        {
            high = middle;
        }
        else
        {
            low = middle + 1;
        }
    }

    return NULL;
}

// A character is a byte

int mblen(const char * text, size_t size)
{
    if (text == NULL)
    {
        return 0;
    }

    if (size == 0)
    {
        return -1;
    }

    return (*text != '\0') ? 1 : 0;
}

int mbtowc(wchar_t * character, const char * text, size_t size)
{
    if (text == NULL)
    {
        return 0;
    }

    if (size == 0)
    {
        return -1;
    }

    if (character != NULL)
    {
        *character = (unsigned char) *text;
    }

    return (*text != '\0') ? 1 : 0;
}

int wctomb(char * text, wchar_t character)
{
    if (text == NULL)
    {
        return 0;
    }

    if (character < 0 || character > 0xFF)
    {
        return -1;
    }

    *text = (char) character;
    return 1;
}

size_t mbstowcs(wchar_t * characters, const char * text, size_t count)
{
    size_t i = 0;

    for (; text[i] != '\0'; i++)
    {
        if (characters != NULL)
        {
            if (i >= count)
            {
                return count;
            }

            characters[i] = (unsigned char) text[i];
        }
    }

    if (characters != NULL && i < count)
    {
        characters[i] = 0;
    }

    return i;
}

size_t wcstombs(char * text, const wchar_t * characters, size_t count)
{
    size_t i = 0;

    for (; characters[i] != 0; i++)
    {
        if (characters[i] < 0 || characters[i] > 0xFF)
        {
            return (size_t) -1;
        }

        if (text != NULL)
        {
            if (i >= count)
            {
                return count;
            }

            text[i] = (char) characters[i];
        }
    }

    if (text != NULL && i < count)
    {
        text[i] = '\0';
    }

    return i;
}
