/* DESCRIPTION: E93 Screen Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "screen.h"

#include "display.h"
#include "font.h"
#include "serial.h"
#include "vga.h"
#include "../cpu/drvutils.h"
#include "../cpu/ports.h"
#include "../libc/utf8.h"

#include <stdint.h>

#define CELL_COUNT_LIMIT (VIDEO_CONSOLE_COLS_LIMIT * VIDEO_CONSOLE_ROWS_LIMIT)

// A cell is the Unicode code point (bits 0-23) and the attribute (bits
// 24-31): the colors, as in text modes
typedef uint32_t cell_type;

#define CELL(character, attribute) (((uint32_t) (attribute) << 24) | ((character) & 0xFFFFFF))
#define CELL_CHARACTER(cell) ((cell) & 0xFFFFFF)
#define CELL_ATTRIBUTE(cell) ((uint8_t) ((cell) >> 24))
#define BLANK_CELL CELL(' ', CLRSCR_COLOR)

// The characters of the console, row by row. Text modes show them in the
// text memory with code page 437; graphics modes draw them with the
// Unicode font. They are also used to keep the text when the mode changes.
static cell_type cells[CELL_COUNT_LIMIT];
static cell_type cells_copy[CELL_COUNT_LIMIT];

// The printed text is UTF-8; a character may come in more than one call
static struct utf8_decoder decoder;

static int screen_cols = BOOT_COLS;
static int screen_rows = BOOT_ROWS;
static uint8_t screen_text_mode = 1;
static uint8_t screen_char_height = 16;

static int cursor_col = 0;
static int cursor_row = 0;
static uint8_t cursor_enabled = 0;
static uint8_t cursor_start_line = 15;
static uint8_t cursor_end_line = 15;
static uint8_t cursor_drawn = 0;  // Graphics modes: the cursor cell has the underline


// Private Kernel API Definitions

static void write_text_memory(int index)
{
    volatile uint8_t * video_memory = display_text_memory();

    video_memory[index * 2] = font_unicode_to_cp437(CELL_CHARACTER(cells[index]));
    video_memory[index * 2 + 1] = CELL_ATTRIBUTE(cells[index]);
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
        cells[i] = BLANK_CELL;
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
        display_draw_char(col, row, CELL_CHARACTER(cells[index]), CELL_ATTRIBUTE(cells[index]), cursor);
    }
}

static void put_cell(int col, int row, uint32_t character, char attribute)
{
    int index = row * screen_cols + col;

    cells[index] = CELL(character, (uint8_t) attribute);
    show_cell(col, row, VGA_CURSOR_NONE);
    serial_console_cell(col, row, character, (uint8_t) attribute);
}

static void set_hardware_cursor_position(int position)
{
    uint16_t port = display_crtc_port();

    port_byte_out(port, 14);
    port_byte_out((uint16_t) (port + 1), (unsigned char) (position >> 8));
    port_byte_out(port, 15);
    port_byte_out((uint16_t) (port + 1), (unsigned char) (position & 0xff));
}

static void set_hardware_cursor_shape(void)
{
    // Keep the scan lines inside the character, such as in 8 line modes
    uint8_t last_line = (uint8_t) (screen_char_height - 1);
    uint8_t start = (cursor_start_line > last_line) ? last_line : cursor_start_line;
    uint8_t end = (cursor_end_line > last_line) ? last_line : cursor_end_line;

    display_set_cursor_shape(start, end);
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

    serial_console_cursor(cursor_col, cursor_row);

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
    int last_row = (screen_rows - 1) * screen_cols;

    if (screen_text_mode || display_scroll_up())
    {
        memory_copy((uint8_t *) (cells + screen_cols), (uint8_t *) cells,
                    (uint32_t) (sizeof(cell_type) * screen_cols * (screen_rows - 1)));
        blank_cells(last_row, screen_cols);

        if (screen_text_mode)
        {
            copy_cells_to_text_memory();
            return;
        }

        for (int col = 0; col < screen_cols; col++)
        {
            show_cell(col, screen_rows - 1, VGA_CURSOR_NONE);
        }

        return;
    }

    // Without a quick way to move the picture, only the cells that change
    // are drawn again; most of a console is blank. The rows are moved up
    // one by one, so each row is read before it is written.
    for (int index = 0; index < last_row; index++)
    {
        if (cells[index] != cells[index + screen_cols])
        {
            cells[index] = cells[index + screen_cols];
            show_cell(index % screen_cols, index / screen_cols, VGA_CURSOR_NONE);
        }
    }

    for (int index = last_row; index < last_row + screen_cols; index++)
    {
        if (cells[index] != BLANK_CELL)
        {
            cells[index] = BLANK_CELL;
            show_cell(index % screen_cols, screen_rows - 1, VGA_CURSOR_NONE);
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
        serial_console_cursor(cursor_col, cursor_row);
        serial_console_newline();
        cursor_col = 0;
        cursor_row++;
    }
    else
    {
        put_cell(cursor_col, cursor_row, character, attribute);
        cursor_col++;

        if (cursor_col >= screen_cols)
        {
            serial_console_newline();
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
        display_fill((CLRSCR_COLOR >> 4) & 0x07);
    }

    cursor_col = 0;
    cursor_row = 0;
    serial_console_clear();
    show_cursor();
}

// Disable cursor
void disable_cursor(void)
{
    cursor_enabled = 0;

    if (screen_text_mode)
    {
        port_byte_out(display_crtc_port(), 0x0a);
        port_byte_out((uint16_t) (display_crtc_port() + 1), 0x20);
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

int screen_put_text_at(int col, int row, const uint8_t * text, int length, char attribute)
{
    if (col < 0 || row < 0 || col >= screen_cols || row >= screen_rows || length <= 0)
    {
        return 0;
    }

    if (length > screen_cols - col)
    {
        length = screen_cols - col;
    }

    // A graphics mode draws the cursor into its cell, which may be one of them
    hide_cursor();

    for (int i = 0; i < length; i++)
    {
        put_cell(col + i, row, text[i], attribute);
    }

    show_cursor();
    return length;
}

uint8_t screen_set_mode(uint16_t mode_number)
{
    if (display_find_mode(mode_number) == NULL)
    {
        return 0;
    }

    hide_cursor();

    int old_cols = screen_cols;
    int old_cursor_row = cursor_row;

    memory_copy((uint8_t *) cells, (uint8_t *) cells_copy,
                (uint32_t) (sizeof(cell_type) * screen_cols * screen_rows));

    // On failure, the display has the default mode
    uint8_t set = display_set_mode(mode_number);
    const struct video_mode * mode = display_find_mode(display_current_mode());

    screen_cols = mode->cols;
    screen_rows = mode->rows;
    screen_text_mode = (mode->model == VIDEO_MODEL_TEXT);
    screen_char_height = mode->char_height;

    // Keep the lines up to the cursor; drop the oldest ones that do not fit
    int kept_rows = old_cursor_row + 1;
    int first_row = 0;

    if (kept_rows > screen_rows)
    {
        first_row = kept_rows - screen_rows;
        kept_rows = screen_rows;
    }

    int copied_cols = (old_cols < screen_cols) ? old_cols : screen_cols;

    blank_cells(0, screen_cols * screen_rows);

    for (int row = 0; row < kept_rows; row++)
    {
        memory_copy((uint8_t *) (cells_copy + (first_row + row) * old_cols),
                    (uint8_t *) (cells + row * screen_cols),
                    (uint32_t) (sizeof(cell_type) * copied_cols));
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
        // The new mode has a black screen, draw the other cells
        for (int row = 0; row < kept_rows; row++)
        {
            for (int col = 0; col < screen_cols; col++)
            {
                int index = row * screen_cols + col;

                if (cells[index] != BLANK_CELL)
                {
                    show_cell(col, row, VGA_CURSOR_NONE);
                }
            }
        }
    }

    screen_mirror_serial();
    show_cursor();

    return set;
}

void screen_mirror_serial(void)
{
    if (!serial_console_on())
    {
        return;
    }

    serial_console_clear();

    for (int index = 0; index < screen_cols * screen_rows; index++)
    {
        if (cells[index] != BLANK_CELL)
        {
            serial_console_cell(index % screen_cols, index / screen_cols, CELL_CHARACTER(cells[index]),
                                CELL_ATTRIBUTE(cells[index]));
        }
    }

    serial_console_cursor(cursor_col, cursor_row);
}

int screen_get_mode(void)
{
    return display_current_mode();
}

int screen_get_cols(void)
{
    return screen_cols;
}

int screen_get_rows(void)
{
    return screen_rows;
}
