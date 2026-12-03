/* DESCRIPTION: E93 C Library Process List Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PROCESS_LIBC_H
#define PROCESS_LIBC_H

// The TASKLIST command: lists the processes (kernel/process.h) with their
// numbers, their parents, their files, what they do, their memory and how
// long they have run
void task_list_command(void);

// TASKKILL and KILL: end the process with the PID of the arguments, and
// the processes that it started; the first shell is not ended
void task_kill_command(char * arguments);
void kill_command(char * arguments);

#endif
