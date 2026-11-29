/* DESCRIPTION: E93 C Library Input/Output Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "io.h"

#include "../drivers/keyboard.h"
#include "../drivers/screen.h"
#include "boolean.h"
#include "line_edit.h"
#include "shell_history.h"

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

// Shows the line from the cursor to its end, then the cursor goes back
static void show_rest(struct line_edit * line)
{
    print(line->text + line->cursor, OUTPUT_COLOR);
    screen_move_cursor(-(int) (line->length - line->cursor));
}

// Erases the line being typed from the screen and shows the new one instead
static void replace_input_line(struct line_edit * line, char * new_line)
{
    screen_move_cursor(line->length - line->cursor);

    for (uint16_t i = line->length; i > 0; i--)
    {
        printl_backspace();
    }

    line_edit_set(line, new_line);
    print(line->text, OUTPUT_COLOR);
}

// The rest of the line has moved back by one character: shows it, and a
// space covers its old end
static void show_rest_moved_back(struct line_edit * line)
{
    print(line->text + line->cursor, OUTPUT_COLOR);
    print_char(' ', OUTPUT_COLOR);
    screen_move_cursor(-(int) (line->length - line->cursor + 1));
}

// The cursor shows the typing mode: an underline ('_') when typing goes in
// between the characters, a block when it goes over them
static void show_typing_mode(boolean overwrite)
{
    if (overwrite)
    {
        enable_cursor(0, 15);
    }
    else
    {
        enable_cursor(15, 15);
    }
}

// Reads a line. The Left and Right arrow keys move in the line, typing,
// Backspace and Delete work at the cursor, Insert switches between putting
// the typed characters in and typing over the ones at the cursor, the Up
// and Down arrow keys show the older and newer lines of the history, and
// Enter adds the line to the history. Each line starts with typing in.
char * input(void)
{
    boolean overwrite = FALSE;

    show_typing_mode(overwrite);

    static struct line_edit line;
    line_edit_set(&line, "");
    shell_history_reset();

    while(TRUE)
    {
        char c = read_char();
        if (c >= ' ' && c <= '~')  // Printable characters only
        {
            if (overwrite ? line_edit_overwrite(&line, c) : line_edit_insert(&line, c))
            {
                print_char(c, OUTPUT_COLOR);
                show_rest(&line);
            }
        }
        else if (c == KEY_CHAR_BACKSPACE)
        {
            if (line_edit_backspace(&line))
            {
                screen_move_cursor(-1);
                show_rest_moved_back(&line);
            }
        }
        else if (c == KEY_CHAR_DELETE)
        {
            if (line_edit_delete(&line))
            {
                show_rest_moved_back(&line);
            }
        }
        else if (c == KEY_CHAR_INSERT)
        {
            overwrite = !overwrite;
            show_typing_mode(overwrite);
        }
        else if (c == KEY_CHAR_LEFT)
        {
            if (line_edit_left(&line))
            {
                screen_move_cursor(-1);
            }
        }
        else if (c == KEY_CHAR_RIGHT)
        {
            if (line_edit_right(&line))
            {
                screen_move_cursor(1);
            }
        }
        else if (c == KEY_CHAR_UP || c == KEY_CHAR_DOWN)
        {
            char * other = (c == KEY_CHAR_UP) ? shell_history_previous(line.text) : shell_history_next();

            if (other != NULL)
            {
                replace_input_line(&line, other);
            }
        }
        else if (c == KEY_CHAR_ENTER)
        {
            // The output starts after the whole line
            screen_move_cursor(line.length - line.cursor);
            shell_history_add(line.text);
            disable_cursor();
            print("\n", OUTPUT_COLOR);
            return line.text;
        }
    }
}

void cls(void)
{
    clear_screen();
    set_cursor_column_and_row(0, 0);
}
