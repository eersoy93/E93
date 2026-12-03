/* DESCRIPTION: E93 Process Table Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PROCESS_H
#define PROCESS_H

#include <stdint.h>

#include "app_loader.h"
#include "../cpu/usermode.h"

// The processes of E93: each program that runs in user mode (a shell or
// an application, cpu/usermode.h) is a process while it runs. A process
// has a number (PID) of its own, which is not used again until the
// numbers wrap around, and the number of the process that started it
// (the parent; 0 for the first shell, which the kernel starts).
//
// E93 runs one program at a time: a process that starts another (SHELL or
// RUN) waits until that one ends, so the processes form a chain from the
// first shell to the one that runs, and the last process that started is
// the first to end.

// The most processes at the same time: the shells and one application
#define PROCESS_MAX (SHELL_LEVELS_MAX + 1)

// What a process does
#define PROCESS_RUNNING 0   // It runs (the last one of the chain)
#define PROCESS_WAITING 1   // It waits for the process that it started

struct process
{
    uint32_t id;
    uint32_t parent_id;                 // 0: started by the kernel
    const char * image;                 // The name of its file, such as "E93HELLO.elf"
    struct user_program * program;
    uint32_t start_ticks;               // timer_get_ticks() when it started
    uint8_t ended;                      // Set by process_kill()
};

// Makes the program a process, started by the process that runs now (if
// any), and returns it; NULL if PROCESS_MAX processes run
struct process * process_create(struct user_program * program, const char * image);

// Removes the last process that process_create() made, when its program
// has ended
void process_end(struct process * process);

// The number of processes, and the one at the index (0 is the first
// shell, process_count() - 1 the one that runs), or NULL
uint32_t process_count(void);
struct process * process_get(uint32_t index);

// PROCESS_RUNNING or PROCESS_WAITING
uint8_t process_state(struct process * process);

// The process of the program, or NULL
struct process * process_of(struct user_program * program);

// The index of the process with the number, or process_count() if none
uint32_t process_find(uint32_t id);

// TASKKILL: marks the process at the index, and the ones that it started,
// to be ended. The process that runs ends when its system call returns
// (kernel/syscall.c), and each waiting one when the one that it started
// has ended. Returns PROCESS_KILL_OK, or PROCESS_KILL_FIRST for the first
// shell, which is not ended.
#define PROCESS_KILL_OK    0
#define PROCESS_KILL_FIRST 1
uint8_t process_kill(uint32_t index);

// The exit code of a process that TASKKILL ended
#define PROCESS_KILLED_EXIT_CODE 1

#endif
