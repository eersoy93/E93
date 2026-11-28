/* DESCRIPTION: E93 C Library VGA Mode Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VGA_LIBC_H
#define VGA_LIBC_H

// Reads a VGA mode number that ends with a space or the end of the string.
// Returns -1 if it is not a number or there is no such mode.
int parse_vga_mode_number(char * str);

// The VGAMODE command: lists the VGA modes, or sets one with its number
void vga_mode_command(char * arguments);

#endif
