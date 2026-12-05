/* DESCRIPTION: E93 CPU Timer Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "timer.h"

#include "drvutils.h"
#include "isr.h"
#include "ports.h"
#include "registers.h"
#include "../drivers/mouse.h"
#include "../drivers/screen.h"
#include "../drivers/serial.h"

volatile uint32_t tick = 0;
static volatile timer_hook_function timer_hook = 0;

static void timer_callback(registers_struct_type * registers)
{
    tick++;

    // The Escape key of the serial console has no byte after it
    serial_tick();

    // A bus mouse is read at each tick
    mouse_tick();

    if (timer_hook != 0)
    {
        timer_hook(tick);
    }

    UNUSED(registers);
}

void set_PIT_2(uint32_t frequency)
{
    uint32_t divisor = 1193180 / frequency;  // Hardware clock frequency is 1193180 Hz.
    uint8_t low = (uint8_t)(divisor & 0xFF);
    uint8_t high = (uint8_t)((divisor >> 8) & 0xFF);

    port_byte_out(0x43, 0xB6);
    port_byte_out(0x42, low);
    port_byte_out(0x42, high);
}

void init_timer(uint32_t frequency)
{
    printl_color("Initializing the timer...\n", OUTPUT_COLOR);

    uint32_t divisor = 1193180 / frequency;  // Hardware clock frequency is 1193180 Hz.
    uint8_t low = (uint8_t)(divisor & 0xFF);
    uint8_t high = (uint8_t)((divisor >> 8) & 0xFF);

    port_byte_out(0x43, 0x36);
    port_byte_out(0x40, low);
    port_byte_out(0x40, high);

    register_interrupt_handler(IRQ0, timer_callback);
}

void timer_set_hook(timer_hook_function hook)
{
    timer_hook = hook;
}

uint32_t timer_get_ticks(void)
{
    return tick;
}

// Requires interrupts to be enabled
void wait_timer(uint32_t ticks)
{
    uint32_t ticks_start = tick;

    // Unsigned subtraction keeps working when the tick counter wraps around
    while ((uint32_t)(tick - ticks_start) < ticks)
    {
        asm volatile("hlt");
    }
}

// Port 0x61 bits: 0 is the gate of channel 2, 1 lets its output drive the
// speaker, 5 shows its output
#define PIT2_GATE     0x01
#define PIT2_SPEAKER  0x02
#define PIT2_OUTPUT   0x20

uint8_t pit2_countdown_start(void)
{
    uint8_t port_61 = port_byte_in(0x61);

    // Bits 4-7 cannot be written, so only bits 2 and 3 are kept
    port_byte_out(0x61, (port_61 & 0x0C) | PIT2_GATE);

    // Channel 2, low and high byte, mode 0 (interrupt on terminal count):
    // the output goes low now and high when the count reaches 0
    port_byte_out(0x43, 0xB0);
    port_byte_out(0x42, 0x00);
    port_byte_out(0x42, 0x00);  // A count of 0 is 65536

    return port_61;
}

uint16_t pit2_countdown_read(void)
{
    // Latch the count of channel 2, so that both bytes are of one moment
    port_byte_out(0x43, 0x80);

    uint8_t low = port_byte_in(0x42);
    uint8_t high = port_byte_in(0x42);

    return (uint16_t) ((high << 8) | low);
}

uint8_t pit2_countdown_ended(void)
{
    return (port_byte_in(0x61) & PIT2_OUTPUT) != 0;
}

void pit2_countdown_stop(uint8_t port_61)
{
    uint8_t now = port_byte_in(0x61) & 0x0C;

    port_byte_out(0x61, now | (port_61 & (PIT2_GATE | PIT2_SPEAKER)));
}
