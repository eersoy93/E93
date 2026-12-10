/* DESCRIPTION: E93 Standard C Library Formatted Input Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stdio.h>

#include "clib.h"

// scanf() and the others, with clib_scan() (scan.c)

static int get_stream(void * context)
{
    return fgetc((FILE *) context);
}

static void unget_stream(int c, void * context)
{
    ungetc(c, (FILE *) context);
}

int vfscanf(FILE * stream, const char * format, va_list arguments)
{
    struct clib_scan_source source = { get_stream, unget_stream, stream };

    return clib_scan(&source, format, arguments);
}

int vscanf(const char * format, va_list arguments)
{
    return vfscanf(stdin, format, arguments);
}

int fscanf(FILE * stream, const char * format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    int count = vfscanf(stream, format, arguments);
    va_end(arguments);
    return count;
}

int scanf(const char * format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    int count = vfscanf(stdin, format, arguments);
    va_end(arguments);
    return count;
}

// A text as the source: the pointer to its next character
static int get_text(void * context)
{
    const unsigned char ** text = (const unsigned char **) context;

    return (**text != '\0') ? *(*text)++ : EOF;
}

static void unget_text(int c, void * context)
{
    (void) c;
    (*(const unsigned char **) context)--;
}

int vsscanf(const char * text, const char * format, va_list arguments)
{
    const unsigned char * position = (const unsigned char *) text;
    struct clib_scan_source source = { get_text, unget_text, &position };

    return clib_scan(&source, format, arguments);
}

int sscanf(const char * text, const char * format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    int count = vsscanf(text, format, arguments);
    va_end(arguments);
    return count;
}
