/* DESCRIPTION: E93 Standard C Library Nonlocal Jumps Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CLIB_SETJMP_H
#define CLIB_SETJMP_H

// EBX, ESI, EDI, EBP, ESP and the return address (clib/setjmp.asm)
typedef unsigned long jmp_buf[6];

int setjmp(jmp_buf environment) __attribute__((returns_twice));
void longjmp(jmp_buf environment, int value) __attribute__((noreturn));

#endif
