/* DESCRIPTION: E93 C Library Input/Output Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "io.h"

#include "../drivers/keyboard.h"
#include "../drivers/screen.h"
#include "boolean.h"
#include "shell_history.h"
#include "string.h"

void print_char(char character, char attribute)
{
    char buffer[2] = {character, '\0'};
    printl_color(buffer, attribute);
}

void print(char * str, char attribute)
{
    for(int i = 0; str[i] != '\0'; i++)
    {
        print_char(str[i], attribute);
    }
}

void println(char * str, char attribute)
{
    print(str, attribute);
    print("\n", attribute);
}

// Waits for a key press and returns its character.
// Enter returns KEY_CHAR_ENTER and Backspace returns KEY_CHAR_BACKSPACE.
char read_char(void)
{
    char character = 0;

    // Sleep until the next interrupt instead of busy-waiting
    while ((character = keyboard_get_char()) == 0)
    {
        asm volatile("hlt");
    }

    return character;
}

_Static_assert(SHELL_HISTORY_LINE_SIZE == INPUT_BUFFER_SIZE, "History lines must fit the input buffer");

// Erases the line being typed from the screen and shows the new one instead
static void replace_input_line(char key_buffer[], char * new_line)
{
    for (uint16_t i = strlen(key_buffer); i > 0; i--)
    {
        printl_backspace();
    }

    key_buffer[0] = '\0';

    for (uint16_t i = 0; new_line[i] != '\0' && i < INPUT_BUFFER_SIZE - 1; i++)
    {
        append(key_buffer, new_line[i]);
    }

    print(key_buffer, OUTPUT_COLOR);
}

// Reads a line. The Up and Down arrow keys show the older and newer lines
// of the history, and Enter adds the line to the history.
char * input(void)
{
    enable_cursor(15, 15);  // As '_' character shaped cursor

    static char key_buffer[INPUT_BUFFER_SIZE];
    key_buffer[0] = '\0';
    shell_history_reset();

    while(TRUE)
    {
        char c = read_char();
        if (c >= ' ' && c <= '~')  // Printable characters only
        {
            if (strlen(key_buffer) < INPUT_BUFFER_SIZE - 1)
            {
                append(key_buffer, c);
                print_char(c, OUTPUT_COLOR);
            }
        }
        else if (c == KEY_CHAR_BACKSPACE)
        {
            if (key_buffer[0] != '\0')
            {
                backspace(key_buffer);
                printl_backspace();
            }
        }
        else if (c == KEY_CHAR_UP || c == KEY_CHAR_DOWN)
        {
            char * line = (c == KEY_CHAR_UP) ? shell_history_previous(key_buffer) : shell_history_next();

            if (line != NULL)
            {
                replace_input_line(key_buffer, line);
            }
        }
        else if (c == KEY_CHAR_ENTER)
        {
            shell_history_add(key_buffer);
            disable_cursor();
            print("\n", OUTPUT_COLOR);
            return key_buffer;
        }
    }
}

void cls(void)
{
    clear_screen();
    set_cursor_column_and_row(0, 0);
}
