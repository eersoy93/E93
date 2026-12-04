/* DESCRIPTION: E93 C Library Batch File Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef BATCH_H
#define BATCH_H

#include <stdint.h>

// The parts of the shell's batch files (shell/batch.c) that need no system
// calls, so that they are tested on the host (tests/test_libc.c): the lines
// of a file, what kind of line each one is, the variables in a line (%1,
// %NAME%), the environment of the variables and the conditions of IF.

// A line of a batch file has at most BATCH_LINE_SIZE - 1 characters, as a
// typed line (INPUT_BUFFER_SIZE of io.h)
#define BATCH_LINE_SIZE 512

// The results of batch_next_line()
#define BATCH_LINE_OK       0   // The next line is in line
#define BATCH_LINE_END      1   // The file has no more lines
#define BATCH_LINE_TOO_LONG 2   // A line of BATCH_LINE_SIZE or more characters was skipped
#define BATCH_LINE_SKIPPING 3   // A long line goes on after the data: call again from *used

// Takes the next line from data, which has size bytes of the file from
// where the line starts; at_end tells that the file ends after them. data
// must have at least BATCH_LINE_SIZE + 1 bytes unless the file ends. A line
// ends at LF, CR LF or CR, or at the end of the file; Ctrl+Z (1Ah) ends the
// file, as in DOS. The line goes to line without its end, NUL-terminated,
// and *used is the number of bytes that it took with its end. A line that
// is too long is skipped: *skipping (0 at first) stays 1 while its end is
// still to come.
uint8_t batch_next_line(const char * data, uint32_t size, uint8_t at_end, uint8_t * skipping,
                        char line[BATCH_LINE_SIZE], uint32_t * used);

// The kinds of lines (batch_classify())
#define BATCH_KIND_EMPTY   0   // Only blanks, or an '@' alone
#define BATCH_KIND_LABEL   1   // ":NAME", the target of GOTO; "::" lines are comments
#define BATCH_KIND_REMARK  2   // REM and a comment
#define BATCH_KIND_COMMAND 3

// Tells the kind of the line. *text is the line after the blanks before
// it and after an '@', which *no_echo then tells (the line is not shown
// with ECHO ON); for a label, *text is after the ':'.
uint8_t batch_classify(char * line, uint8_t * no_echo, char ** text);

// Whether the label (the text of a BATCH_KIND_LABEL line) is the one that
// GOTO names: the first words of both, without regard to case. A ':'
// before the name of GOTO is left out, as in "GOTO :END".
uint8_t batch_label_matches(const char * label, const char * name);

// The arguments %0 to %9 of a batch file: arguments[n] or NULL
#define BATCH_ARGUMENTS 10

// Writes the line to out (out_size bytes) with its variables put in: %0
// to %9 are the arguments, %NAME% the value of NAME in the environment,
// %% is one %. A variable that is not there is left out; a % that no
// other % follows stays. Returns 0 if the line does not fit.
uint8_t batch_expand(const char * line, char * out, uint32_t out_size, const char * environment,
                     const char * const arguments[BATCH_ARGUMENTS]);

// The environment: a block of "NAME=value" texts, each NUL-terminated,
// after which an empty one ends the block. The names are in upper case.
#define BATCH_ENV_OK       0
#define BATCH_ENV_FULL     1   // "Out of environment space"
#define BATCH_ENV_BAD_NAME 2   // Empty, or with '=' or a blank

// Makes the block empty
void batch_env_init(char * environment);

// Sets NAME to the value; an empty value removes NAME. size is the size of
// the block. The block is not changed when the result is not BATCH_ENV_OK.
uint8_t batch_env_set(char * environment, uint32_t size, const char * name, const char * value);

// The value of NAME (in any case), or NULL
const char * batch_env_get(const char * environment, const char * name);

// The "NAME=value" text at *position (0 at first), and *position moves to
// the next one; NULL after the last one
const char * batch_env_next(const char * environment, uint32_t * position);

// Splits the arguments of SET at the first '=': *name (without the blanks
// around it) and *value (as it is), both NUL-terminated in place. Returns
// 0 if there is no '='; then *name is the whole text without blanks.
uint8_t batch_parse_set(char * arguments, char ** name, char ** value);

// The results of batch_parse_if()
#define BATCH_IF_FALSE 0
#define BATCH_IF_TRUE  1
#define BATCH_IF_ERROR 2   // Not a condition, or no command after it

// Reads the condition of IF and returns whether it holds: "[NOT] EXIST
// path", "[NOT] ERRORLEVEL n" (the last exit code is n or more; codes
// below 0 count as more than any n) or "[NOT] text1==text2" (the same
// text, with its quotes and case). exists() tells whether a file is
// there. *command is the command after the condition. The path and the
// texts are NUL-terminated in place.
uint8_t batch_parse_if(char * arguments, int32_t exit_code, uint8_t (* exists)(const char * path), char ** command);

#endif
