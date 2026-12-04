/* DESCRIPTION: E93 C Library Process List Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "process_libc.h"

#include <stddef.h>

#include "../cpu/timer.h"
#include "../kernel/command_service.h"
#include "../kernel/process.h"
#include "boolean.h"
#include "io.h"
#include "pager.h"
#include "string.h"

// The widths of the columns
#define PID_WIDTH 5
#define IMAGE_WIDTH 14
#define STATE_WIDTH 8
#define MEMORY_WIDTH 9
#define TIME_WIDTH 10

// Prints the text and spaces after it up to the width, or before it if
// right is TRUE; a longer text is printed whole
static boolean print_column(char * text, uint16_t width, boolean right)
{
    uint16_t length = strlen(text);

    for (uint16_t i = length; right && i < width; i++)
    {
        if (!pager_print(" ", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    if (!pager_print(text, OUTPUT_COLOR))
    {
        return FALSE;
    }

    for (uint16_t i = length; !right && i < width; i++)
    {
        if (!pager_print(" ", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static boolean print_number(uint32_t number, uint16_t width)
{
    char text[12] = "";
    int_to_ascii((int32_t) number, text);
    return print_column(text, width, TRUE);
}

// Appends the number with at least two digits
static void append_two_digits(char * text, uint32_t number)
{
    append(text, (char) ('0' + (number / 10) % 10));
    append(text, (char) ('0' + number % 10));
}

// The time from the ticks as H:MM:SS
static void format_run_time(uint32_t ticks, char * text)
{
    uint32_t seconds = ticks / TIMER_FREQUENCY;

    text[0] = '\0';
    int_to_ascii((int32_t) (seconds / 3600), text);
    append(text, ':');
    append_two_digits(text, (seconds / 60) % 60);
    append(text, ':');
    append_two_digits(text, seconds % 60);
}

static boolean print_process(struct process * process, uint32_t now)
{
    char text[16] = "";
    uint32_t memory_kb = (process->program.size + 1023) / 1024;

    if (!print_number(process->id, PID_WIDTH) || !print_number(process->parent_id, PID_WIDTH + 1) ||
        !print_column("  ", 2, FALSE) || !print_column((char *) process->image, IMAGE_WIDTH, FALSE) ||
        !print_column((process->state == PROCESS_WAITING) ? "Waiting" : "Running", STATE_WIDTH, FALSE))
    {
        return FALSE;
    }

    int_to_ascii((int32_t) memory_kb, text);
    strcat(text, " KB");

    if (!print_column(text, MEMORY_WIDTH, TRUE))
    {
        return FALSE;
    }

    format_run_time(now - process->start_ticks, text);
    return print_column(text, TIME_WIDTH, TRUE) && pager_println("", OUTPUT_COLOR);
}

void task_list_command(void)
{
    uint32_t now = timer_get_ticks();

    pager_start();

    if (!pager_println("  PID  PPID  Image name    State      Memory  Run time", OUTPUT_COLOR) ||
        !pager_println("  ---  ----  ------------  -------  --------  --------", OUTPUT_COLOR))
    {
        return;
    }

    struct process * list[PROCESS_MAX];
    uint32_t count = process_list(list);

    for (uint32_t i = 0; i < count; i++)
    {
        if (!print_process(list[i], now))
        {
            return;
        }
    }

    char number[12] = "";
    int_to_ascii((int32_t) count, number);
    pager_print(number, OUTPUT_COLOR);
    pager_println((count == 1) ? " process" : " processes", OUTPUT_COLOR);
}

// Reads the PID of the arguments: decimal digits, and spaces after them.
// FALSE if there are other characters or the number is too large.
static boolean read_process_id(char * arguments, uint32_t * id)
{
    uint32_t i = 0;

    *id = 0;

    while (arguments[i] >= '0' && arguments[i] <= '9')
    {
        uint32_t digit = (uint32_t) (arguments[i] - '0');

        if (*id > (0xFFFFFFFF - digit) / 10)
        {
            return FALSE;
        }

        *id = *id * 10 + digit;
        i++;
    }

    if (i == 0)
    {
        return FALSE;
    }

    while (arguments[i] == ' ')
    {
        i++;
    }

    return arguments[i] == '\0';
}

// Prints "<PID> (<file>)"
static void print_process_name(struct process * process, char color)
{
    char number[12] = "";
    int_to_ascii((int32_t) process->id, number);
    print(number, color);
    print(" (", color);
    print((char *) process->image, color);
    print(")", color);
}

// TASKKILL and KILL, by the name that was typed
static void end_process(char * name, char * arguments)
{
    if (*arguments == '\0')
    {
        print("Usage: ", ERROR_COLOR);
        print(name, ERROR_COLOR);
        println(" <PID>", ERROR_COLOR);
        return;
    }

    uint32_t id = 0;

    if (!read_process_id(arguments, &id))
    {
        command_argument_error(name, arguments);
        return;
    }

    struct process * process = process_find(id);

    if (process == NULL)
    {
        char number[12] = "";
        int_to_ascii((int32_t) id, number);
        print("No process has the PID ", ERROR_COLOR);
        print(number, ERROR_COLOR);
        println(".", ERROR_COLOR);
        return;
    }

    struct process * ended[PROCESS_MAX];
    uint32_t count = 0;

    if (process_kill(process, ended, &count) == PROCESS_KILL_FIRST)
    {
        print("Process ", ERROR_COLOR);
        print_process_name(process, ERROR_COLOR);
        println(" is the first shell and cannot be ended.", ERROR_COLOR);
        return;
    }

    // The last started one first: a process that waits for one that it
    // started ends after it
    for (uint32_t i = 0; i < count; i++)
    {
        print("Ending process ", OUTPUT_COLOR);
        print_process_name(ended[i], OUTPUT_COLOR);
        println(".", OUTPUT_COLOR);
    }
}

void task_kill_command(char * arguments)
{
    end_process("TASKKILL", arguments);
}

void kill_command(char * arguments)
{
    end_process("KILL", arguments);
}
