/* DESCRIPTION: E93 CPU Timer Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2024 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

// IRQ0 timer frequency in Hz
#define TIMER_FREQUENCY 50

void set_PIT_2(uint32_t frequency);
void init_timer(uint32_t frequency);
uint32_t timer_get_ticks(void);
void wait_timer(uint32_t ticks);

#endif
