/* DESCRIPTION: E93 Shell Line Input Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef INPUT_H
#define INPUT_H

// Reads a line that the user types, with line editing and the command
// history, and returns it (INPUT_BUFFER_SIZE of libc/io.h at most). The
// returned text is kept until the next call.
char * input(void);

#endif
