/* DESCRIPTION: E93 C Library Sound Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "sound.h"

#include "../cpu/timer.h"
#include "../drivers/speaker.h"
#include "../kernel/command_service.h"
#include "io.h"

#include <stddef.h>

// The limits of BEEP's arguments. Below 19 Hz the PIT divisor does not fit
// in 16 bits.
#define BEEP_FREQUENCY_MIN 20
#define BEEP_FREQUENCY_MAX 20000
#define BEEP_DURATION_MIN  1
#define BEEP_DURATION_MAX  10000

// The milliseconds of a timer tick
#define MS_PER_TICK (1000 / TIMER_FREQUENCY)

void sound(uint32_t frequency, uint32_t duration)
{
    asm volatile("sti");
    play_sound(frequency);
    wait_timer(duration);
    nosound();
    set_PIT_2(50);
}

void beep(void)
{
    sound(1000, 5);
}

// Reads a decimal number at *cursor, which must end at a space or at the
// end of the arguments, and moves *cursor past it and the spaces after it.
// The word is NUL-terminated in place, so that it can be printed. Returns
// FALSE if it is not a number or has more than 5 digits.
static uint8_t read_number(char ** cursor, char ** word, uint32_t * value)
{
    char * text = *cursor;
    uint8_t digits = 0;

    *word = text;
    *value = 0;

    while (*text >= '0' && *text <= '9')
    {
        *value = *value * 10 + (uint32_t) (*text - '0');
        text++;
        digits++;
    }

    uint8_t is_number = digits > 0 && digits <= 5 && (*text == ' ' || *text == '\0');

    while (*text != ' ' && *text != '\0')
    {
        text++;
    }

    if (*text == ' ')
    {
        *text++ = '\0';

        while (*text == ' ')
        {
            text++;
        }
    }

    *cursor = text;
    return is_number;
}

// Prints that the number is not in the range, such as
// "The frequency must be from 20 to 20000 Hz: 5"
static void range_error(char * what, char * range, char * word)
{
    print("The ", ERROR_COLOR);
    print(what, ERROR_COLOR);
    print(" must be from ", ERROR_COLOR);
    print(range, ERROR_COLOR);
    print(": ", ERROR_COLOR);
    println(word, INPUT_COLOR);
}

void beep_command(char * arguments)
{
    if (*arguments == '\0')
    {
        beep();
        return;
    }

    char * cursor = arguments;
    char * frequency_word = NULL;
    char * duration_word = NULL;
    uint32_t frequency = 0;
    uint32_t duration = 0;

    if (!read_number(&cursor, &frequency_word, &frequency))
    {
        command_argument_error("BEEP", frequency_word);
        return;
    }

    if (*cursor == '\0')
    {
        println("BEEP takes both a frequency and a duration, or neither.", ERROR_COLOR);
        println("Type HELP BEEP for its usage.", ERROR_COLOR);
        return;
    }

    if (!read_number(&cursor, &duration_word, &duration))
    {
        command_argument_error("BEEP", duration_word);
        return;
    }

    if (*cursor != '\0')
    {
        // The first word that is too many
        char * extra = cursor;

        while (*cursor != ' ' && *cursor != '\0')
        {
            cursor++;
        }

        *cursor = '\0';
        command_argument_error("BEEP", extra);
        return;
    }

    if (frequency < BEEP_FREQUENCY_MIN || frequency > BEEP_FREQUENCY_MAX)
    {
        range_error("frequency", "20 to 20000 Hz", frequency_word);
        return;
    }

    if (duration < BEEP_DURATION_MIN || duration > BEEP_DURATION_MAX)
    {
        range_error("duration", "1 to 10000 ms", duration_word);
        return;
    }

    // The timer counts in whole ticks, so the duration is rounded up
    sound(frequency, (duration + MS_PER_TICK - 1) / MS_PER_TICK);
}
