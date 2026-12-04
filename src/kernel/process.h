/* DESCRIPTION: E93 Process Table Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PROCESS_H
#define PROCESS_H

#include <stdint.h>

#include "../cpu/usermode.h"
#include "../libc/boolean.h"
#include "../user/syscalls.h"

// The processes of E93: each program that runs in user mode (a shell or
// an application, cpu/usermode.h) is a process. A process has a number
// (PID) of its own, which is not used again until the numbers wrap
// around, and the number of the process that started it (the parent; 0
// for the first shell, which the kernel starts). It has an address space
// (cpu/paging.h) and a kernel stack of its own.
//
// The processes run at the same time (multitasking): the timer interrupt
// (TIMER_FREQUENCY) switches from a process in ring 3 to the next one
// that can run, in turn. The kernel's code is not interrupted for another
// process: it goes on to the next one only where it waits
// (process_wait()), such as for a key or for a process that it started.
// The kernel's own code after startup (app_loader_start_shell()) is a
// task too, which waits for the first shell.
//
// A process that the shell starts with SHELL or RUN is in the foreground:
// the shell waits until it ends, and the last process of that chain gets
// the keys. One that RUN /B starts is in the background: the shell goes
// on at once, it gets no keys, and nobody waits for its exit code.

// The most processes at the same time
#define PROCESS_MAX 16

// The kernel stack of each process
#define PROCESS_KERNEL_STACK_SIZE (16 * 1024)

// What a process does
#define PROCESS_STARTING 0   // It is being loaded
#define PROCESS_RUNNING  1   // It runs, or can run when its turn comes
#define PROCESS_WAITING  2   // It waits for a process that it started in the foreground
#define PROCESS_ENDED    3   // It has ended; its parent has not taken its exit code yet

// The size of the FPU's state for FNSAVE and FRSTOR
#define PROCESS_FPU_STATE_SIZE 108

struct process
{
    uint8_t used;                       // The entry of the table has a process
    uint8_t state;                      // PROCESS_
    uint32_t id;
    uint32_t parent_id;                 // 0: started by the kernel
    char image[64];                     // The name of its file, such as "E93HELLO.elf"
    char arguments[E93_ARGUMENTS_SIZE]; // The text after its path (E93_SYS_ARGUMENTS); "" for a shell
    struct user_program program;
    uint32_t shell_level;               // 1 for the first shell, 2 for the next, ...; 0 for an application
    uint8_t background;                 // Started with RUN /B
    uint32_t start_ticks;               // timer_get_ticks() when it started
    uint8_t ended;                      // Set by process_kill()
    uint32_t exit_code;                 // When it has ended
    uint8_t stopped;                    // 1 if an exception stopped it

    // For the switches between the processes
    uint32_t directory;                 // Its page directory
    uint8_t * kernel_stack;             // Kept for the next process of this entry
    uint32_t kernel_esp;                // Where its kernel stack was left
    uint8_t blocked;                    // It waits in process_wait()
    uint8_t fpu_saved;                  // fpu_state has its FPU's state
    uint8_t fpu_state[PROCESS_FPU_STATE_SIZE];
};

// Makes a process for a program of size bytes (with its stack): its
// address space with zeroed pages, and its kernel stack. Returns NULL
// after printing why if PROCESS_MAX processes run or there is no memory
// for it. The program is loaded into the address space (process_load())
// before process_start() starts it.
struct process * process_create(const char * image, uint32_t size, uint32_t shell_level, uint8_t background);

// Makes the process's address space the one in CR3 while its program is
// loaded, and the one of the running task again afterwards. The kernel
// does not switch to another process in between.
void process_load_begin(struct process * process);
void process_load_end(void);

// Removes a process that process_create() made and that was not started
void process_discard(struct process * process);

// Starts the loaded program (its program fields filled in) as a child of
// the running process: it runs when its turn comes
void process_start(struct process * process);

// Waits until the process that the running one started in the foreground
// has ended, and removes it; returns its exit code, and in *stopped
// whether an exception stopped it
uint32_t process_wait_for(struct process * child, uint8_t * stopped);

// The running process, or NULL in the kernel's own code
struct process * process_current(void);

// Goes on with the next task that can run, and comes back when its turn
// comes again; called where the kernel waits for something, in a loop
// that checks it. When every task waits, the CPU halts until the next
// interrupt first.
void process_wait(void);

// From the timer interrupt in ring 3: gives the CPU to the next task, and
// ends the process if TASKKILL ended it
void process_preempt(void);

// Ends the running process with its exit code; stopped is 1 after an
// exception
void process_exit(uint32_t code, uint8_t stopped) __attribute__((noreturn));

// Whether the process gets the keys: the last one of the foreground chain
boolean process_has_keyboard(struct process * process);

// The processes that run (not those that have ended or that TASKKILL is
// ending), by their PIDs, in list; returns how many
uint32_t process_list(struct process * list[PROCESS_MAX]);

// The process with the number among them, or NULL
struct process * process_find(uint32_t id);

// TASKKILL: marks the process, and the ones that it started and theirs,
// to be ended, and puts them in ended from the last started one; *count
// is how many. Each one ends when it goes on from a wait, from its system
// call or from the timer interrupt; a process that waits for one that it
// started ends after it. Returns PROCESS_KILL_OK, or PROCESS_KILL_FIRST
// for the first shell, which is not ended.
#define PROCESS_KILL_OK    0
#define PROCESS_KILL_FIRST 1
uint8_t process_kill(struct process * process, struct process * ended[PROCESS_MAX], uint32_t * count);

// The exit code of a process that TASKKILL ended
#define PROCESS_KILLED_EXIT_CODE 1

#endif
