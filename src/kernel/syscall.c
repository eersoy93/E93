/* DESCRIPTION: E93 System Calls Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "syscall.h"

#include <stddef.h>

#include "app_loader.h"
#include "command_service.h"
#include "file_handle.h"
#include "process.h"
#include "../cpu/timer.h"
#include "../cpu/usermode.h"
#include "../drivers/graphics.h"
#include "../drivers/keyboard.h"
#include "../drivers/mouse.h"
#include "../drivers/rtc.h"
#include "../drivers/screen.h"
#include "../libc/boolean.h"
#include "../libc/io.h"
#include "../user/syscalls.h"

_Static_assert(E93_TICKS_PER_SECOND == TIMER_FREQUENCY, "E93_TICKS_PER_SECOND");

// A command name is short; the longest is a few letters
#define COMMAND_NAME_SIZE 16

// The texts of the shell's calls, copied out of its memory
static char command_name[COMMAND_NAME_SIZE];
static char command_arguments[INPUT_BUFFER_SIZE];

// The paths of the file calls, copied out of the program's memory
static char file_path[PATH_SIZE];
static char second_path[PATH_SIZE];

// Copies the NUL-terminated text at the offset of the program's memory to
// buffer; FALSE if it is not in the memory, or longer than the buffer
static boolean copy_text(struct user_program * program, uint32_t offset, char * buffer, uint32_t size)
{
    for (uint32_t i = 0; i < size; i++)
    {
        if (!usermode_check(program, offset + i, 1) || offset + i < offset)
        {
            return FALSE;
        }

        buffer[i] = *(char *) (program->base + offset + i);

        if (buffer[i] == '\0')
        {
            return TRUE;
        }
    }

    return FALSE;
}

// Prints length bytes from the offset of the program's memory, a part at
// a time through a buffer of the kernel's
static uint32_t write_text(struct user_program * program, uint32_t offset, uint32_t length, char color)
{
    if (!usermode_check(program, offset, length))
    {
        return E93_SYS_ERROR;
    }

    char part[65];
    uint32_t used = 0;

    for (uint32_t i = 0; i < length; i++)
    {
        char character = *(char *) (program->base + offset + i);

        if (character != '\0')
        {
            part[used++] = character;
        }

        if (used == sizeof(part) - 1 || (i == length - 1 && used > 0))
        {
            part[used] = '\0';
            printl_color(part, color);
            used = 0;
        }
    }

    return length;
}

// The x in bits 0-15 and the y in bits 16-31 of a register, signed
static int32_t low_half(uint32_t value)
{
    return (int16_t) (value & 0xFFFF);
}

static int32_t high_half(uint32_t value)
{
    return (int16_t) (value >> 16);
}

// The graphics calls, which applications in the foreground make (not the
// shells, and not those in the background, which share the console with
// them)
static uint32_t graphics_call(struct process * process, registers_struct_type * registers)
{
    struct user_program * program = &process->program;

    if (process->shell_level != 0 || process->background)
    {
        return E93_SYS_ERROR;
    }

    switch (registers->eax)
    {
        case E93_SYS_GFX_INFO:
        {
            if (!usermode_check(program, registers->ebx, sizeof(struct e93_gfx_info)))
            {
                return E93_SYS_ERROR;
            }

            graphics_info((struct e93_gfx_info *) (uintptr_t) (program->base + registers->ebx));
            return 0;
        }

        case E93_SYS_GFX_SET_MODE:
        {
            int32_t mode = graphics_set_mode(registers->ebx);

            return (mode < 0) ? E93_SYS_ERROR : (uint32_t) mode;
        }

        case E93_SYS_GFX_FILL_RECT:
            return graphics_fill_rect(low_half(registers->ebx), high_half(registers->ebx),
                                      (int32_t) (registers->ecx & 0xFFFF), (int32_t) (registers->ecx >> 16),
                                      (uint8_t) registers->edx) ? 0 : E93_SYS_ERROR;

        case E93_SYS_GFX_CLIP:
            return graphics_set_clip(low_half(registers->ebx), high_half(registers->ebx),
                                     (int32_t) (registers->ecx & 0xFFFF), (int32_t) (registers->ecx >> 16))
                   ? 0 : E93_SYS_ERROR;

        default:
            if (!copy_text(program, registers->ecx, command_arguments, sizeof(command_arguments)))
            {
                return E93_SYS_ERROR;
            }

            return graphics_draw_text(low_half(registers->ebx), high_half(registers->ebx), command_arguments,
                                      (uint8_t) registers->edx, (uint8_t) (registers->edx >> 8),
                                      (registers->edx & E93_GFX_TRANSPARENT) != 0) ? 0 : E93_SYS_ERROR;
    }
}

// The text screen of the full-screen applications in the foreground (not
// the shells, and not those in the background, as with graphics_call())
static uint32_t screen_call(struct process * process, registers_struct_type * registers)
{
    struct user_program * program = &process->program;

    if (process->shell_level != 0 || process->background)
    {
        return E93_SYS_ERROR;
    }

    if (registers->eax == E93_SYS_SET_CURSOR_POS)
    {
        int col = (registers->ebx >= (uint32_t) screen_get_cols()) ? screen_get_cols() - 1 : (int) registers->ebx;
        int row = (registers->ecx >= (uint32_t) screen_get_rows()) ? screen_get_rows() - 1 : (int) registers->ecx;

        set_cursor_column_and_row(col, row);
        return 0;
    }

    uint32_t length = registers->edx & 0xFFFF;

    if (!usermode_check(program, registers->ecx, length))
    {
        return E93_SYS_ERROR;
    }

    return (uint32_t) screen_put_text_at((int) (registers->ebx & 0xFFFF), (int) (registers->ebx >> 16),
                                         (const uint8_t *) (uintptr_t) (program->base + registers->ecx),
                                         (int) length, (char) (registers->edx >> 16));
}

// The address in the kernel of size bytes from the offset of the
// program's memory, or NULL if they are not all in it. The pages of the
// running process are mapped while it makes a system call, and the
// kernel does not switch to another process during a file call, so the
// file systems read and write them directly.
static void * user_buffer(struct user_program * program, uint32_t offset, uint32_t size)
{
    if (!usermode_check(program, offset, size))
    {
        return NULL;
    }

    return (void *) (uintptr_t) (program->base + offset);
}

// E93_SYS_ARGUMENTS: the arguments of the process to the size bytes at
// the offset of its memory
static uint32_t copy_arguments(struct process * process, uint32_t offset, uint32_t size)
{
    uint32_t length = 0;

    while (process->arguments[length] != '\0')
    {
        length++;
    }

    if (size == 0)
    {
        return length;
    }

    char * buffer = (char *) user_buffer(&process->program, offset, size);

    if (buffer == NULL)
    {
        return E93_SYS_ERROR;
    }

    uint32_t copied = (length < size - 1) ? length : size - 1;

    for (uint32_t i = 0; i < copied; i++)
    {
        buffer[i] = process->arguments[i];
    }

    buffer[copied] = '\0';
    return length;
}

// The file calls, which all programs may make (user/syscalls.h)
static uint32_t file_call(struct process * process, registers_struct_type * registers)
{
    struct user_program * program = &process->program;
    uint32_t handle = registers->ebx;

    switch (registers->eax)
    {
        case E93_SYS_FILE_READ:
        case E93_SYS_FILE_WRITE:
        {
            void * buffer = user_buffer(program, registers->ecx, registers->edx);

            if (buffer == NULL)
            {
                return E93_SYS_ERROR;
            }

            return (registers->eax == E93_SYS_FILE_READ)
                       ? file_handle_read(process->id, handle, buffer, registers->edx)
                       : file_handle_write(process->id, handle, buffer, registers->edx);
        }

        case E93_SYS_FILE_CLOSE:
            return file_handle_close(process->id, handle);

        case E93_SYS_FILE_SEEK:
            return file_handle_seek(process->id, handle, (int32_t) registers->ecx, registers->edx);

        case E93_SYS_FILE_READ_DIR:
        {
            struct e93_dir_entry * entry = user_buffer(program, registers->ecx, sizeof(struct e93_dir_entry));

            return (entry == NULL) ? E93_SYS_ERROR : file_handle_read_dir(process->id, handle, entry);
        }

        default:
            break;
    }

    // The calls with a path
    if (!copy_text(program, registers->ebx, file_path, sizeof(file_path)))
    {
        return E93_SYS_ERROR;
    }

    switch (registers->eax)
    {
        case E93_SYS_FILE_OPEN:
            return file_handle_open(process->id, file_path, registers->ecx);

        case E93_SYS_FILE_STAT:
        {
            struct e93_dir_entry * entry = user_buffer(program, registers->ecx, sizeof(struct e93_dir_entry));

            return (entry == NULL) ? E93_SYS_ERROR : file_handle_stat(file_path, entry);
        }

        case E93_SYS_FILE_DELETE:
            return file_handle_delete(file_path);

        case E93_SYS_FILE_MKDIR:
            return file_handle_make_directory(file_path);

        case E93_SYS_FILE_RMDIR:
            return file_handle_remove_directory(file_path);

        default:
            if (!copy_text(program, registers->ecx, second_path, sizeof(second_path)))
            {
                return E93_SYS_ERROR;
            }

            return file_handle_rename(file_path, second_path);
    }
}

// Waits for a key, while the other processes go on. Only the process in
// the foreground gets the keys: one in the background waits until
// TASKKILL ends it. Returns 0 then.
static uint32_t read_key(struct process * process)
{
    while (!process->ended)
    {
        if (process_has_keyboard(process))
        {
            char character = keyboard_get_char();

            if (character != 0)
            {
                return (uint8_t) character;
            }
        }

        process_wait();
    }

    return 0;
}

// The events of E93_SYS_MOUSE: the mouse's counter differs from the one
// that the program saw, or a key waits for it
static uint32_t mouse_events(struct process * process, boolean use_mouse, uint32_t seen)
{
    struct mouse_state state;
    uint32_t events = 0;

    if (use_mouse)
    {
        mouse_get_state(&state);
        events |= (state.sequence != seen) ? E93_MOUSE_EVENT_MOUSE : 0;
    }

    if (process_has_keyboard(process) && keyboard_has_char())
    {
        events |= E93_MOUSE_EVENT_KEY;
    }

    return events;
}

// E93_SYS_MOUSE, for the applications in the foreground (as graphics_call())
static uint32_t mouse_call(struct process * process, registers_struct_type * registers)
{
    struct user_program * program = &process->program;
    boolean wait = (registers->ecx & E93_MOUSE_WAIT) != 0;

    // Only the process that gets the keys waits
    if (process->shell_level != 0 || process->background || (wait && !process_has_keyboard(process)) ||
        !usermode_check(program, registers->ebx, sizeof(struct e93_mouse)))
    {
        return E93_SYS_ERROR;
    }

    boolean use_mouse = mouse_present() && graphics_active();

    if (!use_mouse && !wait)
    {
        return E93_SYS_ERROR;
    }

    uint32_t seen = ((struct e93_mouse *) (uintptr_t) (program->base + registers->ebx))->sequence;
    uint32_t events = mouse_events(process, use_mouse, seen);

    // The other processes go on meanwhile; the program's pages are mapped
    // again when process_wait() comes back
    while (wait && events == 0 && !process->ended)
    {
        process_wait();
        events = mouse_events(process, use_mouse, seen);
    }

    if (!use_mouse)
    {
        return events;
    }

    struct mouse_state state;
    struct e93_mouse * mouse = (struct e93_mouse *) (uintptr_t) (program->base + registers->ebx);

    mouse_get_state(&state);
    mouse->x = (int16_t) state.x;
    mouse->y = (int16_t) state.y;
    mouse->buttons = state.buttons;
    mouse->reserved = 0;
    mouse->reserved2 = 0;
    mouse->sequence = state.sequence;
    return events;
}

// E93_SYS_TIME: the date and the time of the real-time clock to the
// struct e93_time at the offset of the program's memory
static uint32_t time_call(struct user_program * program, uint32_t offset)
{
    struct e93_time * result = (struct e93_time *) user_buffer(program, offset, sizeof(struct e93_time));
    struct rtc_time now;

    if (result == NULL || !rtc_read(&now))
    {
        return E93_SYS_ERROR;
    }

    result->year = now.year;
    result->month = now.month;
    result->day = now.day;
    result->hour = now.hour;
    result->minute = now.minute;
    result->second = now.second;
    result->reserved = 0;
    return 0;
}

void syscall_handler(registers_struct_type * registers)
{
    struct process * process = process_current();
    uint32_t result = E93_SYS_ERROR;

    // Only programs in user mode make system calls
    if (process == NULL || (registers->cs & 3) != 3)
    {
        registers->eax = result;
        return;
    }

    struct user_program * program = &process->program;

    switch (registers->eax)
    {
        case E93_SYS_EXIT:
            process_exit(registers->ebx, 0);

        case E93_SYS_WRITE:
            result = write_text(program, registers->ebx, registers->ecx, (char) registers->edx);
            break;

        case E93_SYS_READ_CHAR:
            result = read_key(process);
            break;

        case E93_SYS_MOVE_CURSOR:
            screen_move_cursor((int) registers->ebx);
            result = 0;
            break;

        case E93_SYS_SET_CURSOR:
            if (registers->ebx == E93_CURSOR_HIDDEN)
            {
                disable_cursor();
            }
            else
            {
                enable_cursor((uint8_t) registers->ebx, (uint8_t) registers->ecx);
            }

            result = 0;
            break;

        case E93_SYS_BACKSPACE:
            printl_backspace();
            result = 0;
            break;

        case E93_SYS_SCREEN_SIZE:
            result = ((uint32_t) screen_get_rows() << 16) | (uint16_t) screen_get_cols();
            break;

        case E93_SYS_COMMAND:
            // The commands reach the hardware and the files: for the shell only
            if (process->shell_level != 0 &&
                copy_text(program, registers->ebx, command_name, sizeof(command_name)) &&
                copy_text(program, registers->ecx, command_arguments, sizeof(command_arguments)))
            {
                result = command_service_run(command_name, command_arguments);
            }

            break;

        case E93_SYS_RUN:
            // Started by a shell, in the foreground or in the background
            if (process->shell_level != 0 &&
                copy_text(program, registers->ebx, command_arguments, sizeof(command_arguments)))
            {
                uint32_t exit_code = 0;
                result = app_loader_run(command_arguments, &exit_code);
                registers->edx = exit_code;
            }

            break;

        case E93_SYS_SHELL:
            // A shell starts another one, not an application
            if (process->shell_level != 0)
            {
                result = app_loader_run_shell();
            }

            break;

        case E93_SYS_SHELL_LEVEL:
            result = process->shell_level;
            break;

        case E93_SYS_PROCESS_ID:
        case E93_SYS_PARENT_ID:
            result = (registers->eax == E93_SYS_PROCESS_ID) ? process->id : process->parent_id;
            break;

        case E93_SYS_PUT_TEXT:
        case E93_SYS_SET_CURSOR_POS:
            result = screen_call(process, registers);
            break;

        case E93_SYS_ARGUMENTS:
            result = copy_arguments(process, registers->ebx, registers->ecx);
            break;

        case E93_SYS_CHECK_BREAK:
            // Ctrl+C is for the process that gets the keys
            result = process_has_keyboard(process) ? keyboard_take_break() : 0;
            break;

        case E93_SYS_GFX_INFO:
        case E93_SYS_GFX_SET_MODE:
        case E93_SYS_GFX_FILL_RECT:
        case E93_SYS_GFX_TEXT:
        case E93_SYS_GFX_CLIP:
            result = graphics_call(process, registers);
            break;

        case E93_SYS_MOUSE:
            result = mouse_call(process, registers);
            break;

        case E93_SYS_TIME:
            result = time_call(program, registers->ebx);
            break;

        case E93_SYS_CLOCK:
            result = timer_get_ticks() - process->start_ticks;
            break;

        case E93_SYS_FILE_OPEN:
        case E93_SYS_FILE_READ:
        case E93_SYS_FILE_WRITE:
        case E93_SYS_FILE_CLOSE:
        case E93_SYS_FILE_SEEK:
        case E93_SYS_FILE_READ_DIR:
        case E93_SYS_FILE_STAT:
        case E93_SYS_FILE_DELETE:
        case E93_SYS_FILE_MKDIR:
        case E93_SYS_FILE_RMDIR:
        case E93_SYS_FILE_RENAME:
            result = file_call(process, registers);
            break;

        default:
            break;
    }

    // TASKKILL ended this process: in this call, while it waited, or in
    // the process that it started and that has now ended
    if (process->ended)
    {
        process_exit(PROCESS_KILLED_EXIT_CODE, 0);
    }

    registers->eax = result;
}
