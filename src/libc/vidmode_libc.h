/* DESCRIPTION: E93 C Library Video Mode Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VIDMODE_LIBC_H
#define VIDMODE_LIBC_H

// Reads a video mode number (at most 3 digits) that ends with a space or
// the end of the string. Returns -1 if it is not such a number; whether
// the mode exists is checked with display_find_mode() (display.h).
int parse_video_mode_number(char * str);

// The VIDMODE command: lists the video modes of all devices or of one
// (VGA, SVGA, 8514, XGA, MCGA, EGA, CGA, MDA, PGC, HERCULES or OLIVETTI), or
// sets one with its number
void video_mode_command(char * arguments);

#endif
