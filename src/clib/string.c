/* DESCRIPTION: E93 Standard C Library String Handling Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <string.h>

// memcpy(), memmove(), memset() and memcmp() are in libc/builtins.c, which
// is a part of E93CLIB.a too

void * memchr(const void * memory, int value, size_t count)
{
    const unsigned char * bytes = (const unsigned char *) memory;

    for (size_t i = 0; i < count; i++)
    {
        if (bytes[i] == (unsigned char) value)
        {
            return (void *) (bytes + i);
        }
    }

    return NULL;
}

size_t strlen(const char * text)
{
    size_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    return length;
}

size_t strnlen(const char * text, size_t size)
{
    size_t length = 0;

    while (length < size && text[length] != '\0')
    {
        length++;
    }

    return length;
}

char * strcpy(char * destination, const char * source)
{
    size_t i = 0;

    do
    {
        destination[i] = source[i];
    }
    while (source[i++] != '\0');

    return destination;
}

// Copies at most count characters and fills the rest of them with NULs
char * strncpy(char * destination, const char * source, size_t count)
{
    size_t i = 0;

    for (; i < count && source[i] != '\0'; i++)
    {
        destination[i] = source[i];
    }

    for (; i < count; i++)
    {
        destination[i] = '\0';
    }

    return destination;
}

char * strcat(char * destination, const char * source)
{
    strcpy(destination + strlen(destination), source);
    return destination;
}

char * strncat(char * destination, const char * source, size_t count)
{
    char * end = destination + strlen(destination);
    size_t i = 0;

    for (; i < count && source[i] != '\0'; i++)
    {
        end[i] = source[i];
    }

    end[i] = '\0';
    return destination;
}

int strcmp(const char * first, const char * second)
{
    return strncmp(first, second, (size_t) -1);
}

// The characters are compared as unsigned char
int strncmp(const char * first, const char * second, size_t count)
{
    for (size_t i = 0; i < count; i++)
    {
        unsigned char a = (unsigned char) first[i];
        unsigned char b = (unsigned char) second[i];

        if (a != b)
        {
            return (a < b) ? -1 : 1;
        }

        if (a == '\0')
        {
            break;
        }
    }

    return 0;
}

// The "C" locale compares the bytes
int strcoll(const char * first, const char * second)
{
    return strcmp(first, second);
}

size_t strxfrm(char * destination, const char * source, size_t size)
{
    size_t length = strlen(source);

    if (length < size)
    {
        strcpy(destination, source);
    }

    return length;
}

char * strchr(const char * text, int c)
{
    for (;; text++)
    {
        if (*text == (char) c)
        {
            return (char *) text;
        }

        if (*text == '\0')
        {
            return NULL;
        }
    }
}

char * strrchr(const char * text, int c)
{
    const char * found = NULL;

    for (;; text++)
    {
        if (*text == (char) c)
        {
            found = text;
        }

        if (*text == '\0')
        {
            return (char *) found;
        }
    }
}

char * strstr(const char * text, const char * part)
{
    size_t length = strlen(part);

    for (; *text != '\0' || length == 0; text++)
    {
        if (strncmp(text, part, length) == 0)
        {
            return (char *) text;
        }
    }

    return NULL;
}

size_t strspn(const char * text, const char * characters)
{
    size_t length = 0;

    while (text[length] != '\0' && strchr(characters, text[length]) != NULL)
    {
        length++;
    }

    return length;
}

size_t strcspn(const char * text, const char * characters)
{
    size_t length = 0;

    while (text[length] != '\0' && strchr(characters, text[length]) == NULL)
    {
        length++;
    }

    return length;
}

char * strpbrk(const char * text, const char * characters)
{
    text += strcspn(text, characters);
    return (*text != '\0') ? (char *) text : NULL;
}

// Where the next call with NULL goes on
static char * token_next = NULL;

char * strtok(char * text, const char * separators)
{
    if (text == NULL)
    {
        text = token_next;
    }

    if (text == NULL)
    {
        return NULL;
    }

    text += strspn(text, separators);

    if (*text == '\0')
    {
        token_next = NULL;
        return NULL;
    }

    char * end = text + strcspn(text, separators);

    if (*end == '\0')
    {
        token_next = NULL;
    }
    else
    {
        *end = '\0';
        token_next = end + 1;
    }

    return text;
}
