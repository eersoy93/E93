/* DESCRIPTION: E93 C Library Sound Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SOUND_H
#define SOUND_H

#include <stdint.h>

// Plays the frequency (in Hz) from the PC speaker for the duration (in
// timer ticks)
void sound(uint32_t frequency, uint32_t duration);

// A beep of 1000 Hz for 100 ms
void beep(void);

// The BEEP command: "BEEP" beeps, "BEEP <frequency> <duration>" plays the
// frequency in Hz for the duration in milliseconds
void beep_command(char * arguments);

#endif
