/* DESCRIPTION: E93 Screen Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "screen.h"

#include "font.h"
#include "vga.h"
#include "../cpu/drvutils.h"
#include "../cpu/ports.h"
#include "../libc/utf8.h"

#include <stdint.h>

#define CELL_COUNT_LIMIT (VGA_CONSOLE_COLS_LIMIT * VGA_CONSOLE_ROWS_LIMIT)

struct cell {
    uint32_t character;  // Unicode code point
    uint8_t attribute;   // Colors, as in text modes
};

// The characters of the console, row by row. Text modes show them at
// 0xB8000 with code page 437; graphics modes draw them with the Unicode
// font. They are also used to keep the text when the mode changes.
static struct cell cells[CELL_COUNT_LIMIT];
static struct cell cells_copy[CELL_COUNT_LIMIT];

// The printed text is UTF-8; a character may come in more than one call
static struct utf8_decoder decoder;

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

static void write_text_memory(int index)
{
    uint8_t * video_memory = (uint8_t *) VIDEO_ADDRESS;

    video_memory[index * 2] = font_unicode_to_cp437(cells[index].character);
    video_memory[index * 2 + 1] = cells[index].attribute;
}

static void copy_cells_to_text_memory(void)
{
    for (int i = 0; i < screen_cols * screen_rows; i++)
    {
        write_text_memory(i);
    }
}

static void blank_cells(int first_cell, int cell_count)
{
    for (int i = first_cell; i < first_cell + cell_count; i++)
    {
        cells[i].character = ' ';
        cells[i].attribute = CLRSCR_COLOR;
    }
}

// Shows a cell of the console on the screen
static void show_cell(int col, int row, uint8_t cursor)
{
    int index = row * screen_cols + col;

    if (screen_text_mode)
    {
        write_text_memory(index);
    }
    else
    {
        vga_draw_char(col, row, cells[index].character, cells[index].attribute, cursor);
    }
}

static void put_cell(int col, int row, uint32_t character, char attribute)
{
    int index = row * screen_cols + col;

    cells[index].character = character;
    cells[index].attribute = (uint8_t) attribute;
    show_cell(col, row, VGA_CURSOR_NONE);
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
        show_cell(cursor_col, cursor_row, VGA_CURSOR_NONE);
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
        // The cursor that starts at the top is a block, as in text modes
        show_cell(cursor_col, cursor_row, (cursor_start_line == 0) ? VGA_CURSOR_BLOCK : VGA_CURSOR_UNDERLINE);
        cursor_drawn = 1;
    }
}

static void scroll_up(void)
{
    memory_copy((uint8_t *) (cells + screen_cols), (uint8_t *) cells,
                (uint32_t) (sizeof(struct cell) * screen_cols * (screen_rows - 1)));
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
            show_cell(col, screen_rows - 1, VGA_CURSOR_NONE);
        }
    }
}

// Prints a Unicode character at the cursor and moves the cursor
static void put_char(uint32_t character, char attribute)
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

// Print UTF-8 message at specific location with specfific color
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
        uint32_t characters[2];
        uint8_t count = utf8_decode_byte(&decoder, (uint8_t) message[i], characters);

        for (uint8_t c = 0; c < count; c++)
        {
            put_char(characters[c], color);
        }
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

    // The caller only erases characters that it printed, so column 0 is
    // erased too: it is the prompt only on the first row of a line, and a
    // long line goes on from column 0 of the next rows.
    hide_cursor();
    put_cell(col, row, ' ', DEFAULT_COLOR);
    cursor_col = col;
    cursor_row = row;
    show_cursor();
}

void screen_move_cursor(int cells)
{
    int position = cursor_row * screen_cols + cursor_col + cells;
    int last = screen_rows * screen_cols - 1;

    if (position < 0)
    {
        position = 0;
    }
    else if (position > last)
    {
        position = last;
    }

    hide_cursor();
    cursor_col = position % screen_cols;
    cursor_row = position / screen_cols;
    show_cursor();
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

    memory_copy((uint8_t *) cells, (uint8_t *) cells_copy,
                (uint32_t) (sizeof(struct cell) * screen_cols * screen_rows));

    vga_set_mode(mode_index);

    screen_cols = mode->cols;
    screen_rows = mode->rows;
    screen_text_mode = (mode->memory_model == VGA_MEMORY_TEXT);
    screen_char_height = mode->char_height;
    screen_mode_index = mode_index;

    blank_cells(0, screen_cols * screen_rows);

    for (int row = 0; row < kept_rows; row++)
    {
        memory_copy((uint8_t *) (cells_copy + (first_row + row) * old_cols),
                    (uint8_t *) (cells + row * screen_cols),
                    (uint32_t) (sizeof(struct cell) * copied_cols));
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
                int index = row * screen_cols + col;

                if (cells[index].character != ' ' || (cells[index].attribute & 0x70) != 0)
                {
                    show_cell(col, row, VGA_CURSOR_NONE);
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

int screen_get_cols(void)
{
    return screen_cols;
}

int screen_get_rows(void)
{
    return screen_rows;
}
