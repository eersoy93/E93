/* DESCRIPTION: E93 C Library Pager Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "pager.h"

#include "../drivers/screen.h"
#include "boolean.h"
#include "io.h"
#include "string.h"

static boolean pager_stopped = FALSE;

// The column of the cursor, and the rows filled since the start or since
// the last prompt. The screen moves to the next row after a newline and
// after a character in the last column, and so does this count.
static int pager_col = 0;
static int pager_rows = 0;

void pager_start(void)
{
    pager_stopped = FALSE;
    pager_col = 0;
    pager_rows = 0;
}

// Shows the prompt at the start of the last row, waits for a key and
// erases the prompt again
static void pager_wait(void)
{
    print(PAGER_PROMPT, PROMPT_COLOR);

    char key = read_char();

    for (uint16_t i = strlen(PAGER_PROMPT); i > 0; i--)
    {
        printl_backspace();
    }

    if (key == 'q' || key == 'Q')
    {
        pager_stopped = TRUE;
    }

    pager_rows = 0;
}

uint8_t pager_print_char(char character, char attribute)
{
    if (pager_stopped)
    {
        return FALSE;
    }

    // Bytes 80h-BFh continue a UTF-8 character, which takes only one cell
    if (((uint8_t) character & 0xC0) == 0x80)
    {
        print_char(character, attribute);
        return TRUE;
    }

    // The last row is left for the prompt
    if (pager_rows >= screen_get_rows() - 1)
    {
        pager_wait();

        if (pager_stopped)
        {
            return FALSE;
        }
    }

    print_char(character, attribute);

    if (character == '\n')
    {
        pager_col = 0;
        pager_rows++;
    }
    else
    {
        pager_col++;

        if (pager_col >= screen_get_cols())
        {
            pager_col = 0;
            pager_rows++;
        }
    }

    return TRUE;
}

uint8_t pager_print(char * str, char attribute)
{
    for (int i = 0; str[i] != '\0'; i++)
    {
        if (!pager_print_char(str[i], attribute))
        {
            return FALSE;
        }
    }

    return !pager_stopped;
}

uint8_t pager_println(char * str, char attribute)
{
    if (!pager_print(str, attribute))
    {
        return FALSE;
    }

    return pager_print_char('\n', attribute);
}
