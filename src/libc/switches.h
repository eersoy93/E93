/* DESCRIPTION: E93 C Library Command Switches Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SWITCHES_H
#define SWITCHES_H

#include <stdint.h>

// Reads the arguments of a command that takes only switches, such as
// "/V". A switch is a '/' and a letter, in any case; switches are separated
// by spaces and may be given more than once.
//
// allowed has the letters of the switches that the command knows, in upper
// case, such as "V" (at most 32). For each switch given, the bit of its
// letter (1 << its index in allowed) is set in *given; so with "VA", /V is
// bit 0 and /A is bit 1. Empty arguments give 0.
//
// Returns NULL when all arguments are known switches. Otherwise returns the
// first other argument, NUL-terminated in place in arguments, so that the
// command can print it; *given is not to be used then.
char * switches_parse(char * arguments, char * allowed, uint32_t * given);

#endif
