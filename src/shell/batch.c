/* DESCRIPTION: E93 Shell Batch Files Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "batch.h"

#include "command.h"
#include "../libc/batch.h"
#include "../libc/io.h"
#include "../libc/pager.h"
#include "../libc/string.h"
#include "../user/e93.h"

// The words of %0 and the arguments that a batch file keeps
#define BATCH_WORDS_MAX 32

// The variables of this shell (SET)
#define ENVIRONMENT_SIZE 1024

// A batch file that runs: it is read through its handle, one line at a
// time from offset. text has %0 and the arguments, each word
// NUL-terminated at words[]; SHIFT moves first on.
struct batch_frame
{
    uint32_t handle;
    uint32_t offset;
    uint8_t skipping;
    uint8_t first;
    uint8_t count;
    uint16_t words[BATCH_WORDS_MAX];
    char text[BATCH_LINE_SIZE];
};

static struct batch_frame frames[BATCH_DEPTH_MAX];
static uint32_t depth = 0;
static boolean echo_on = TRUE;
static boolean call_next = FALSE;
static int32_t last_exit_code = 0;
static char environment[ENVIRONMENT_SIZE];

// The data of the file from the line on: a whole line and its end fit
static char chunk[BATCH_LINE_SIZE * 2];
static char line[BATCH_LINE_SIZE];
static char expanded[BATCH_LINE_SIZE];
static struct e93_dir_entry entry;

boolean batch_active(void)
{
    return depth > 0;
}

void batch_set_exit_code(int32_t exit_code)
{
    last_exit_code = exit_code;
}

static boolean path_exists(const char * path)
{
    return !e93_is_error(e93_stat(path, &entry));
}

boolean batch_file_exists(const char * path)
{
    return path_exists(path) && !entry.is_directory;
}

static uint8_t if_exists(const char * path)
{
    return path_exists(path);
}

static void end_batch_file(void)
{
    e93_close(frames[depth - 1].handle);
    depth--;

    // ECHO is on again after the batch files, as in DOS
    if (depth == 0)
    {
        echo_on = TRUE;
    }
}

static void stop_all(void)
{
    while (depth > 0)
    {
        end_batch_file();
    }
}

static boolean ask_stop(void)
{
    print("Stop the batch file (Y/N)? ", WARNING_COLOR);

    while (TRUE)
    {
        char character = read_char();

        if (character == 'y' || character == 'Y' || character == 'n' || character == 'N')
        {
            print_char(character, INPUT_COLOR);
            print_char('\n', INPUT_COLOR);
            return character == 'y' || character == 'Y';
        }
    }
}

boolean batch_check_break(void)
{
    // The flag is taken even without a batch file, so that an old Ctrl+C
    // does not stop the next one
    if (!e93_check_break() || depth == 0)
    {
        return FALSE;
    }

    if (!ask_stop())
    {
        return FALSE;
    }

    stop_all();
    return TRUE;
}

// Puts %0 (the path) and the arguments in the frame, a word each
static void keep_arguments(struct batch_frame * frame, const char * path, const char * arguments)
{
    uint32_t length = 0;

    for (uint32_t i = 0; path[i] != '\0' && length < BATCH_LINE_SIZE - 1; i++)
    {
        frame->text[length++] = path[i];
    }

    if (length < BATCH_LINE_SIZE - 1)
    {
        frame->text[length++] = ' ';
    }

    for (uint32_t i = 0; arguments[i] != '\0' && length < BATCH_LINE_SIZE - 1; i++)
    {
        frame->text[length++] = arguments[i];
    }

    frame->text[length] = '\0';
    frame->count = 0;
    frame->first = 0;

    // Blanks separate the words, except in quotes, which stay in them
    char * text = frame->text;
    uint32_t i = 0;

    while (text[i] != '\0' && frame->count < BATCH_WORDS_MAX)
    {
        while (text[i] == ' ' || text[i] == '\t')
        {
            i++;
        }

        if (text[i] == '\0')
        {
            break;
        }

        frame->words[frame->count++] = (uint16_t) i;
        boolean quoted = FALSE;

        while (text[i] != '\0' && (quoted || (text[i] != ' ' && text[i] != '\t')))
        {
            if (text[i] == '"')
            {
                quoted = !quoted;
            }

            i++;
        }

        if (text[i] != '\0')
        {
            text[i++] = '\0';
        }
    }
}

void batch_start(const char * path, const char * arguments)
{
    boolean call = call_next;

    call_next = FALSE;

    // CALL adds a batch file; otherwise the new one takes the place of
    // the running one
    if (call && depth == BATCH_DEPTH_MAX)
    {
        println("Too many batch files are called (at most 4).", ERROR_COLOR);
        return;
    }

    uint32_t handle = e93_open(path, E93_OPEN_READ);

    if (e93_is_error(handle) || (path_exists(path) && entry.is_directory))
    {
        if (!e93_is_error(handle))
        {
            e93_close(handle);
        }

        print("The batch file cannot be opened: ", ERROR_COLOR);
        println((char *) path, INPUT_COLOR);
        return;
    }

    if (depth == 0)
    {
        // A Ctrl+C from before does not stop it
        e93_check_break();
    }

    if (call || depth == 0)
    {
        depth++;
    }
    else
    {
        e93_close(frames[depth - 1].handle);
    }

    struct batch_frame * frame = &frames[depth - 1];

    frame->handle = handle;
    frame->offset = 0;
    frame->skipping = 0;
    keep_arguments(frame, path, arguments);
}

void batch_start_autoexec(void)
{
    if (batch_file_exists("\\AUTOEXEC.BAT"))
    {
        batch_start("\\AUTOEXEC.BAT", "");
    }
}

// Reads the line of the batch file at the offset: a BATCH_LINE_ result,
// or BATCH_LINE_END after an error, which is printed
static uint8_t read_line(struct batch_frame * frame, uint32_t offset, uint32_t * used)
{
    uint32_t count = e93_seek(frame->handle, (int32_t) offset, E93_SEEK_SET);

    if (!e93_is_error(count))
    {
        count = e93_read(frame->handle, chunk, sizeof(chunk));
    }

    if (e93_is_error(count))
    {
        println("The batch file cannot be read.", ERROR_COLOR);
        return BATCH_LINE_END;
    }

    return batch_next_line(chunk, count, count < sizeof(chunk), &frame->skipping, line, used);
}

static void run_line(void)
{
    uint8_t no_echo = 0;
    char * text = NULL;
    uint8_t kind = batch_classify(line, &no_echo, &text);

    if (kind == BATCH_KIND_EMPTY || kind == BATCH_KIND_LABEL)
    {
        return;
    }

    if (kind == BATCH_KIND_REMARK)
    {
        if (echo_on && !no_echo)
        {
            print(">", PROMPT_COLOR);
            println(text, OUTPUT_COLOR);
        }

        return;
    }

    struct batch_frame * frame = &frames[depth - 1];
    const char * arguments[BATCH_ARGUMENTS];

    for (uint32_t i = 0; i < BATCH_ARGUMENTS; i++)
    {
        uint32_t word = frame->first + i;

        arguments[i] = (word < frame->count) ? frame->text + frame->words[word] : NULL;
    }

    if (!batch_expand(text, expanded, sizeof(expanded), environment, arguments))
    {
        println("The line is too long with its variables.", ERROR_COLOR);
        return;
    }

    if (echo_on && !no_echo)
    {
        print(">", PROMPT_COLOR);
        println(expanded, OUTPUT_COLOR);
    }

    command_execute(expanded);
}

void batch_step(void)
{
    if (batch_check_break())
    {
        return;
    }

    struct batch_frame * frame = &frames[depth - 1];
    uint32_t used = 0;
    uint8_t result = read_line(frame, frame->offset, &used);

    // A GOTO or a CALL of the line goes on from after it
    frame->offset += used;

    switch (result)
    {
        case BATCH_LINE_OK:
            run_line();
            break;

        case BATCH_LINE_TOO_LONG:
            println("A line of the batch file is too long; it was left out.", ERROR_COLOR);
            break;

        case BATCH_LINE_SKIPPING:
            break;

        default:
            end_batch_file();
            break;
    }
}

void call_command(char * arguments)
{
    if (*arguments == '\0')
    {
        println("Usage: CALL <batch file> [arguments]", ERROR_COLOR);
        return;
    }

    call_next = TRUE;
    command_call_batch(arguments);
    call_next = FALSE;
}

// Whether the text is the word (in upper case) in any case, with blanks
// after it
static boolean is_word(const char * text, const char * word)
{
    while (*word != '\0')
    {
        char character = *text;

        if (character >= 'a' && character <= 'z')
        {
            character = (char) (character - 'a' + 'A');
        }

        if (character != *word)
        {
            return FALSE;
        }

        text++;
        word++;
    }

    while (*text == ' ' || *text == '\t')
    {
        text++;
    }

    return *text == '\0';
}

void echo_command(char * arguments)
{
    if (*arguments == '\0')
    {
        println(echo_on ? "ECHO is on." : "ECHO is off.", OUTPUT_COLOR);
    }
    else if (is_word(arguments, "ON"))
    {
        echo_on = TRUE;
    }
    else if (is_word(arguments, "OFF"))
    {
        echo_on = FALSE;
    }
    else
    {
        println(arguments, OUTPUT_COLOR);
    }
}

void echo_dot_command(char * text)
{
    println(text, OUTPUT_COLOR);
}

void goto_command(char * arguments)
{
    if (depth == 0)
    {
        println("GOTO works only in a batch file.", ERROR_COLOR);
        return;
    }

    if (*arguments == '\0')
    {
        println("Usage: GOTO <label>", ERROR_COLOR);
        return;
    }

    struct batch_frame * frame = &frames[depth - 1];
    uint32_t offset = 0;

    frame->skipping = 0;

    while (TRUE)
    {
        uint32_t used = 0;
        uint8_t result = read_line(frame, offset, &used);

        offset += used;

        if (result == BATCH_LINE_END)
        {
            break;
        }

        uint8_t no_echo = 0;
        char * text = NULL;

        if (result == BATCH_LINE_OK && batch_classify(line, &no_echo, &text) == BATCH_KIND_LABEL &&
            batch_label_matches(text, arguments))
        {
            frame->offset = offset;
            return;
        }
    }

    print("Label not found: ", ERROR_COLOR);
    println(arguments, INPUT_COLOR);
    end_batch_file();
}

void if_command(char * arguments)
{
    if (depth == 0)
    {
        println("IF works only in a batch file.", ERROR_COLOR);
        return;
    }

    char * command = NULL;
    uint8_t result = batch_parse_if(arguments, last_exit_code, &if_exists, &command);

    if (result == BATCH_IF_ERROR)
    {
        println("Usage: IF [NOT] EXIST <file> | ERRORLEVEL <n> | <text1>==<text2> <command>", ERROR_COLOR);
    }
    else if (result == BATCH_IF_TRUE)
    {
        command_execute(command);
    }
}

void pause_command(char * arguments)
{
    if (*arguments != '\0')
    {
        println("PAUSE does not take arguments.", ERROR_COLOR);
        return;
    }

    print("Press a key to go on . . .", OUTPUT_COLOR);
    read_char();
    print_char('\n', OUTPUT_COLOR);

    // Ctrl+C at PAUSE asks to stop the batch file at once
    batch_check_break();
}

void rem_command(char * arguments)
{
    (void) arguments;
}

void set_command(char * arguments)
{
    if (*arguments == '\0')
    {
        uint32_t position = 0;
        const char * variable;

        pager_start();

        while ((variable = batch_env_next(environment, &position)) != NULL)
        {
            if (!pager_println((char *) variable, OUTPUT_COLOR))
            {
                break;
            }
        }

        return;
    }

    char * name = NULL;
    char * value = NULL;

    if (!batch_parse_set(arguments, &name, &value))
    {
        const char * found = batch_env_get(environment, name);

        if (found == NULL)
        {
            print("The variable is not set: ", ERROR_COLOR);
            println(name, INPUT_COLOR);
            return;
        }

        str_to_upper(name);
        print(name, OUTPUT_COLOR);
        print("=", OUTPUT_COLOR);
        println((char *) found, OUTPUT_COLOR);
        return;
    }

    uint8_t result = batch_env_set(environment, sizeof(environment), name, value);

    if (result == BATCH_ENV_FULL)
    {
        println("Out of environment space", ERROR_COLOR);
    }
    else if (result == BATCH_ENV_BAD_NAME)
    {
        print("Not a variable name: ", ERROR_COLOR);
        println(name, INPUT_COLOR);
    }
}

void shift_command(char * arguments)
{
    if (depth == 0)
    {
        println("SHIFT works only in a batch file.", ERROR_COLOR);
        return;
    }

    if (*arguments != '\0')
    {
        println("SHIFT does not take arguments.", ERROR_COLOR);
        return;
    }

    if (frames[depth - 1].first < frames[depth - 1].count)
    {
        frames[depth - 1].first++;
    }
}
