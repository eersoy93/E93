/* DESCRIPTION: E93 C Library Batch File Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "batch.h"

#include <stddef.h>

// Ctrl+Z, the end of a text file in DOS
#define END_OF_FILE 0x1A

static uint8_t is_blank(char character)
{
    return character == ' ' || character == '\t';
}

static char upper(char character)
{
    return (character >= 'a' && character <= 'z') ? (char) (character - 'a' + 'A') : character;
}

static char * skip_blanks(char * text)
{
    while (is_blank(*text))
    {
        text++;
    }

    return text;
}

static uint32_t text_length(const char * text)
{
    uint32_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    return length;
}

// Whether the text starts with the word (in upper case) in any case, and
// a blank or the end follows it
static uint8_t starts_with_word(const char * text, const char * word)
{
    while (*word != '\0')
    {
        if (upper(*text) != *word)
        {
            return 0;
        }

        text++;
        word++;
    }

    return *text == '\0' || is_blank(*text);
}

uint8_t batch_next_line(const char * data, uint32_t size, uint8_t at_end, uint8_t * skipping,
                        char line[BATCH_LINE_SIZE], uint32_t * used)
{
    uint32_t length = 0;
    uint32_t i = 0;

    for (; i < size; i++)
    {
        char character = data[i];

        if (character == END_OF_FILE)
        {
            // What comes after it is not part of the file
            at_end = 1;
            break;
        }

        if (character == '\n' || character == '\r')
        {
            i++;

            if (character == '\r' && i < size && data[i] == '\n')
            {
                i++;
            }

            *used = i;

            if (*skipping || length >= BATCH_LINE_SIZE)
            {
                *skipping = 0;
                return BATCH_LINE_TOO_LONG;
            }

            line[length] = '\0';
            return BATCH_LINE_OK;
        }

        if (length < BATCH_LINE_SIZE - 1)
        {
            line[length] = character;
        }

        length++;
    }

    *used = i;

    if (!at_end)
    {
        // The end of the line is not in the data, so it is too long
        *skipping = 1;
        return BATCH_LINE_SKIPPING;
    }

    if (*skipping || length >= BATCH_LINE_SIZE)
    {
        *skipping = 0;
        return BATCH_LINE_TOO_LONG;
    }

    if (length == 0)
    {
        return BATCH_LINE_END;
    }

    // The last line, without an end
    line[length] = '\0';
    return BATCH_LINE_OK;
}

uint8_t batch_classify(char * line, uint8_t * no_echo, char ** text)
{
    line = skip_blanks(line);
    *no_echo = 0;

    if (*line == '@')
    {
        *no_echo = 1;
        line = skip_blanks(line + 1);
    }

    *text = line;

    if (*line == '\0')
    {
        return BATCH_KIND_EMPTY;
    }

    if (*line == ':')
    {
        *text = line + 1;
        return BATCH_KIND_LABEL;
    }

    if (starts_with_word(line, "REM"))
    {
        return BATCH_KIND_REMARK;
    }

    return BATCH_KIND_COMMAND;
}

uint8_t batch_label_matches(const char * label, const char * name)
{
    while (is_blank(*label))
    {
        label++;
    }

    while (is_blank(*name))
    {
        name++;
    }

    if (*name == ':')
    {
        name++;
    }

    // An empty name is no label
    if (*name == '\0' || is_blank(*name))
    {
        return 0;
    }

    while (*name != '\0' && !is_blank(*name))
    {
        if (upper(*label) != upper(*name))
        {
            return 0;
        }

        label++;
        name++;
    }

    return *label == '\0' || is_blank(*label);
}

// Adds the text to out at *length; returns 0 if it does not fit with a NUL
static uint8_t put_text(char * out, uint32_t out_size, uint32_t * length, const char * text, uint32_t count)
{
    if (*length + count >= out_size)
    {
        return 0;
    }

    for (uint32_t i = 0; i < count; i++)
    {
        out[(*length)++] = text[i];
    }

    return 1;
}

// The value of the name of count characters in the environment, or NULL
static const char * find_variable(const char * environment, const char * name, uint32_t count)
{
    uint32_t position = 0;
    const char * entry;

    while ((entry = batch_env_next(environment, &position)) != NULL)
    {
        uint32_t i = 0;

        while (i < count && entry[i] != '=' && entry[i] == upper(name[i]))
        {
            i++;
        }

        if (i == count && entry[i] == '=')
        {
            return entry + i + 1;
        }
    }

    return NULL;
}

uint8_t batch_expand(const char * line, char * out, uint32_t out_size, const char * environment,
                     const char * const arguments[BATCH_ARGUMENTS])
{
    uint32_t length = 0;

    if (out_size == 0)
    {
        return 0;
    }

    while (*line != '\0')
    {
        const char * value = NULL;

        if (line[0] != '%')
        {
            if (!put_text(out, out_size, &length, line, 1))
            {
                return 0;
            }

            line++;
            continue;
        }

        if (line[1] == '%')
        {
            value = "%";
            line += 2;
        }
        else if (line[1] >= '0' && line[1] <= '9')
        {
            value = arguments[line[1] - '0'];
            line += 2;
        }
        else
        {
            // %NAME%, or a % that stays when no other one follows
            const char * end = line + 1;

            while (*end != '\0' && *end != '%')
            {
                end++;
            }

            if (*end == '\0')
            {
                value = "%";
                line++;
            }
            else
            {
                value = find_variable(environment, line + 1, (uint32_t) (end - line - 1));
                line = end + 1;
            }
        }

        if (value != NULL && !put_text(out, out_size, &length, value, text_length(value)))
        {
            return 0;
        }
    }

    out[length] = '\0';
    return 1;
}

void batch_env_init(char * environment)
{
    environment[0] = '\0';
}

const char * batch_env_next(const char * environment, uint32_t * position)
{
    const char * entry = environment + *position;

    if (*entry == '\0')
    {
        return NULL;
    }

    *position += text_length(entry) + 1;
    return entry;
}

const char * batch_env_get(const char * environment, const char * name)
{
    return find_variable(environment, name, text_length(name));
}

// The bytes that the block uses, without the NUL that ends it
static uint32_t env_used(const char * environment)
{
    uint32_t position = 0;

    while (batch_env_next(environment, &position) != NULL)
    {
    }

    return position;
}

uint8_t batch_env_set(char * environment, uint32_t size, const char * name, const char * value)
{
    uint32_t name_length = text_length(name);
    uint32_t value_length = text_length(value);

    if (name_length == 0)
    {
        return BATCH_ENV_BAD_NAME;
    }

    for (uint32_t i = 0; i < name_length; i++)
    {
        if (name[i] == '=' || is_blank(name[i]))
        {
            return BATCH_ENV_BAD_NAME;
        }
    }

    // The entry of the name, if it is there
    const char * old_value = find_variable(environment, name, name_length);
    uint32_t used = env_used(environment);
    uint32_t old_length = 0;
    uint32_t old_start = 0;

    if (old_value != NULL)
    {
        old_start = (uint32_t) (old_value - environment) - name_length - 1;
        old_length = name_length + 1 + text_length(old_value) + 1;
    }

    uint32_t new_length = (value_length > 0) ? name_length + 1 + value_length + 1 : 0;

    // With the NUL that ends the block
    if (used - old_length + new_length + 1 > size)
    {
        return BATCH_ENV_FULL;
    }

    if (old_value != NULL)
    {
        for (uint32_t i = old_start; i + old_length <= used; i++)
        {
            environment[i] = environment[i + old_length];
        }

        used -= old_length;
    }

    if (new_length > 0)
    {
        for (uint32_t i = 0; i < name_length; i++)
        {
            environment[used++] = upper(name[i]);
        }

        environment[used++] = '=';

        for (uint32_t i = 0; i <= value_length; i++)
        {
            environment[used++] = value[i];
        }
    }

    environment[used] = '\0';
    return BATCH_ENV_OK;
}

uint8_t batch_parse_set(char * arguments, char ** name, char ** value)
{
    arguments = skip_blanks(arguments);
    *name = arguments;

    char * equals = arguments;

    while (*equals != '\0' && *equals != '=')
    {
        equals++;
    }

    char * end = equals;

    while (end > arguments && is_blank(end[-1]))
    {
        end--;
    }

    if (*equals == '\0')
    {
        *end = '\0';
        *value = equals;
        return 0;
    }

    *value = equals + 1;
    *end = '\0';
    return 1;
}

// The end of an operand of "text1==text2": a blank, "==" or the end; a
// quoted part may have blanks and '='
static char * operand_end(char * text)
{
    while (*text != '\0' && !is_blank(*text) && !(text[0] == '=' && text[1] == '='))
    {
        if (*text == '"')
        {
            text++;

            while (*text != '\0' && *text != '"')
            {
                text++;
            }

            if (*text == '\0')
            {
                break;
            }
        }

        text++;
    }

    return text;
}

static uint8_t same_text(const char * first, const char * second)
{
    while (*first != '\0' && *first == *second)
    {
        first++;
        second++;
    }

    return *first == *second;
}

uint8_t batch_parse_if(char * arguments, int32_t exit_code, uint8_t (* exists)(const char * path), char ** command)
{
    char * text = skip_blanks(arguments);
    uint8_t negate = 0;
    uint8_t result;

    if (starts_with_word(text, "NOT"))
    {
        negate = 1;
        text = skip_blanks(text + 3);
    }

    if (starts_with_word(text, "EXIST"))
    {
        char * path = skip_blanks(text + 5);
        char * end;

        if (*path == '"')
        {
            path++;
            end = path;

            while (*end != '\0' && *end != '"')
            {
                end++;
            }

            if (*end != '"')
            {
                return BATCH_IF_ERROR;
            }
        }
        else
        {
            end = path;

            while (*end != '\0' && !is_blank(*end))
            {
                end++;
            }
        }

        if (end == path || *end == '\0')
        {
            return BATCH_IF_ERROR;
        }

        *end = '\0';
        text = end + 1;
        result = exists(path);
    }
    else if (starts_with_word(text, "ERRORLEVEL"))
    {
        char * number = skip_blanks(text + 10);
        uint32_t level = 0;

        text = number;

        while (*text >= '0' && *text <= '9')
        {
            if (level > 100000000)
            {
                return BATCH_IF_ERROR;
            }

            level = level * 10 + (uint32_t) (*text - '0');
            text++;
        }

        if (text == number || !is_blank(*text))
        {
            return BATCH_IF_ERROR;
        }

        // An exit code below 0 is an error too: as unsigned, it is above n
        result = (uint32_t) exit_code >= level;
    }
    else
    {
        char * first = text;
        char * first_end = operand_end(first);
        char * equals = skip_blanks(first_end);

        if (first_end == first || equals[0] != '=' || equals[1] != '=')
        {
            return BATCH_IF_ERROR;
        }

        char * second = skip_blanks(equals + 2);
        char * second_end = operand_end(second);

        if (second_end == second || !is_blank(*second_end))
        {
            return BATCH_IF_ERROR;
        }

        *first_end = '\0';
        *second_end = '\0';
        text = second_end + 1;
        result = same_text(first, second);
    }

    text = skip_blanks(text);

    if (*text == '\0')
    {
        return BATCH_IF_ERROR;
    }

    *command = text;
    return (result != negate) ? BATCH_IF_TRUE : BATCH_IF_FALSE;
}
