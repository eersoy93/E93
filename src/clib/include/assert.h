/* DESCRIPTION: E93 Standard C Library Assertion Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// assert.h may be included again with or without NDEBUG
#undef assert

#ifdef NDEBUG
#define assert(expression) ((void) 0)
#else
// Prints the expression, the file, the line and the function, and aborts
void clib_assert_fail(const char * expression, const char * file, int line, const char * function)
    __attribute__((noreturn));
#define assert(expression) \
    ((expression) ? (void) 0 : clib_assert_fail(#expression, __FILE__, __LINE__, __func__))
#endif

#ifndef __cplusplus
#define static_assert _Static_assert
#endif
