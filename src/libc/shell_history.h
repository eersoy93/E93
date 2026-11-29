/* DESCRIPTION: E93 C Library Shell Command History Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SHELL_HISTORY_H
#define SHELL_HISTORY_H

#include <stddef.h>
#include <stdint.h>

// Number of lines kept; when it is full, the oldest line is forgotten
#define SHELL_HISTORY_SIZE 16

// Longest line, with its '\0' (the same as INPUT_BUFFER_SIZE in io.h)
#define SHELL_HISTORY_LINE_SIZE 512

// Adds a line as the newest one and stops browsing. Empty lines and lines
// that are the same as the newest one are not added.
void shell_history_add(char line[]);

// Stops browsing: the next shell_history_previous() returns the newest line
void shell_history_reset(void);

// Returns the line before the one shown, or NULL if there is no older line.
// On the first step back, the line being typed (current) is kept, so that
// shell_history_next() can give it back.
char * shell_history_previous(char current[]);

// Returns the line after the one shown, or the kept line being typed after
// the newest one. Returns NULL when not browsing.
char * shell_history_next(void);

// Number of lines in the history
uint32_t shell_history_count(void);

#endif
