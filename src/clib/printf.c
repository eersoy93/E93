/* DESCRIPTION: E93 Standard C Library Formatted Output Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stdio.h>
#include <string.h>

#include "clib.h"

// printf() and the others, with clib_format() (format.c)

struct stream_output
{
    FILE * stream;
    int failed;
};

static void put_stream(void * context, const char * text, size_t length)
{
    struct stream_output * output = (struct stream_output *) context;

    if (fwrite(text, length, 1, output->stream) != 1)
    {
        output->failed = 1;
    }
}

int vfprintf(FILE * stream, const char * format, va_list arguments)
{
    struct stream_output output = { stream, 0 };
    int count = clib_format(put_stream, &output, format, arguments);

    return output.failed ? -1 : count;
}

int vprintf(const char * format, va_list arguments)
{
    return vfprintf(stdout, format, arguments);
}

int fprintf(FILE * stream, const char * format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    int count = vfprintf(stream, format, arguments);
    va_end(arguments);
    return count;
}

int printf(const char * format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    int count = vfprintf(stdout, format, arguments);
    va_end(arguments);
    return count;
}

// A text of size bytes: what does not fit is counted but left out
struct text_output
{
    char * text;
    size_t size;
    size_t length;
};

static void put_text(void * context, const char * text, size_t length)
{
    struct text_output * output = (struct text_output * ) context;

    for (size_t i = 0; i < length; i++)
    {
        if (output->length + 1 < output->size)
        {
            output->text[output->length] = text[i];
        }

        output->length++;
    }
}

int vsnprintf(char * text, size_t size, const char * format, va_list arguments)
{
    struct text_output output = { text, size, 0 };
    int count = clib_format(put_text, &output, format, arguments);

    if (size > 0)
    {
        text[(output.length < size) ? output.length : size - 1] = '\0';
    }

    return count;
}

int vsprintf(char * text, const char * format, va_list arguments)
{
    return vsnprintf(text, (size_t) -1 / 2, format, arguments);
}

int snprintf(char * text, size_t size, const char * format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    int count = vsnprintf(text, size, format, arguments);
    va_end(arguments);
    return count;
}

int sprintf(char * text, const char * format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    int count = vsnprintf(text, (size_t) -1 / 2, format, arguments);
    va_end(arguments);
    return count;
}
