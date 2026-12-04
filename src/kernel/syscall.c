/* DESCRIPTION: E93 System Calls Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "syscall.h"

#include <stddef.h>

#include "app_loader.h"
#include "command_service.h"
#include "process.h"
#include "../cpu/usermode.h"
#include "../drivers/graphics.h"
#include "../drivers/screen.h"
#include "../libc/boolean.h"
#include "../libc/io.h"
#include "../user/syscalls.h"

// A command name is short; the longest is a few letters
#define COMMAND_NAME_SIZE 16

// The texts of the shell's calls, copied out of its memory
static char command_name[COMMAND_NAME_SIZE];
static char command_arguments[INPUT_BUFFER_SIZE];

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

// The graphics calls, which applications make (not the shells)
static uint32_t graphics_call(struct user_program * program, registers_struct_type * registers)
{
    if (app_loader_shell_level(program) != 0)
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

void syscall_handler(registers_struct_type * registers)
{
    struct user_program * program = usermode_current();
    uint32_t result = E93_SYS_ERROR;

    // Only programs in user mode make system calls
    if (program == NULL || (registers->cs & 3) != 3)
    {
        registers->eax = result;
        return;
    }

    switch (registers->eax)
    {
        case E93_SYS_EXIT:
            usermode_exit(registers->ebx);

        case E93_SYS_WRITE:
            result = write_text(program, registers->ebx, registers->ecx, (char) registers->edx);
            break;

        case E93_SYS_READ_CHAR:
            result = (uint8_t) read_char();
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
            if (app_loader_shell_level(program) != 0 &&
                copy_text(program, registers->ebx, command_name, sizeof(command_name)) &&
                copy_text(program, registers->ecx, command_arguments, sizeof(command_arguments)))
            {
                result = command_service_run(command_name, command_arguments);
            }

            break;

        case E93_SYS_RUN:
            // One application runs at a time, started by a shell
            if (app_loader_shell_level(program) != 0 &&
                copy_text(program, registers->ebx, command_arguments, sizeof(command_arguments)))
            {
                uint32_t exit_code = 0;
                result = app_loader_run(command_arguments, &exit_code);
                registers->edx = exit_code;
            }

            break;

        case E93_SYS_SHELL:
            // A shell starts another one, not an application
            if (app_loader_shell_level(program) != 0)
            {
                result = app_loader_run_shell();
            }

            break;

        case E93_SYS_SHELL_LEVEL:
            result = app_loader_shell_level(program);
            break;

        case E93_SYS_PROCESS_ID:
        case E93_SYS_PARENT_ID:
        {
            struct process * process = process_of(program);

            if (process != NULL)
            {
                result = (registers->eax == E93_SYS_PROCESS_ID) ? process->id : process->parent_id;
            }

            break;
        }

        case E93_SYS_GFX_INFO:
        case E93_SYS_GFX_SET_MODE:
        case E93_SYS_GFX_FILL_RECT:
        case E93_SYS_GFX_TEXT:
            result = graphics_call(program, registers);
            break;

        default:
            break;
    }

    // TASKKILL ended this process: in this call, or in the process that it
    // started and that has now ended
    struct process * process = process_of(program);

    if (process != NULL && process->ended)
    {
        usermode_exit(PROCESS_KILLED_EXIT_CODE);
    }

    registers->eax = result;
}
