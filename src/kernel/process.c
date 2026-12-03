/* DESCRIPTION: E93 Process Table Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "process.h"

#include <stddef.h>

#include "../cpu/timer.h"

// The processes in the order they were started: each one was started by
// the one before it
static struct process processes[PROCESS_MAX];
static uint32_t count = 0;

// The number of the next process; 0 is not used, as it stands for the
// kernel as a parent
static uint32_t next_id = 1;

struct process * process_create(struct user_program * program, const char * image)
{
    if (count >= PROCESS_MAX)
    {
        return NULL;
    }

    struct process * process = &processes[count];

    process->id = next_id;
    process->parent_id = (count > 0) ? processes[count - 1].id : 0;
    process->image = image;
    process->program = program;
    process->start_ticks = timer_get_ticks();
    process->ended = 0;
    count++;

    next_id++;

    if (next_id == 0)
    {
        next_id = 1;
    }

    return process;
}

void process_end(struct process * process)
{
    if (count > 0 && process == &processes[count - 1])
    {
        count--;
    }
}

uint32_t process_count(void)
{
    return count;
}

struct process * process_get(uint32_t index)
{
    return (index < count) ? &processes[index] : NULL;
}

uint8_t process_state(struct process * process)
{
    return (count > 0 && process == &processes[count - 1]) ? PROCESS_RUNNING : PROCESS_WAITING;
}

struct process * process_of(struct user_program * program)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (processes[i].program == program)
        {
            return &processes[i];
        }
    }

    return NULL;
}

uint32_t process_find(uint32_t id)
{
    uint32_t index = 0;

    while (index < count && processes[index].id != id)
    {
        index++;
    }

    return index;
}

uint8_t process_kill(uint32_t index)
{
    if (index == 0)
    {
        return PROCESS_KILL_FIRST;
    }

    for (uint32_t i = index; i < count; i++)
    {
        processes[i].ended = 1;
    }

    return PROCESS_KILL_OK;
}
