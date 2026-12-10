/* DESCRIPTION: E93 Standard C Library Program Termination Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stdlib.h>

#include "clib.h"

#define ATEXIT_MAX 32

static void (* exit_functions[ATEXIT_MAX])(void);
static int exit_function_count = 0;

int atexit(void (* function)(void))
{
    if (exit_function_count >= ATEXIT_MAX)
    {
        return -1;
    }

    exit_functions[exit_function_count++] = function;
    return 0;
}

// Called by e93_exit() (user/e93.c): the last one first, each once
void e93_clib_run_atexit(void)
{
    while (exit_function_count > 0)
    {
        exit_functions[--exit_function_count]();
    }
}

// e93_exit() runs the atexit() functions and writes out the streams
void exit(int code)
{
    e93_exit(code);
}

// The system call itself, without the work of e93_exit()
void _Exit(int code)
{
    asm volatile("int $0x80" : : "a" (E93_SYS_EXIT), "b" ((uint32_t) code) : "memory");

    while (1)
    {
    }
}

char * getenv(const char * name)
{
    (void) name;
    return NULL;
}

int system(const char * command)
{
    return (command == NULL) ? 0 : -1;
}
