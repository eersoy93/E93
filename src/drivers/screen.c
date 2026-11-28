/* DESCRIPTION: E93 Screen Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "screen.h"

#include "vga.h"
#include "../cpu/drvutils.h"
#include "../cpu/ports.h"

#include <stdint.h>

#define CELL_COUNT_LIMIT (VGA_CONSOLE_COLS_LIMIT * VGA_CONSOLE_ROWS_LIMIT)

// The characters and attributes of the console, laid out like the text mode
// memory. Text modes show them at 0xB8000; graphics modes draw them with the
// VGA font. They are also used to keep the text when the mode changes.
static uint8_t cells[CELL_COUNT_LIMIT * 2];
static uint8_t cells_copy[CELL_COUNT_LIMIT * 2];

static int screen_cols = BOOT_COLS;
static int screen_rows = BOOT_ROWS;
static uint8_t screen_text_mode = 1;
static uint8_t screen_char_height = 16;
static int screen_mode_index = -1;

static int cursor_col = 0;
static int cursor_row = 0;
static uint8_t cursor_enabled = 0;
static uint8_t cursor_start_line = 15;
static uint8_t cursor_end_line = 15;
static uint8_t cursor_drawn = 0;  // Graphics modes: the cursor cell has the underline


// Private Kernel API Definitions

static void copy_cells_to_text_memory(void)
{
    memory_copy(cells, (uint8_t *) VIDEO_ADDRESS, (uint32_t) (screen_cols * screen_rows * 2));
}

static void blank_cells(int first_cell, int cell_count)
{
    for (int i = first_cell; i < first_cell + cell_count; i++)
    {
        cells[i * 2] = ' ';
        cells[i * 2 + 1] = CLRSCR_COLOR;
    }
}

// Shows a cell of the console on the screen
static void show_cell(int col, int row, uint8_t with_cursor)
{
    int index = (row * screen_cols + col) * 2;

    if (screen_text_mode)
    {
        char * video_memory = VIDEO_ADDRESS;

        video_memory[index] = (char) cells[index];
        video_memory[index + 1] = (char) cells[index + 1];
    }
    else
    {
        vga_draw_char(col, row, cells[index], cells[index + 1], with_cursor);
    }
}

static void put_cell(int col, int row, char character, char attribute)
{
    int index = (row * screen_cols + col) * 2;

    cells[index] = (uint8_t) character;
    cells[index + 1] = (uint8_t) attribute;
    show_cell(col, row, 0);
}

static void set_hardware_cursor_position(int position)
{
    port_byte_out(PORT_SCREEN_CTRL, 14);
    port_byte_out(PORT_SCREEN_DATA, (unsigned char) (position >> 8));
    port_byte_out(PORT_SCREEN_CTRL, 15);
    port_byte_out(PORT_SCREEN_DATA, (unsigned char) (position & 0xff));
}

static void set_hardware_cursor_shape(void)
{
    // Keep the scan lines inside the character, such as in 8 line modes
    uint8_t last_line = (uint8_t) (screen_char_height - 1);
    uint8_t start = (cursor_start_line > last_line) ? last_line : cursor_start_line;
    uint8_t end = (cursor_end_line > last_line) ? last_line : cursor_end_line;

    port_byte_out(PORT_SCREEN_CTRL, 0x0a);
    port_byte_out(PORT_SCREEN_DATA, (port_byte_in(PORT_SCREEN_DATA) & 0xc0) | start);
    port_byte_out(PORT_SCREEN_CTRL, 0x0b);
    port_byte_out(PORT_SCREEN_DATA, (port_byte_in(PORT_SCREEN_DATA) & 0xe0) | end);
}

static void hide_cursor(void)
{
    if (cursor_drawn)
    {
        show_cell(cursor_col, cursor_row, 0);
        cursor_drawn = 0;
    }
}

static void show_cursor(void)
{
    if (cursor_col >= screen_cols || cursor_row >= screen_rows)
    {
        return;
    }

    if (screen_text_mode)
    {
        set_hardware_cursor_position(cursor_row * screen_cols + cursor_col);
    }
    else if (cursor_enabled)
    {
        show_cell(cursor_col, cursor_row, 1);
        cursor_drawn = 1;
    }
}

static void scroll_up(void)
{
    int line_size = screen_cols * 2;

    memory_copy(cells + line_size, cells, (uint32_t) (line_size * (screen_rows - 1)));
    blank_cells((screen_rows - 1) * screen_cols, screen_cols);

    if (screen_text_mode)
    {
        copy_cells_to_text_memory();
    }
    else
    {
        vga_scroll_up();

        for (int col = 0; col < screen_cols; col++)
        {
            show_cell(col, screen_rows - 1, 0);
        }
    }
}

// Prints a character at the cursor and moves the cursor
static void put_char(char character, char attribute)
{
    if (!attribute)
    {
        attribute = DEFAULT_COLOR;
    }

    if (cursor_col >= screen_cols || cursor_row >= screen_rows)
    {
        // Mark the error at the last cell
        put_cell(screen_cols - 1, screen_rows - 1, 'E', ERROR_COLOR_2);
        return;
    }

    if (character == '\n')
    {
        cursor_col = 0;
        cursor_row++;
    }
    else
    {
        put_cell(cursor_col, cursor_row, character, attribute);
        cursor_col++;

        if (cursor_col >= screen_cols)
        {
            cursor_col = 0;
            cursor_row++;
        }
    }

    if (cursor_row >= screen_rows)
    {
        scroll_up();
        cursor_row = screen_rows - 1;
    }
}


// Public Kernel API Definitions

// Clear entire screen with black
void clear_screen(void)
{
    cursor_drawn = 0;
    blank_cells(0, screen_cols * screen_rows);

    if (screen_text_mode)
    {
        copy_cells_to_text_memory();
    }
    else
    {
        vga_fill_screen((CLRSCR_COLOR >> 4) & 0x07);
    }

    cursor_col = 0;
    cursor_row = 0;
    show_cursor();
}

// Disable cursor
void disable_cursor(void)
{
    cursor_enabled = 0;

    if (screen_text_mode)
    {
        port_byte_out(PORT_SCREEN_CTRL, 0x0a);
        port_byte_out(PORT_SCREEN_DATA, 0x20);
    }
    else
    {
        hide_cursor();
    }
}

// Enable cursor with specific start and end
void enable_cursor(uint8_t cursor_start, uint8_t cursor_end)
{
    cursor_start_line = cursor_start;
    cursor_end_line = cursor_end;
    cursor_enabled = 1;

    if (screen_text_mode)
    {
        set_hardware_cursor_shape();
    }

    show_cursor();
}

// Detect if the video is colored
uint8_t get_video_colored_type(void)
{
    uintptr_t video_type_address = (uintptr_t) VIDEO_TYPE_ADDRESS;

    // Hide the fixed BIOS data area address from the optimizer; otherwise
    // GCC 12+ reports a false -Warray-bounds error for low addresses.
    asm("" : "+r"(video_type_address));

    return (*(volatile const uint8_t *) video_type_address) & 0x30;
}

// Print message at cursor location  with specfific color
void printl_color(char * message, char color)
{
    printl_at_color(message, -1, -1, color);
}

// Print message at specific location with specfific color
void printl_at_color(char * message, int col, int row, char color)
{
    hide_cursor();

    if (col >= 0 && row >= 0)
    {
        cursor_col = col;
        cursor_row = row;
    }

    for (int i = 0; message[i] != 0; i++)
    {
        put_char(message[i], color);
    }

    show_cursor();
}

// Revert printing via backspace
void printl_backspace(void)
{
    int previous = cursor_row * screen_cols + cursor_col - 1;

    if (previous < 0)
    {
        return;
    }

    int col = previous % screen_cols;
    int row = previous / screen_cols;

    // Column 0 holds the prompt
    if (col != 0)
    {
        hide_cursor();
        put_cell(col, row, ' ', DEFAULT_COLOR);
        cursor_col = col;
        cursor_row = row;
        show_cursor();
    }
}

// Set cursor column and row
void set_cursor_column_and_row(int col, int row)
{
    hide_cursor();
    cursor_col = col;
    cursor_row = row;
    show_cursor();
}

uint8_t screen_set_mode(uint8_t mode_index)
{
    const struct vga_mode * mode = vga_get_mode(mode_index);

    if (mode == NULL)
    {
        return 0;
    }

    hide_cursor();

    // Keep the lines up to the cursor; drop the oldest ones that do not fit
    int old_cols = screen_cols;
    int kept_rows = cursor_row + 1;
    int first_row = 0;

    if (kept_rows > mode->rows)
    {
        first_row = kept_rows - mode->rows;
        kept_rows = mode->rows;
    }

    int copied_cols = (old_cols < mode->cols) ? old_cols : mode->cols;

    memory_copy(cells, cells_copy, (uint32_t) (screen_cols * screen_rows * 2));

    vga_set_mode(mode_index);

    screen_cols = mode->cols;
    screen_rows = mode->rows;
    screen_text_mode = (mode->memory_model == VGA_MEMORY_TEXT);
    screen_char_height = mode->char_height;
    screen_mode_index = mode_index;

    blank_cells(0, screen_cols * screen_rows);

    for (int row = 0; row < kept_rows; row++)
    {
        memory_copy(cells_copy + (first_row + row) * old_cols * 2,
                    cells + row * screen_cols * 2,
                    (uint32_t) (copied_cols * 2));
    }

    cursor_row = kept_rows - 1;

    if (cursor_col >= screen_cols)
    {
        cursor_col = screen_cols - 1;
    }

    if (screen_text_mode)
    {
        copy_cells_to_text_memory();

        if (cursor_enabled)
        {
            set_hardware_cursor_shape();
        }
        else
        {
            disable_cursor();
        }
    }
    else
    {
        // vga_set_mode() cleared the screen to black, draw the other cells
        for (int row = 0; row < kept_rows; row++)
        {
            for (int col = 0; col < screen_cols; col++)
            {
                int index = (row * screen_cols + col) * 2;

                if (cells[index] != ' ' || (cells[index + 1] & 0x70) != 0)
                {
                    show_cell(col, row, 0);
                }
            }
        }
    }

    show_cursor();

    return 1;
}

int screen_get_mode(void)
{
    return screen_mode_index;
}
