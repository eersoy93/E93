/* DESCRIPTION: E93 Process Table Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "process.h"

#include <stddef.h>

#include "file_handle.h"

#include "../cpu/cpu.h"
#include "../cpu/halt.h"
#include "../cpu/paging.h"
#include "../cpu/timer.h"
#include "../libc/io.h"
#include "../libc/memory.h"

// The tasks that are switched between: the processes, and the kernel's
// own code, which is at KERNEL_POSITION in the order of the turns
static struct process processes[PROCESS_MAX];
#define KERNEL_POSITION PROCESS_MAX
#define POSITION_COUNT (PROCESS_MAX + 1)

// The running process; NULL while the kernel's own code runs
static struct process * current = NULL;

// The kernel task's part of struct process
static uint32_t kernel_esp = 0;
static uint8_t kernel_blocked = 0;
static uint8_t kernel_fpu_saved = 0;
static uint8_t kernel_fpu_state[PROCESS_FPU_STATE_SIZE];

// The number of the next process; 0 is not used, as it stands for the
// kernel as a parent
static uint32_t next_id = 1;

// The address space that was in CR3 before process_load_begin()
static uint32_t loading_previous_directory = 0;

// EFLAGS: interrupts on
#define EFLAGS_IF 0x200

static uint32_t interrupts_off(void)
{
    uint32_t eflags;

    asm volatile("pushfl\n\tpopl %0\n\tcli" : "=r" (eflags) : : "memory");
    return eflags;
}

static void interrupts_restore(uint32_t eflags)
{
    if (eflags & EFLAGS_IF)
    {
        asm volatile("sti" : : : "memory");
    }
}

static uint32_t stack_top(struct process * process)
{
    return (uint32_t) (uintptr_t) process->kernel_stack + PROCESS_KERNEL_STACK_SIZE;
}

// Whether the process takes turns: it runs, or waits in the kernel
static boolean takes_turns(struct process * process)
{
    return process->used && (process->state == PROCESS_RUNNING || process->state == PROCESS_WAITING);
}

static uint32_t position_of(struct process * process)
{
    return (process == NULL) ? KERNEL_POSITION : (uint32_t) (process - processes);
}

// The next task after the running one that takes turns; the kernel task
// always does
static uint32_t next_position(void)
{
    uint32_t position = position_of(current);

    for (uint32_t i = 1; i <= POSITION_COUNT; i++)
    {
        uint32_t next = (position + i) % POSITION_COUNT;

        if (next == KERNEL_POSITION || takes_turns(&processes[next]))
        {
            return next;
        }
    }

    return KERNEL_POSITION;
}

// Whether every task that takes turns waits in process_wait()
static boolean all_blocked(void)
{
    if (!kernel_blocked)
    {
        return FALSE;
    }

    for (uint32_t i = 0; i < PROCESS_MAX; i++)
    {
        if (takes_turns(&processes[i]) && !processes[i].blocked)
        {
            return FALSE;
        }
    }

    return TRUE;
}

static boolean has_fpu(void)
{
    return cpu_get_info()->fpu != CPU_FPU_NONE;
}

// FNSAVE stores the FPU's state and initializes the FPU; FRSTOR loads it
static void fpu_save(uint8_t * state, uint8_t * saved)
{
    asm volatile("fnsave %0" : "=m" (*(uint8_t (*)[PROCESS_FPU_STATE_SIZE]) state));
    *saved = 1;
}

static void fpu_load(uint8_t * state, uint8_t saved)
{
    if (saved)
    {
        asm volatile("frstor %0" : : "m" (*(uint8_t (*)[PROCESS_FPU_STATE_SIZE]) state));
    }
    else
    {
        asm volatile("fninit");
    }
}

// Removes the process: its address space is given back, and the entry
// keeps its kernel stack for the next process
static void release(struct process * process)
{
    paging_free_space(process->directory);
    process->used = 0;
}

// Removes the processes in the background that have ended: nobody waits
// for them. Not the running task, whose address space is in CR3.
static void release_background(void)
{
    for (uint32_t i = 0; i < PROCESS_MAX; i++)
    {
        struct process * process = &processes[i];

        if (process != current && process->used && process->background && process->state == PROCESS_ENDED)
        {
            release(process);
        }
    }
}

// Goes on with the task at the position; with the interrupts off
static void switch_to(uint32_t position)
{
    struct process * next = (position == KERNEL_POSITION) ? NULL : &processes[position];

    if (next == current)
    {
        return;
    }

    uint32_t * old_esp = (current != NULL) ? &current->kernel_esp : &kernel_esp;
    uint32_t new_esp = kernel_esp;
    uint32_t directory = paging_kernel_directory();

    if (has_fpu())
    {
        if (current != NULL)
        {
            fpu_save(current->fpu_state, &current->fpu_saved);
        }
        else
        {
            fpu_save(kernel_fpu_state, &kernel_fpu_saved);
        }

        if (next != NULL)
        {
            fpu_load(next->fpu_state, next->fpu_saved);
        }
        else
        {
            fpu_load(kernel_fpu_state, kernel_fpu_saved);
        }
    }

    if (next != NULL)
    {
        usermode_prepare(&next->program, stack_top(next));
        new_esp = next->kernel_esp;
        directory = next->directory;
    }

    current = next;
    usermode_task_switch(old_esp, new_esp, directory);

    // Another task has switched back to this one
    release_background();
}

struct process * process_create(const char * image, uint32_t size, uint32_t shell_level, uint8_t background)
{
    struct process * process = NULL;

    for (uint32_t i = 0; i < PROCESS_MAX && process == NULL; i++)
    {
        if (!processes[i].used)
        {
            process = &processes[i];
        }
    }

    if (process == NULL)
    {
        println("No more processes can run.", ERROR_COLOR);
        return NULL;
    }

    // The kernel heap gives the stack once for the entry
    if (process->kernel_stack == NULL)
    {
        process->kernel_stack = (uint8_t *) (uintptr_t) kmalloc(PROCESS_KERNEL_STACK_SIZE, 1, NULL);

        if (process->kernel_stack == NULL)
        {
            println("Out of memory: the kernel heap has no room for another process.", ERROR_COLOR);
            return NULL;
        }
    }

    process->directory = paging_create_space(size);

    if (process->directory == 0)
    {
        println("Out of memory: the kernel heap has no room for the program's pages.", ERROR_COLOR);
        return NULL;
    }

    uint32_t length = 0;

    while (image[length] != '\0' && length < sizeof(process->image) - 1)
    {
        process->image[length] = image[length];
        length++;
    }

    process->image[length] = '\0';
    process->arguments[0] = '\0';
    process->used = 1;
    process->state = PROCESS_STARTING;
    process->id = 0;
    process->parent_id = 0;
    process->shell_level = shell_level;
    process->background = background;
    process->ended = 0;
    process->exit_code = 0;
    process->stopped = 0;
    process->blocked = 0;
    process->fpu_saved = 0;
    process->program.base = USER_BASE;
    process->program.size = size;
    return process;
}

void process_load_begin(struct process * process)
{
    loading_previous_directory = paging_current_directory();
    paging_switch(process->directory);
}

void process_load_end(void)
{
    paging_switch(loading_previous_directory);
}

void process_discard(struct process * process)
{
    release(process);
}

void process_start(struct process * process)
{
    process->id = next_id;
    process->parent_id = (current != NULL) ? current->id : 0;
    process->start_ticks = timer_get_ticks();
    process->kernel_esp = usermode_initial_stack(&process->program, stack_top(process));

    next_id++;

    if (next_id == 0)
    {
        next_id = 1;
    }

    // It takes turns from now on
    process->state = PROCESS_RUNNING;
}

uint32_t process_wait_for(struct process * child, uint8_t * stopped)
{
    struct process * parent = current;

    if (parent != NULL)
    {
        parent->state = PROCESS_WAITING;
    }

    while (child->state != PROCESS_ENDED)
    {
        process_wait();
    }

    if (parent != NULL)
    {
        parent->state = PROCESS_RUNNING;
    }

    uint32_t code = child->exit_code;

    *stopped = child->stopped;
    release(child);
    return code;
}

struct process * process_current(void)
{
    return current;
}

void process_wait(void)
{
    uint32_t eflags = interrupts_off();
    uint8_t * blocked = (current != NULL) ? &current->blocked : &kernel_blocked;

    *blocked = 1;

    // Nothing can go on before an interrupt; without the interrupts (as
    // early in the startup) only an NMI would come
    if (all_blocked())
    {
        if (eflags & EFLAGS_IF)
        {
            asm volatile("sti\n\thlt\n\tcli" : : : "memory");
        }
        else
        {
            asm volatile("hlt" : : : "memory");
        }
    }

    switch_to(next_position());
    *blocked = 0;
    interrupts_restore(eflags);
}

void process_preempt(void)
{
    if (current == NULL)
    {
        return;
    }

    switch_to(next_position());

    if (current->ended)
    {
        process_exit(PROCESS_KILLED_EXIT_CODE, 0);
    }
}

void process_exit(uint32_t code, uint8_t stopped)
{
    // Its files are closed: each write has written their entries already
    file_handle_close_all(current->id);

    asm volatile("cli" : : : "memory");

    current->exit_code = code;
    current->stopped = stopped;
    current->state = PROCESS_ENDED;

    // It does not take turns any more, so this switch does not come back
    switch_to(next_position());
    halt();
}

boolean process_has_keyboard(struct process * process)
{
    return !process->background && process->state == PROCESS_RUNNING;
}

uint32_t process_list(struct process * list[PROCESS_MAX])
{
    uint32_t count = 0;

    for (uint32_t i = 0; i < PROCESS_MAX; i++)
    {
        struct process * process = &processes[i];

        if (!takes_turns(process) || process->ended)
        {
            continue;
        }

        // In the order of the numbers, which is the order they started in
        uint32_t index = count;

        while (index > 0 && list[index - 1]->id > process->id)
        {
            list[index] = list[index - 1];
            index--;
        }

        list[index] = process;
        count++;
    }

    return count;
}

struct process * process_find(uint32_t id)
{
    struct process * list[PROCESS_MAX];
    uint32_t count = process_list(list);

    for (uint32_t i = 0; i < count; i++)
    {
        if (list[i]->id == id)
        {
            return list[i];
        }
    }

    return NULL;
}

uint8_t process_kill(struct process * process, struct process * ended[PROCESS_MAX], uint32_t * count)
{
    *count = 0;

    if (process->parent_id == 0)
    {
        return PROCESS_KILL_FIRST;
    }

    struct process * list[PROCESS_MAX];
    uint32_t listed = process_list(list);

    // A process starts after its parent, so the list has the parents first
    for (uint32_t i = 0; i < listed; i++)
    {
        boolean child = FALSE;

        for (uint32_t j = 0; j < *count && !child; j++)
        {
            child = (list[i]->parent_id == ended[j]->id);
        }

        if (list[i] == process || child)
        {
            ended[(*count)++] = list[i];
        }
    }

    // The last started one first
    for (uint32_t i = 0; i < *count / 2; i++)
    {
        struct process * swapped = ended[i];
        ended[i] = ended[*count - 1 - i];
        ended[*count - 1 - i] = swapped;
    }

    for (uint32_t i = 0; i < *count; i++)
    {
        ended[i]->ended = 1;
    }

    return PROCESS_KILL_OK;
}
