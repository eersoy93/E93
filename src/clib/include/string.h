/* DESCRIPTION: E93 Standard C Library String Handling Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CLIB_STRING_H
#define CLIB_STRING_H

#include <stddef.h>

// memcpy(), memmove(), memset() and memcmp() are those of libc/builtins.c,
// which GCC may call itself

void * memcpy(void * destination, const void * source, size_t count);
void * memmove(void * destination, const void * source, size_t count);
void * memset(void * destination, int value, size_t count);
int memcmp(const void * first, const void * second, size_t count);
void * memchr(const void * memory, int value, size_t count);

size_t strlen(const char * text);
size_t strnlen(const char * text, size_t size);
char * strcpy(char * destination, const char * source);
char * strncpy(char * destination, const char * source, size_t count);
char * strcat(char * destination, const char * source);
char * strncat(char * destination, const char * source, size_t count);
int strcmp(const char * first, const char * second);
int strncmp(const char * first, const char * second, size_t count);
int strcoll(const char * first, const char * second);
size_t strxfrm(char * destination, const char * source, size_t size);
char * strchr(const char * text, int c);
char * strrchr(const char * text, int c);
char * strstr(const char * text, const char * part);
char * strpbrk(const char * text, const char * characters);
size_t strspn(const char * text, const char * characters);
size_t strcspn(const char * text, const char * characters);
char * strtok(char * text, const char * separators);
char * strdup(const char * text);
char * strerror(int number);

#endif
