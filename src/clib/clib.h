/* DESCRIPTION: E93 Standard C Library Internal Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CLIB_H
#define CLIB_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../user/e93.h"

// For the files of src/clib only: what they share

// The errno value of a result of the kernel's file calls (0 if it is not
// an error); clib_file_result() sets errno from it and returns 1 for an
// error
int clib_errno_of(uint32_t result);
int clib_file_result(uint32_t result);

// A stream (FILE)
#define CLIB_FILE_DISK    1     // A file of the kernel
#define CLIB_FILE_KEYS    2     // stdin
#define CLIB_FILE_CONSOLE 3     // stdout and stderr

#define CLIB_FLAG_READ    0x01
#define CLIB_FLAG_WRITE   0x02
#define CLIB_FLAG_EOF     0x04
#define CLIB_FLAG_ERROR   0x08
#define CLIB_FLAG_WRITING 0x10  // The buffer holds bytes to write, else bytes read
#define CLIB_FLAG_TEMP    0x20  // tmpfile(): deleted when it is closed

struct clib_file
{
    uint8_t kind;               // CLIB_FILE_, 0 for a free one
    uint8_t flags;              // CLIB_FLAG_
    uint8_t mode;               // _IOFBF, _IOLBF or _IONBF
    uint8_t color;              // Of the console
    uint32_t handle;            // Of the kernel
    unsigned char * buffer;
    size_t size;                // Of the buffer
    size_t start;               // The next byte read
    size_t end;                 // The bytes in the buffer
    int pushed;                 // ungetc(), or EOF
    char temp_name[L_tmpnam];
    unsigned char own_buffer[BUFSIZ];
};

// Writes out the bytes that the stream keeps to write: 0, or EOF after an
// error
int clib_flush(FILE * stream);

// The formatting of printf() (format.c): put() gets the text in parts;
// returns the number of characters, or -1 if the format cannot be done
typedef void (* clib_put_function)(void * context, const char * text, size_t length);
int clib_format(clib_put_function put, void * context, const char * format, va_list arguments);

// The reading of scanf() (scan.c) from a source of characters: get()
// returns the next one or EOF, unget() gives one back
struct clib_scan_source
{
    int (* get)(void * context);
    void (* unget)(int c, void * context);
    void * context;
};

int clib_scan(struct clib_scan_source * source, const char * format, va_list arguments);

// The parsing of the integers of strtol() and of scanf() (strtol.c): the
// value without its sign, *negative for a "-", and *end after the
// digits (the text itself if it has none); *overflow if the value does
// not fit in 64 bits
unsigned long long clib_parse_integer(const char * text, char ** end, int base, int * negative, int * overflow);

// For e93_exit() (user/e93.c): the atexit() functions (exit.c), and the
// streams written out (file.c)
void e93_clib_run_atexit(void);
void e93_clib_flush_all(void);

// The floating point of printf() (float.c), for x positive and finite:
// clib_float_exponent() gives the power of 10 of its first digit, and
// clib_float_digits() writes count digits of it, rounded (after the first
// CLIB_FLOAT_DIGITS they are 0), as d1.d2d3... * 10 ^ *exponent. With a
// count of 0, it writes "1" and makes *exponent one more if x rounds up
// to that, and returns 0 digits otherwise. Returns the digits written.
#define CLIB_FLOAT_DIGITS 17
int clib_float_exponent(long double x);
int clib_float_digits(long double x, int count, char * digits, int * exponent);

// 10 ^ (2 ^ i), for i up to CLIB_POWER_COUNT - 1 (float.c)
#define CLIB_POWER_COUNT 13
extern const long double clib_powers_of_ten[CLIB_POWER_COUNT];

#endif
