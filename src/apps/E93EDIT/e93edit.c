/* DESCRIPTION: E93 Text Editor Application Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// E93EDIT, a full-screen text editor:
//
//     RUN \APPS\E93EDIT [file]
//
// The first row shows the file's name (with * when it has changes), the
// last row the line and the column of the cursor, INS or OVR, the line
// ending and the keys, and the rows between them the text. Without a file
// name, it asks for one. A file that is not there is a new, empty one.
//
// The text is in a gap buffer (edit_buffer.c) of EDIT_CAPACITY bytes in
// the application's memory (at most 256 KB with its stack and its code);
// a larger file is not opened. The screen is drawn row by row and compared
// with what it shows (shown[]), and only the cells that change are sent
// to the kernel with E93_SYS_PUT_TEXT.
//
// F2 saves the text to a file of the same name with the extension .$$$,
// then deletes the file and gives the new one its name, so that a failed
// save does not lose the file.

#include "../../user/e93.h"
#include "edit_buffer.h"
#include "edit_view.h"

// The text, the most screen that E93 has, and the parts of a save
#define EDIT_CAPACITY (176 * 1024)
#define SCREEN_COLS_MAX 160
#define SCREEN_ROWS_MAX 64
#define SAVE_PART_SIZE 4096

#define TEXT_COLOR    WHITE_ON_BLUE
#define SPECIAL_COLOR YELLOW_ON_BLUE    // Control characters, as ^M without the ^
#define BAR_COLOR     BLACK_ON_CYAN     // The title row and the status row
#define MESSAGE_COLOR BRIGHTWHITE_ON_RED

// The cursor's scan lines in insert and overwrite mode, as the shell's
#define CURSOR_INSERT_START 15
#define CURSOR_OVERWRITE_START 0
#define CURSOR_END 15

static uint8_t text_memory[EDIT_CAPACITY];
static uint8_t save_part[SAVE_PART_SIZE];

// A cell is its character in bits 0-7 and its color in bits 8-15
static uint16_t shown[SCREEN_ROWS_MAX * SCREEN_COLS_MAX];
static uint16_t row_cells[SCREEN_COLS_MAX];
static char run_text[SCREEN_COLS_MAX];

static struct edit_buffer buffer;
static struct edit_view view;
static struct e93_dir_entry entry;

static char path[E93_ARGUMENTS_SIZE];
static char temp_path[E93_ARGUMENTS_SIZE + 8];
static char message[SCREEN_COLS_MAX + 1];

static int screen_cols;
static int screen_rows;
static uint8_t ending = EDIT_ENDING_CRLF;
static int modified = 0;
static int message_shown = 0;
static int screen_used = 0;         // The editor has drawn on the screen

static uint32_t text_length(const char * text)
{
    uint32_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    return length;
}

// Adds text to the NUL-terminated text of size bytes at out
static void append(char * out, uint32_t size, const char * text)
{
    uint32_t length = text_length(out);

    while (*text != '\0' && length < size - 1)
    {
        out[length++] = *text++;
    }

    out[length] = '\0';
}

static void append_number(char * out, uint32_t size, uint32_t number)
{
    char digits[11];
    int count = 0;

    do
    {
        digits[count++] = (char) ('0' + number % 10);
        number /= 10;
    } while (number != 0);

    char text[11];

    for (int i = 0; i < count; i++)
    {
        text[i] = digits[count - 1 - i];
    }

    text[count] = '\0';
    append(out, size, text);
}

// The rows of the screen: built in row_cells, then sent where they differ
// from what the screen shows

static void clear_row(uint8_t color)
{
    for (int col = 0; col < screen_cols; col++)
    {
        row_cells[col] = (uint16_t) (' ' | (color << 8));
    }
}

static void put_row_text(int col, const char * text, uint8_t color)
{
    for (; *text != '\0' && col < screen_cols; text++, col++)
    {
        row_cells[col] = (uint16_t) ((uint8_t) *text | (color << 8));
    }
}

static void send_row(int row)
{
    uint16_t * old = &shown[row * screen_cols];
    int col = 0;

    while (col < screen_cols)
    {
        if (row_cells[col] == old[col])
        {
            col++;
            continue;
        }

        // A run of changed cells of one color
        int start = col;
        uint16_t color = row_cells[col] >> 8;
        uint32_t count = 0;

        while (col < screen_cols && row_cells[col] != old[col] && (row_cells[col] >> 8) == color)
        {
            run_text[count++] = (char) (row_cells[col] & 0xFF);
            old[col] = row_cells[col];
            col++;
        }

        e93_put_text(start, row, run_text, count, (uint8_t) color);
        screen_used = 1;
    }
}

static void draw_title(void)
{
    clear_row(BAR_COLOR);
    put_row_text(0, " E93EDIT - ", BAR_COLOR);
    put_row_text(11, (path[0] != '\0') ? path : "(no name)", BAR_COLOR);

    if (modified)
    {
        put_row_text(11 + (int) text_length(path), " *", BAR_COLOR);
    }

    send_row(0);
}

// The last row: a message, or where the cursor is
static void draw_status(void)
{
    int row = screen_rows - 1;

    if (message_shown)
    {
        clear_row(MESSAGE_COLOR);
        put_row_text(1, message, MESSAGE_COLOR);
        send_row(row);
        return;
    }

    char status[SCREEN_COLS_MAX + 1] = " Ln ";

    append_number(status, sizeof(status), view.line + 1);
    append(status, sizeof(status), "/");
    append_number(status, sizeof(status), buffer.lines);
    append(status, sizeof(status), " Col ");
    append_number(status, sizeof(status), edit_view_column(&view) + 1);
    append(status, sizeof(status), view.overwrite ? " OVR " : " INS ");
    append(status, sizeof(status), (ending == EDIT_ENDING_CRLF) ? "CRLF" : "LF");
    append(status, sizeof(status), "  F1 Help F2 Save Esc Quit");
    clear_row(BAR_COLOR);
    put_row_text(0, status, BAR_COLOR);
    send_row(row);
}

// The cell of a byte of the text: a control character is shown as the
// letter of its Ctrl key, in another color
static uint16_t text_cell(uint8_t character)
{
    if (character < 0x20 || character == 0x7F)
    {
        return (uint16_t) ((character ^ 0x40) | (SPECIAL_COLOR << 8));
    }

    return (uint16_t) (character | (TEXT_COLOR << 8));
}

// The line that starts at offset, from the column view.left
static void draw_line(uint32_t offset)
{
    uint32_t end = edit_buffer_line_end(&buffer, offset);
    uint32_t right = view.left + (uint32_t) screen_cols;
    uint32_t column = 0;

    for (; offset < end && column < right; offset++)
    {
        uint8_t character = edit_buffer_char_at(&buffer, offset);
        uint32_t next = (character == '\t') ? (column / EDIT_TAB_WIDTH + 1) * EDIT_TAB_WIDTH : column + 1;
        uint16_t cell = (character == '\t') ? (uint16_t) (' ' | (TEXT_COLOR << 8)) : text_cell(character);

        for (; column < next && column < right; column++)
        {
            if (column >= view.left)
            {
                row_cells[column - view.left] = cell;
            }
        }
    }
}

static void place_cursor(void)
{
    e93_set_cursor_pos((int) (edit_view_column(&view) - view.left), (int) (1 + view.line - view.top_line));
    e93_show_cursor(view.overwrite ? CURSOR_OVERWRITE_START : CURSOR_INSERT_START, CURSOR_END);
}

static void draw(void)
{
    uint32_t offset = view.top;

    draw_title();

    for (uint32_t row = 0; row < view.rows; row++)
    {
        clear_row(TEXT_COLOR);

        if (offset != EDIT_NO_LINE)
        {
            draw_line(offset);
            offset = edit_buffer_next_line(&buffer, offset);
        }

        send_row((int) row + 1);
    }

    draw_status();
    place_cursor();
}

// Clears the screen and puts the cursor at its top left corner, for the
// shell, if the editor has drawn on it
static void leave_screen(void)
{
    if (!screen_used)
    {
        return;
    }

    for (int row = 0; row < screen_rows; row++)
    {
        clear_row(WHITE_ON_BLACK);
        send_row(row);
    }

    e93_set_cursor_pos(0, 0);
    e93_check_break();
}

static void show_message(const char * text)
{
    message[0] = '\0';
    append(message, sizeof(message), text);
    message_shown = 1;
}

// The text of an error of the file calls
static const char * error_text(uint32_t error)
{
    switch (error)
    {
        case E93_FILE_ERROR_NOT_FOUND:
            return "File not found.";
        case E93_FILE_ERROR_IS_DIRECTORY:
            return "This is a directory.";
        case E93_FILE_ERROR_INVALID_NAME:
        case E93_FILE_ERROR_PATH_TOO_LONG:
            return "Invalid file name.";
        case E93_FILE_ERROR_READ_ONLY:
            return "The drive cannot be written.";
        case E93_FILE_ERROR_ACCESS_DENIED:
            return "The file is read-only.";
        case E93_FILE_ERROR_DISK_FULL:
        case E93_FILE_ERROR_ROOT_FULL:
        case E93_FILE_ERROR_DIRECTORY_FULL:
            return "The disk is full.";
        case E93_FILE_ERROR_IN_USE:
        case E93_FILE_ERROR_BUSY:
            return "The file is in use.";
        case E93_FILE_ERROR_INVALID_DRIVE:
        case E93_FILE_ERROR_NO_DRIVE:
            return "Invalid drive.";
        case E93_FILE_ERROR_NO_MEDIUM:
            return "The drive has no disk.";
        default:
            return "Disk error.";
    }
}

// Shows "<what>: <error>" in the status row
static void show_error(const char * what, uint32_t error)
{
    show_message(what);
    append(message, sizeof(message), ": ");
    append(message, sizeof(message), error_text(error));
}

// Reads a line of text on the status row after the prompt into out (of
// size bytes); 0 if Esc was pressed
static int ask_line(const char * prompt, char * out, uint32_t size)
{
    uint32_t length = 0;
    int row = screen_rows - 1;
    int prompt_length = (int) text_length(prompt);

    out[0] = '\0';

    while (1)
    {
        clear_row(BAR_COLOR);
        put_row_text(0, prompt, BAR_COLOR);
        put_row_text(prompt_length, out, BAR_COLOR);
        send_row(row);
        e93_set_cursor_pos(prompt_length + (int) length, row);
        e93_show_cursor(CURSOR_INSERT_START, CURSOR_END);

        uint8_t key = (uint8_t) e93_read_char();

        if (key == E93_KEY_ESCAPE)
        {
            return 0;
        }

        if (key == E93_KEY_ENTER && length > 0)
        {
            return 1;
        }

        if (key == E93_KEY_BACKSPACE && length > 0)
        {
            out[--length] = '\0';
        }
        else if (key >= ' ' && key <= '~' && length < size - 1 && prompt_length + (int) length < screen_cols - 1)
        {
            out[length++] = (char) key;
            out[length] = '\0';
        }
    }
}

// Reads the file into the buffer; returns 0 or the error (E93_SYS_ERROR
// for a file that is too large)
static uint32_t load_file(void)
{
    edit_buffer_init(&buffer, text_memory, EDIT_CAPACITY);

    uint32_t result = e93_stat(path, &entry);

    if (result == E93_FILE_ERROR_NOT_FOUND)
    {
        ending = EDIT_ENDING_CRLF;
        show_message("New file.");
        return 0;
    }

    if (e93_is_error(result))
    {
        return result;
    }

    if (entry.is_directory)
    {
        return E93_FILE_ERROR_IS_DIRECTORY;
    }

    if (entry.size_high != 0 || entry.size_low > EDIT_CAPACITY)
    {
        return E93_SYS_ERROR;
    }

    uint32_t handle = e93_open(path, E93_OPEN_READ);

    if (e93_is_error(handle))
    {
        return handle;
    }

    uint32_t total = 0;

    while (1)
    {
        // The file may be longer than its size said: it is never cut
        uint32_t count = (total < EDIT_CAPACITY) ? e93_read(handle, text_memory + total, EDIT_CAPACITY - total)
                                                 : e93_read(handle, save_part, 1);

        if (e93_is_error(count) || (total == EDIT_CAPACITY && count > 0))
        {
            e93_close(handle);
            return e93_is_error(count) ? count : E93_SYS_ERROR;
        }

        if (count == 0)
        {
            break;
        }

        total += count;
    }

    e93_close(handle);
    ending = edit_buffer_load_raw(&buffer, total);
    return 0;
}

// The name of the file with the extension .$$$ (or .$$1 for a file whose
// extension is $$$), in the same directory, in temp_path
static void make_temp_path(void)
{
    uint32_t length = text_length(path);
    uint32_t name_start = 0;
    uint32_t dot = length;

    for (uint32_t i = 0; i < length; i++)
    {
        if (path[i] == '\\' || path[i] == '/' || path[i] == ':')
        {
            name_start = i + 1;
            dot = length;
        }
        else if (path[i] == '.')
        {
            dot = i;
        }
    }

    if (dot == name_start)
    {
        dot = length;
    }

    const char * extension = ".$$$";

    if (length - dot == 4 && path[dot + 1] == '$' && path[dot + 2] == '$' && path[dot + 3] == '$')
    {
        extension = ".$$1";
    }

    for (uint32_t i = 0; i < dot; i++)
    {
        temp_path[i] = path[i];
    }

    temp_path[dot] = '\0';
    append(temp_path, sizeof(temp_path), extension);
}

// Writes the text with its line ending to a new file of the name; deletes
// it again if that fails. Returns 0 or the error.
static uint32_t write_file(const char * name)
{
    uint32_t handle = e93_open(name, E93_OPEN_CREATE | E93_OPEN_TRUNCATE);

    if (e93_is_error(handle))
    {
        return handle;
    }

    struct edit_save save;
    uint32_t result = 0;

    edit_save_start(&save);

    while (1)
    {
        uint32_t count = edit_buffer_save_chunk(&buffer, &save, save_part, sizeof(save_part), ending);

        if (count == 0)
        {
            break;
        }

        uint32_t written = e93_file_write(handle, save_part, count);

        if (e93_is_error(written) || written != count)
        {
            result = e93_is_error(written) ? written : E93_FILE_ERROR_DISK_FULL;
            break;
        }
    }

    e93_close(handle);

    if (result != 0)
    {
        e93_delete(name);
    }

    return result;
}

// F2: returns 1 if the file was saved, or 0 after showing why not
static int save_file(void)
{
    uint32_t result = e93_stat(path, &entry);
    int exists = !e93_is_error(result);

    if (exists && entry.is_directory)
    {
        show_error("Not saved", E93_FILE_ERROR_IS_DIRECTORY);
        return 0;
    }

    make_temp_path();
    result = write_file(temp_path);

    if (result != 0)
    {
        show_error("Not saved", result);
        return 0;
    }

    if (exists)
    {
        result = e93_delete(path);

        if (e93_is_error(result))
        {
            e93_delete(temp_path);
            show_error("Not saved", result);
            return 0;
        }
    }

    result = e93_rename(temp_path, path);

    if (e93_is_error(result))
    {
        show_message("Saved as ");
        append(message, sizeof(message), temp_path);
        append(message, sizeof(message), ", not renamed: ");
        append(message, sizeof(message), error_text(result));
        return 0;
    }

    modified = 0;
    show_message("Saved.");
    return 1;
}

static const char * const help_lines[] = {
    "E93EDIT keys",
    "",
    "Arrow keys   Move the cursor",
    "Home, End    Go to the start or the end of the line",
    "PgUp, PgDn   Go up or down by a screen",
    "Enter        Split the line at the cursor",
    "Backspace    Delete the character before the cursor",
    "Delete       Delete the character at the cursor",
    "Insert       Switch between inserting (INS) and typing over (OVR)",
    "Tab          Insert a tab (stops every 8 columns)",
    "F1           Show this help",
    "F2           Save the file",
    "F4           Delete the line",
    "Esc          Quit; asks whether to save the changes",
    "",
    "Press a key to go back to the text.",
};

static void show_help(void)
{
    uint32_t count = sizeof(help_lines) / sizeof(help_lines[0]);

    for (uint32_t row = 0; row < view.rows; row++)
    {
        clear_row(TEXT_COLOR);

        if (row < count)
        {
            put_row_text(2, help_lines[row], TEXT_COLOR);
        }

        send_row((int) row + 1);
    }

    e93_hide_cursor();
    e93_read_char();
}

// Esc: returns 1 if the editor may end
static int ask_quit(void)
{
    if (!modified)
    {
        return 1;
    }

    show_message("Save changes? (Y/N/Esc)");
    draw();
    e93_set_cursor_pos((int) text_length(message) + 1, screen_rows - 1);

    while (1)
    {
        uint8_t key = (uint8_t) e93_read_char();

        message_shown = 0;

        if (key == 'y' || key == 'Y')
        {
            return save_file();
        }

        if (key == 'n' || key == 'N')
        {
            return 1;
        }

        if (key == E93_KEY_ESCAPE)
        {
            return 0;
        }

        message_shown = 1;
    }
}

// What a change of the text did: it is modified, or the text is full
static void changed(int result)
{
    if (result == EDIT_DONE)
    {
        modified = 1;
    }
    else if (result == EDIT_FULL)
    {
        show_message("The text is full: at most ");
        append_number(message, sizeof(message), EDIT_CAPACITY);
        append(message, sizeof(message), " bytes.");
    }
}

static void edit(void)
{
    while (1)
    {
        draw();

        uint8_t key = (uint8_t) e93_read_char();

        message_shown = 0;

        switch (key)
        {
            case E93_KEY_UP:
                edit_view_up(&view);
                break;
            case E93_KEY_DOWN:
                edit_view_down(&view);
                break;
            case E93_KEY_LEFT:
                edit_view_left(&view);
                break;
            case E93_KEY_RIGHT:
                edit_view_right(&view);
                break;
            case E93_KEY_HOME:
                edit_view_home(&view);
                break;
            case E93_KEY_END:
                edit_view_end(&view);
                break;
            case E93_KEY_PAGE_UP:
                edit_view_page_up(&view);
                break;
            case E93_KEY_PAGE_DOWN:
                edit_view_page_down(&view);
                break;
            case E93_KEY_INSERT:
                view.overwrite = !view.overwrite;
                break;
            case E93_KEY_ENTER:
                changed(edit_view_enter(&view));
                break;
            case E93_KEY_BACKSPACE:
                changed(edit_view_backspace(&view));
                break;
            case E93_KEY_DELETE:
                changed(edit_view_delete(&view));
                break;
            case E93_KEY_F4:
                changed(edit_view_delete_line(&view));
                break;
            case E93_KEY_F1:
                show_help();
                break;
            case E93_KEY_F2:
                save_file();
                break;
            case E93_KEY_ESCAPE:
                if (ask_quit())
                {
                    return;
                }

                break;
            default:
                if (key == E93_KEY_TAB || (key >= ' ' && key != 0x7F))
                {
                    changed(edit_view_type(&view, key));
                }

                break;
        }
    }
}

// Takes the blanks off both ends of the text
static void trim(char * text)
{
    uint32_t start = 0;
    uint32_t length = text_length(text);

    while (text[start] == ' ')
    {
        start++;
    }

    while (length > start && text[length - 1] == ' ')
    {
        length--;
    }

    for (uint32_t i = start; i < length; i++)
    {
        text[i - start] = text[i];
    }

    text[length - start] = '\0';
}

int main(void)
{
    e93_screen_size(&screen_cols, &screen_rows);

    if (screen_cols > SCREEN_COLS_MAX)
    {
        screen_cols = SCREEN_COLS_MAX;
    }

    if (screen_rows > SCREEN_ROWS_MAX)
    {
        screen_rows = SCREEN_ROWS_MAX;
    }

    if (screen_rows < 3 || screen_cols < 1)
    {
        e93_print("E93EDIT needs a screen of 3 rows or more.\n", ERROR_COLOR);
        return 1;
    }

    if (e93_arguments(path, sizeof(path)) >= sizeof(path))
    {
        e93_print("The file name is too long.\n", ERROR_COLOR);
        return 1;
    }

    trim(path);

    // Nothing is known about the screen yet: every cell is drawn
    for (int i = 0; i < SCREEN_ROWS_MAX * SCREEN_COLS_MAX; i++)
    {
        shown[i] = 0xFFFF;
    }

    edit_buffer_init(&buffer, text_memory, EDIT_CAPACITY);
    edit_view_init(&view, &buffer, (uint32_t) screen_rows - 2, (uint32_t) screen_cols);

    if (path[0] == '\0')
    {
        draw();

        if (!ask_line(" File: ", path, sizeof(path)))
        {
            leave_screen();
            return 0;
        }

        trim(path);
    }

    uint32_t result = load_file();

    if (result != 0)
    {
        // The shell shows why, after the editor
        leave_screen();

        if (result == E93_SYS_ERROR)
        {
            show_message("File too large: ");
            append(message, sizeof(message), path);
            append(message, sizeof(message), " (at most ");
            append_number(message, sizeof(message), EDIT_CAPACITY);
            append(message, sizeof(message), " bytes)\n");
        }
        else
        {
            show_message(path);
            append(message, sizeof(message), ": ");
            append(message, sizeof(message), error_text(result));
            append(message, sizeof(message), "\n");
        }

        e93_print(message, ERROR_COLOR);
        return 1;
    }

    edit_view_init(&view, &buffer, (uint32_t) screen_rows - 2, (uint32_t) screen_cols);
    edit();
    leave_screen();
    return 0;
}
