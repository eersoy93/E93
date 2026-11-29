/* DESCRIPTION: E93 C Library Pager Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PAGER_H
#define PAGER_H

#include <stdint.h>

// The pager is for commands that may print more lines than the screen has.
// When the screen is full of new output, it shows PAGER_PROMPT on the last
// row and waits for a key: Q stops the output, any other key shows the next
// screen. So nothing scrolls away before it can be read.
//
// Call pager_start() at the start of a line, before the output, and print
// the output only with the functions below. They return FALSE once Q has
// been pressed and print nothing more after that, so a command can stop
// its work then, or just go on.

// Shorter than the 40 columns of the narrowest modes, so it stays in a row
#define PAGER_PROMPT "-- Press a key for more, Q to stop --"

void pager_start(void);

uint8_t pager_print_char(char character, char attribute);
uint8_t pager_print(char * str, char attribute);
uint8_t pager_println(char * str, char attribute);

#endif
