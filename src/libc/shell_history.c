/* DESCRIPTION: E93 C Library Shell Command History Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "shell_history.h"

#include "string.h"

// The lines are kept in a ring: next_slot is where the next line goes, and
// the newest line is the one just before it.
static char history_lines[SHELL_HISTORY_SIZE][SHELL_HISTORY_LINE_SIZE];
static uint32_t history_used = 0;
static uint32_t next_slot = 0;

// How many lines back from the end the shown line is; 0 means the line
// being typed is shown, not a line of the history
static uint32_t steps_back = 0;

// The line that was being typed when browsing started
static char typed_line[SHELL_HISTORY_LINE_SIZE];

static void copy_line(char destination[], char source[])
{
    uint32_t i = 0;

    while (source[i] != '\0' && i < SHELL_HISTORY_LINE_SIZE - 1)
    {
        destination[i] = source[i];
        i++;
    }

    destination[i] = '\0';
}

// Returns the line that is the given number of steps (1 or more) back
static char * line_back(uint32_t steps)
{
    return history_lines[(next_slot + SHELL_HISTORY_SIZE - steps) % SHELL_HISTORY_SIZE];
}

void shell_history_add(char line[])
{
    shell_history_reset();

    if (line[0] == '\0')
    {
        return;
    }

    if (history_used > 0 && strcmp(line_back(1), line) == 0)
    {
        return;
    }

    copy_line(history_lines[next_slot], line);
    next_slot = (next_slot + 1) % SHELL_HISTORY_SIZE;

    if (history_used < SHELL_HISTORY_SIZE)
    {
        history_used++;
    }
}

void shell_history_reset(void)
{
    steps_back = 0;
}

char * shell_history_previous(char current[])
{
    if (steps_back >= history_used)
    {
        return NULL;
    }

    if (steps_back == 0)
    {
        copy_line(typed_line, current);
    }

    steps_back++;

    return line_back(steps_back);
}

char * shell_history_next(void)
{
    if (steps_back == 0)
    {
        return NULL;
    }

    steps_back--;

    if (steps_back == 0)
    {
        return typed_line;
    }

    return line_back(steps_back);
}

uint32_t shell_history_count(void)
{
    return history_used;
}
