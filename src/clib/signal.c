/* DESCRIPTION: E93 Standard C Library Signals Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <errno.h>
#include <signal.h>
#include <stdlib.h>

#include "clib.h"

// The exit code of a program that a signal ends, as 128 + the signal
#define SIGNAL_EXIT_BASE 128

#define SIGNAL_COUNT 16

static clib_signal_handler handlers[SIGNAL_COUNT];

clib_signal_handler signal(int number, clib_signal_handler handler)
{
    if (number <= 0 || number >= SIGNAL_COUNT || handler == SIG_ERR)
    {
        errno = EINVAL;
        return SIG_ERR;
    }

    clib_signal_handler previous = handlers[number];
    handlers[number] = handler;
    return previous;
}

// A handler is called once: SIG_DFL is set again before it, as in the C
// standard. SIG_DFL ends the program without exit()'s work.
int raise(int number)
{
    if (number <= 0 || number >= SIGNAL_COUNT)
    {
        return -1;
    }

    clib_signal_handler handler = handlers[number];

    if (handler == SIG_IGN)
    {
        return 0;
    }

    if (handler == SIG_DFL)
    {
        _Exit(SIGNAL_EXIT_BASE + number);
    }

    handlers[number] = SIG_DFL;
    handler(number);
    return 0;
}

void abort(void)
{
    raise(SIGABRT);

    // Also when its handler returns or ignores it
    _Exit(SIGNAL_EXIT_BASE + SIGABRT);
}
