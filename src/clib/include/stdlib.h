/* DESCRIPTION: E93 Standard C Library General Utilities Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CLIB_STDLIB_H
#define CLIB_STDLIB_H

#include <stddef.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 32767
#define MB_CUR_MAX 1

typedef struct
{
    int quot;
    int rem;
} div_t;

typedef struct
{
    long quot;
    long rem;
} ldiv_t;

typedef struct
{
    long long quot;
    long long rem;
} lldiv_t;

// The memory of malloc() is a heap of CLIB_HEAP_SIZE bytes in the
// program's BSS (an application has at most 256 KB in all)
#define CLIB_HEAP_SIZE 65536

void * malloc(size_t size);
void * calloc(size_t count, size_t size);
void * realloc(void * memory, size_t size);
void free(void * memory);

// exit() runs the atexit() functions (at most 32, the last first), writes
// out the streams and ends the program; _Exit() and abort() do not
void exit(int code) __attribute__((noreturn));
void _Exit(int code) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));
int atexit(void (* function)(void));

// E93 has no environment for programs and no command processor for them:
// getenv() returns NULL and system() 0 ("none") for NULL, or -1
char * getenv(const char * name);
int system(const char * command);

int abs(int value);
long labs(long value);
long long llabs(long long value);
div_t div(int numerator, int denominator);
ldiv_t ldiv(long numerator, long denominator);
lldiv_t lldiv(long long numerator, long long denominator);

int atoi(const char * text);
long atol(const char * text);
long long atoll(const char * text);
double atof(const char * text);
long strtol(const char * text, char ** end, int base);
unsigned long strtoul(const char * text, char ** end, int base);
long long strtoll(const char * text, char ** end, int base);
unsigned long long strtoull(const char * text, char ** end, int base);
double strtod(const char * text, char ** end);
float strtof(const char * text, char ** end);
long double strtold(const char * text, char ** end);

int rand(void);
void srand(unsigned int seed);

void qsort(void * base, size_t count, size_t size, int (* compare)(const void *, const void *));
void * bsearch(const void * key, const void * base, size_t count, size_t size,
               int (* compare)(const void *, const void *));

// The characters are the bytes of the "C" locale
int mblen(const char * text, size_t size);
int mbtowc(wchar_t * character, const char * text, size_t size);
int wctomb(char * text, wchar_t character);
size_t mbstowcs(wchar_t * characters, const char * text, size_t count);
size_t wcstombs(char * text, const wchar_t * characters, size_t count);

#endif
