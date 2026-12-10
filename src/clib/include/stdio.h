/* DESCRIPTION: E93 Standard C Library Input and Output Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CLIB_STDIO_H
#define CLIB_STDIO_H

#include <stddef.h>

#define __need___va_list
#include <stdarg.h>

// The streams of a program: stdin reads the keyboard a line at a time
// (shown as it is typed; Backspace takes back a character, Enter ends the
// line and Ctrl+C ends the input), stdout and stderr write to the console
// (in OUTPUT_COLOR and ERROR_COLOR), and fopen() opens the files of the
// kernel (E93_SYS_FILE_). E93 writes a file only at its end: "w" makes it
// empty, and "a", "w" and the "+" modes always write at the end. Text and
// binary streams are the same. The streams are written out by fflush(),
// fclose(), exit() and the return from main().

typedef struct clib_file FILE;
typedef long long fpos_t;

#define BUFSIZ 512
#define EOF (-1)
#define FOPEN_MAX 8         // E93_FILE_HANDLES_PER_PROCESS
#define FILENAME_MAX 1024
#define L_tmpnam 16
#define TMP_MAX 65536

#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

extern FILE * const stdin;
extern FILE * const stdout;
extern FILE * const stderr;

FILE * fopen(const char * path, const char * mode);
FILE * freopen(const char * path, const char * mode, FILE * stream);
int fclose(FILE * stream);
int fflush(FILE * stream);
int setvbuf(FILE * stream, char * buffer, int mode, size_t size);
void setbuf(FILE * stream, char * buffer);

size_t fread(void * buffer, size_t size, size_t count, FILE * stream);
size_t fwrite(const void * buffer, size_t size, size_t count, FILE * stream);
int fgetc(FILE * stream);
int getc(FILE * stream);
int getchar(void);
int ungetc(int c, FILE * stream);
char * fgets(char * text, int size, FILE * stream);
int fputc(int c, FILE * stream);
int putc(int c, FILE * stream);
int putchar(int c);
int fputs(const char * text, FILE * stream);
int puts(const char * text);

int fseek(FILE * stream, long offset, int whence);
long ftell(FILE * stream);
void rewind(FILE * stream);
int fgetpos(FILE * stream, fpos_t * position);
int fsetpos(FILE * stream, const fpos_t * position);
int feof(FILE * stream);
int ferror(FILE * stream);
void clearerr(FILE * stream);
void perror(const char * text);

int remove(const char * path);
int rename(const char * source, const char * destination);
FILE * tmpfile(void);
char * tmpnam(char * name);

int printf(const char * format, ...) __attribute__((format(printf, 1, 2)));
int fprintf(FILE * stream, const char * format, ...) __attribute__((format(printf, 2, 3)));
int sprintf(char * text, const char * format, ...) __attribute__((format(printf, 2, 3)));
int snprintf(char * text, size_t size, const char * format, ...) __attribute__((format(printf, 3, 4)));
int vprintf(const char * format, __gnuc_va_list arguments);
int vfprintf(FILE * stream, const char * format, __gnuc_va_list arguments);
int vsprintf(char * text, const char * format, __gnuc_va_list arguments);
int vsnprintf(char * text, size_t size, const char * format, __gnuc_va_list arguments);

int scanf(const char * format, ...) __attribute__((format(scanf, 1, 2)));
int fscanf(FILE * stream, const char * format, ...) __attribute__((format(scanf, 2, 3)));
int sscanf(const char * text, const char * format, ...) __attribute__((format(scanf, 2, 3)));
int vscanf(const char * format, __gnuc_va_list arguments);
int vfscanf(FILE * stream, const char * format, __gnuc_va_list arguments);
int vsscanf(const char * text, const char * format, __gnuc_va_list arguments);

#endif
