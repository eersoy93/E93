/* DESCRIPTION: E93 User-Mode Program Loader Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "app_loader.h"

#include <stddef.h>

#include "app_elf.h"
#include "boot_module.h"
#include "multiboot.h"
#include "process.h"
#include "../cpu/gdt.h"
#include "../cpu/halt.h"
#include "../cpu/paging.h"
#include "../drivers/graphics.h"
#include "../fs/vfs.h"
#include "../libc/boolean.h"
#include "../libc/file_libc.h"
#include "../libc/io.h"
#include "../libc/memory.h"
#include "../libc/string.h"
#include "../user/syscalls.h"

// The ELF file of the shell, a module that the boot loader loaded with the
// kernel (NULL without it), which every shell is loaded from
static const uint8_t * shell_file = NULL;
static uint32_t shell_file_size = 0;

// The file of RUN
static struct vfs_dir_entry app_entry;

// The path of RUN with APP_EXTENSION added
static char extended_path[PATH_SIZE + sizeof(APP_EXTENSION)];

// Where a program is loaded from: a file of a volume, or bytes in memory
struct program_source
{
    struct vfs_volume * volume;    // NULL for bytes
    struct vfs_node node;
    const uint8_t * bytes;
    uint32_t size;
};

// load_program() could not read the file
#define LOAD_READ_ERROR 0xFF

static uint8_t source_read(struct program_source * source, uint32_t offset, uint8_t * buffer, uint32_t size)
{
    if (source->volume == NULL)
    {
        for (uint32_t i = 0; i < size; i++)
        {
            buffer[i] = source->bytes[offset + i];
        }

        return VFS_OK;
    }

    while (size > 0)
    {
        uint32_t done = 0;
        uint8_t result = source->volume->operations->read(source->volume, &source->node, offset, buffer, size,
                                                          &done);

        if (result != VFS_OK)
        {
            return result;
        }

        // The file is shorter than its size says
        if (done == 0 || done > size)
        {
            return VFS_ERROR_CORRUPT;
        }

        offset += done;
        buffer += done;
        size -= done;
    }

    return VFS_OK;
}

// load_program() could not make the process; process_create() has printed why
#define LOAD_NO_PROCESS 0xFE

// Makes a process of the program and loads the program into its address
// space, with its entry and its stack. Returns APP_ELF_OK with the
// process in *created, an APP_ELF_ error, LOAD_NO_PROCESS, or
// LOAD_READ_ERROR with the VFS result in *read_result.
static uint8_t load_program(struct program_source * source, uint32_t memory_size, uint32_t stack_size,
                            const char * image, uint32_t shell_level, uint8_t background,
                            struct process ** created, uint8_t * read_result)
{
    uint8_t header[APP_ELF_HEADER_SIZE];
    uint32_t header_size = (source->size < sizeof(header)) ? source->size : sizeof(header);

    *read_result = source_read(source, 0, header, header_size);

    if (*read_result != VFS_OK)
    {
        return LOAD_READ_ERROR;
    }

    struct app_elf_image elf;
    uint8_t result = app_elf_read(header, header_size, source->size, memory_size, stack_size, &elf);

    if (result != APP_ELF_OK)
    {
        return result;
    }

    // Its pages are zeroed: the BSS, the gaps and the stack need no data
    struct process * process = process_create(image, elf.size, shell_level, background);

    if (process == NULL)
    {
        return LOAD_NO_PROCESS;
    }

    process_load_begin(process);

    for (uint32_t i = 0; i < elf.segment_count && *read_result == VFS_OK; i++)
    {
        struct app_elf_segment * segment = &elf.segments[i];
        *read_result = source_read(source, segment->offset, (uint8_t *) (uintptr_t) (USER_BASE + segment->address),
                                   segment->file_size);
    }

    process_load_end();

    if (*read_result != VFS_OK)
    {
        process_discard(process);
        return LOAD_READ_ERROR;
    }

    process->program.entry = elf.entry;
    process->program.stack = elf.size;
    *created = process;
    return APP_ELF_OK;
}

boolean app_loader_find_shell(const struct multiboot_info * info)
{
    const struct multiboot_module * module = boot_module_find(info, SHELL_FILE_NAME);

    if (module == NULL)
    {
        return FALSE;
    }

    shell_file = (const uint8_t *) (uintptr_t) module->start;
    shell_file_size = module->end - module->start;

    // The heap must not give the memory of the file
    memory_reserve_until(module->end);

    return TRUE;
}

// Loads a shell of the level (1 for the first shell) from its ELF file
// (the module of the boot loader) and starts it as a child of the running
// process; NULL after printing why if it could not be loaded
static struct process * start_shell(uint32_t level)
{
    if (shell_file == NULL)
    {
        println("The shell cannot be loaded: the boot loader did not load " SHELL_FILE_PATH ".", ERROR_COLOR);
        return NULL;
    }

    struct program_source source = {
        .volume = NULL,
        .bytes = shell_file,
        .size = shell_file_size
    };
    struct process * process = NULL;
    uint8_t read_result = VFS_OK;
    uint8_t result = load_program(&source, SHELL_MEMORY_SIZE, SHELL_STACK_SIZE, SHELL_FILE_NAME, level, FALSE,
                                  &process, &read_result);

    if (result != APP_ELF_OK)
    {
        if (result != LOAD_NO_PROCESS)
        {
            println("The shell cannot be loaded.", ERROR_COLOR);
        }

        return NULL;
    }

    process->program.name = "The shell";
    process->program.code_selector = USER_SHELL_CODE_SELECTOR;
    process->program.data_selector = USER_SHELL_DATA_SELECTOR;
    process_start(process);
    return process;
}

void app_loader_start_shell(void)
{
    if (!paging_init())
    {
        println("Out of memory: the kernel heap has no room for the page tables.", ERROR_COLOR);
        halt();
    }

    println("Starting the shell...", OUTPUT_COLOR);

    while (TRUE)
    {
        struct process * shell = start_shell(1);

        if (shell == NULL)
        {
            halt();
        }

        // The kernel's own code waits here while the processes run
        uint8_t stopped = 0;
        process_wait_for(shell, &stopped);

        // An exception stopped it (the first shell does not end otherwise)
        println("Starting the shell again...", WARNING_COLOR);
    }
}

uint32_t app_loader_run_shell(void)
{
    uint32_t level = process_current()->shell_level + 1;

    if (level > SHELL_LEVELS_MAX)
    {
        char number[12] = "";
        int_to_ascii(SHELL_LEVELS_MAX, number);
        print("No more shells can be started: at most ", ERROR_COLOR);
        print(number, ERROR_COLOR);
        println(" can run.", ERROR_COLOR);
        return E93_RUN_FAILED;
    }

    struct process * shell = start_shell(level);

    if (shell == NULL)
    {
        return E93_RUN_FAILED;
    }

    uint8_t stopped = 0;
    process_wait_for(shell, &stopped);
    return stopped ? E93_RUN_STOPPED : E93_RUN_OK;
}

// Whether the last name of the path has a '.', as in "HELLO.ELF"
static boolean has_extension(const char * path)
{
    boolean found = FALSE;

    for (uint32_t i = 0; path[i] != '\0'; i++)
    {
        if (path[i] == '.')
        {
            found = TRUE;
        }
        else if (path[i] == '\\' || path[i] == '/' || path[i] == ':')
        {
            found = FALSE;
        }
    }

    return found;
}

// Opens the file of the path, or of the path with APP_EXTENSION if there
// is no file of the path and its name has no extension. Prints an error
// and returns NULL if neither is a file; returns the path that was opened.
static char * open_application(char * path, struct vfs_volume ** volume)
{
    uint8_t result = vfs_open(path, volume, &app_entry, NULL, 0);

    if (result == VFS_ERROR_NOT_FOUND && !has_extension(path) &&
        strlen(path) + strlen(APP_EXTENSION) < sizeof(extended_path))
    {
        extended_path[0] = '\0';
        strcat(extended_path, path);
        strcat(extended_path, APP_EXTENSION);

        uint8_t extended_result = vfs_open(extended_path, volume, &app_entry, NULL, 0);

        if (extended_result != VFS_ERROR_NOT_FOUND)
        {
            path = extended_path;
            result = extended_result;
        }
    }

    if (result == VFS_OK && app_entry.node.is_directory)
    {
        result = VFS_ERROR_IS_DIRECTORY;
    }

    if (result != VFS_OK)
    {
        print_file_error(path, result);
        return NULL;
    }

    return path;
}

// Whether the arguments start with the switch /B (in any case), which is
// then taken off them
static boolean take_background_switch(char ** arguments)
{
    char * text = *arguments;

    while (*text == ' ')
    {
        text++;
    }

    if (text[0] != '/' || (text[1] != 'B' && text[1] != 'b') || (text[2] != ' ' && text[2] != '\0'))
    {
        return FALSE;
    }

    text += 2;

    while (*text == ' ')
    {
        text++;
    }

    *arguments = text;
    return TRUE;
}

// Splits the text of RUN into the path, in double quotes or up to the
// first blank, and the text after it, the application's arguments
// (E93_SYS_ARGUMENTS), in *rest without the blanks around them. Returns
// the path, or NULL after printing why.
static char * split_path(char * text, char ** rest)
{
    char * end = text;
    char * path = text;

    if (*text == '"')
    {
        path = text + 1;
        end = path;

        while (*end != '\0' && *end != '"')
        {
            end++;
        }

        if (*end != '"')
        {
            println("The closing \" is missing.", ERROR_COLOR);
            return NULL;
        }
    }
    else
    {
        while (*end != '\0' && *end != ' ')
        {
            end++;
        }
    }

    char * after = (*end == '\0') ? end : end + 1;
    *end = '\0';

    while (*after == ' ')
    {
        after++;
    }

    uint32_t length = strlen(after);

    while (length > 0 && after[length - 1] == ' ')
    {
        after[--length] = '\0';
    }

    if (length >= E93_ARGUMENTS_SIZE)
    {
        print("The arguments of the application are too long: at most ", ERROR_COLOR);
        char number[12] = "";
        int_to_ascii(E93_ARGUMENTS_SIZE - 1, number);
        print(number, ERROR_COLOR);
        println(" characters.", ERROR_COLOR);
        return NULL;
    }

    *rest = after;
    return path;
}

uint32_t app_loader_run(char * arguments, uint32_t * exit_code)
{
    *exit_code = 0;

    boolean background = take_background_switch(&arguments);
    char * program_arguments = NULL;
    char * path = split_path(arguments, &program_arguments);

    if (path == NULL)
    {
        return E93_RUN_FAILED;
    }

    if (path[0] == '\0')
    {
        println("Usage: RUN [/B] <file> [arguments]", ERROR_COLOR);
        return E93_RUN_FAILED;
    }

    struct vfs_volume * volume = NULL;
    path = open_application(path, &volume);

    if (path == NULL)
    {
        return E93_RUN_FAILED;
    }

    struct program_source source = {
        .volume = volume,
        .node = app_entry.node,
        .bytes = NULL,
        .size = (app_entry.node.size > 0xFFFFFFFF) ? 0xFFFFFFFF : (uint32_t) app_entry.node.size
    };
    struct process * process = NULL;
    uint8_t read_result = VFS_OK;

    // Its name as it is on the disk, for the messages and TASKLIST
    uint8_t result = load_program(&source, APP_MEMORY_SIZE, APP_STACK_SIZE, app_entry.name, 0, background,
                                  &process, &read_result);

    switch (result)
    {
        case APP_ELF_OK:
            break;

        case LOAD_NO_PROCESS:
            return E93_RUN_FAILED;

        case LOAD_READ_ERROR:
            print_file_error(path, read_result);
            return E93_RUN_FAILED;

        case APP_ELF_TOO_LARGE:
            print("The application does not fit in its memory: ", ERROR_COLOR);
            println(path, INPUT_COLOR);
            return E93_RUN_FAILED;

        case APP_ELF_BAD_HEADERS:
            print("The application file is damaged: ", ERROR_COLOR);
            println(path, INPUT_COLOR);
            return E93_RUN_FAILED;

        default:
            print("Not an E93 application: ", ERROR_COLOR);
            println(path, INPUT_COLOR);
            return E93_RUN_FAILED;
    }

    // It fits: split_path() checked its length
    uint32_t length = 0;

    while (program_arguments[length] != '\0')
    {
        process->arguments[length] = program_arguments[length];
        length++;
    }

    process->arguments[length] = '\0';
    process->program.name = process->image;
    process->program.code_selector = USER_APP_CODE_SELECTOR;
    process->program.data_selector = USER_APP_DATA_SELECTOR;

    if (background)
    {
        char number[12] = "";

        process_start(process);
        int_to_ascii((int32_t) process->id, number);
        print("Started process ", OUTPUT_COLOR);
        print(number, OUTPUT_COLOR);
        print(" (", OUTPUT_COLOR);
        print(process->image, OUTPUT_COLOR);
        println(") in the background.", OUTPUT_COLOR);
        return E93_RUN_OK;
    }

    // The mode of the console comes back after an application's graphics
    uint8_t stopped = 0;

    graphics_program_start();
    process_start(process);
    uint32_t code = process_wait_for(process, &stopped);
    graphics_program_end();

    if (stopped)
    {
        return E93_RUN_STOPPED;
    }

    *exit_code = code;
    return E93_RUN_OK;
}
