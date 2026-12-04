/* DESCRIPTION: E93 C Library Input/Output Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "io.h"

#include "../drivers/keyboard.h"
#include "../drivers/screen.h"
#include "../kernel/process.h"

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

    // The other processes go on meanwhile, and the CPU halts until the
    // next interrupt when they all wait too
    while ((character = keyboard_get_char()) == 0)
    {
        process_wait();
    }

    return character;
}

void cls(void)
{
    clear_screen();
    set_cursor_column_and_row(0, 0);
}
