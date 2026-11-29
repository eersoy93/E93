/* DESCRIPTION: E93 CPU Timer Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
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

// A function that the timer interrupt calls at each tick, with the tick
// count, such as the floppy driver's motor timeout. It runs in the
// interrupt handler, so it must be short. There is one; NULL removes it.
typedef void (* timer_hook_function)(uint32_t ticks);
void timer_set_hook(timer_hook_function hook);

// PIT channel 2 as a one-shot countdown, for measuring short times without
// interrupts. The countdown starts from 65536 and goes down by one at each
// PIT clock (CPU_PIT_FREQUENCY in cpu_decode.h); it has ended when it has
// passed 0. The speaker is kept off. pit2_countdown_start() returns the
// value of port 0x61, which pit2_countdown_stop() wants back.
uint8_t pit2_countdown_start(void);
uint16_t pit2_countdown_read(void);
uint8_t pit2_countdown_ended(void);
void pit2_countdown_stop(uint8_t port_61);

#endif
