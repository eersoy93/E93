/* DESCRIPTION: E93 Standard C Library Signals Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CLIB_SIGNAL_H
#define CLIB_SIGNAL_H

// Signals are only raised by raise() and abort(): an exception in user
// mode still stops the program in the kernel

typedef int sig_atomic_t;
typedef void (* clib_signal_handler)(int);

#define SIG_DFL ((clib_signal_handler) 0)
#define SIG_IGN ((clib_signal_handler) 1)
#define SIG_ERR ((clib_signal_handler) -1)

#define SIGINT   2
#define SIGILL   4
#define SIGABRT  6
#define SIGFPE   8
#define SIGSEGV 11
#define SIGTERM 15

clib_signal_handler signal(int number, clib_signal_handler handler);
int raise(int number);

#endif
