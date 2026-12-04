/* DESCRIPTION: E93 Shell Batch Files Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef SHELL_BATCH_H
#define SHELL_BATCH_H

#include <stdint.h>

#include "../libc/boolean.h"

// The batch files of the shell: text files (.BAT) of command lines, which
// the shell runs one line at a time, as if they were typed (with their
// variables put in: libc/batch.h). A batch file that runs another one
// goes on with it; CALL runs the other one and comes back, at most
// BATCH_DEPTH_MAX deep. Each shell has its own variables (SET), ECHO state
// and last exit code; a shell that SHELL starts begins without variables.
// Ctrl+C stops the batch files after asking.

#define BATCH_DEPTH_MAX 4

// Whether a batch file is running
boolean batch_active(void);

// Runs the next line of the running batch file, or ends it after its last
// line. The shell calls it instead of reading a typed line while
// batch_active().
void batch_step(void);

// Starts the batch file of the path (as typed) with the arguments (%1 to
// %9; %0 is the path). From a batch file, the new one takes its place,
// unless CALL runs it. Prints why if it cannot be opened.
void batch_start(const char * path, const char * arguments);

// Starts \AUTOEXEC.BAT of the current drive if it is there
void batch_start_autoexec(void);

// Whether a file (not a directory) is at the path, without a message
boolean batch_file_exists(const char * path);

// Keeps the exit code of the last application, for IF ERRORLEVEL
void batch_set_exit_code(int32_t exit_code);

// Asks whether the batch files are to be stopped after Ctrl+C was pressed
// (the kernel's break flag is taken), and stops them if so. Returns TRUE
// if they were stopped.
boolean batch_check_break(void);

// The commands of the batch files (command.c has their help)
void call_command(char * arguments);
void echo_command(char * arguments);
void goto_command(char * arguments);
void if_command(char * arguments);
void pause_command(char * arguments);
void rem_command(char * arguments);
void set_command(char * arguments);
void shift_command(char * arguments);

// ECHO with a '.' right after its name ("ECHO." or "ECHO.text"): prints
// the text after the '.', or an empty line
void echo_dot_command(char * text);

#endif
