/* DESCRIPTION: E93 User-Mode Program Loader Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "app_loader.h"

#include <stddef.h>

#include "app_elf.h"
#include "multiboot.h"
#include "process.h"
#include "../cpu/gdt.h"
#include "../cpu/halt.h"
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

// The shells that run: shell_programs[0] is the first one, and
// shell_count is how many run. The first shell's memory is in the BSS, the
// others' from the heap (NULL until a SHELL needs it), kept for the next
// shells of that level.
static uint8_t shell_memory[SHELL_MEMORY_SIZE] __attribute__((aligned(16)));
static uint8_t * shell_memories[SHELL_LEVELS_MAX] = { shell_memory };
static struct user_program shell_programs[SHELL_LEVELS_MAX];
static uint32_t shell_count = 0;

// The application's memory (from the heap at the first RUN), and its name
// for the messages
static uint8_t * app_memory = NULL;
static struct user_program app_program;
static char app_name[64];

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

// Loads the program into the memory and fills in where it is, its entry
// and its stack. Returns APP_ELF_OK, an APP_ELF_ error, or LOAD_READ_ERROR
// with the VFS result in *read_result.
static uint8_t load_program(struct program_source * source, uint8_t * memory, uint32_t memory_size,
                            uint32_t stack_size, struct user_program * program, uint8_t * read_result)
{
    uint8_t header[APP_ELF_HEADER_SIZE];
    uint32_t header_size = (source->size < sizeof(header)) ? source->size : sizeof(header);

    *read_result = source_read(source, 0, header, header_size);

    if (*read_result != VFS_OK)
    {
        return LOAD_READ_ERROR;
    }

    struct app_elf_image image;
    uint8_t result = app_elf_read(header, header_size, source->size, memory_size, stack_size, &image);

    if (result != APP_ELF_OK)
    {
        return result;
    }

    // Zeros where no data is loaded: the BSS, the gaps and the stack
    for (uint32_t i = 0; i < image.size; i++)
    {
        memory[i] = 0;
    }

    for (uint32_t i = 0; i < image.segment_count; i++)
    {
        struct app_elf_segment * segment = &image.segments[i];
        *read_result = source_read(source, segment->offset, memory + segment->address, segment->file_size);

        if (*read_result != VFS_OK)
        {
            return LOAD_READ_ERROR;
        }
    }

    program->base = (uint32_t) memory;
    program->size = image.size;
    program->entry = image.entry;
    program->stack = image.size;
    return APP_ELF_OK;
}

// Whether the last name of the path (after its last '/' or '\\') is
// SHELL_FILE_NAME, in any case
static boolean is_shell_file_name(const char * path)
{
    const char * name = path;

    for (uint32_t i = 0; path[i] != '\0'; i++)
    {
        if (path[i] == '/' || path[i] == '\\')
        {
            name = path + i + 1;
        }
    }

    const char * expected = SHELL_FILE_NAME;
    uint32_t i = 0;

    for (; name[i] != '\0' && expected[i] != '\0'; i++)
    {
        char letter = name[i];
        char expected_letter = expected[i];

        if (letter >= 'a' && letter <= 'z')
        {
            letter = (char) (letter - 'a' + 'A');
        }

        if (expected_letter >= 'a' && expected_letter <= 'z')
        {
            expected_letter = (char) (expected_letter - 'a' + 'A');
        }

        if (letter != expected_letter)
        {
            return FALSE;
        }
    }

    return name[i] == '\0' && expected[i] == '\0';
}

boolean app_loader_find_shell(const struct multiboot_info * info)
{
    if (!(info->flags & MULTIBOOT_HAS_MODULES))
    {
        return FALSE;
    }

    const struct multiboot_module * modules = (const struct multiboot_module *) (uintptr_t) info->modules_address;

    for (uint32_t i = 0; i < info->modules_count; i++)
    {
        const struct multiboot_module * module = &modules[i];

        if (module->string == 0 || module->end <= module->start ||
            !is_shell_file_name((const char *) (uintptr_t) module->string))
        {
            continue;
        }

        shell_file = (const uint8_t *) (uintptr_t) module->start;
        shell_file_size = module->end - module->start;

        // The heap must not give the memory of the file
        memory_reserve_until(module->end);

        return TRUE;
    }

    return FALSE;
}

// Runs the loaded program as a process (kernel/process.h) until it ends,
// and returns its exit code in *code. Returns FALSE, after printing why,
// if no more processes can run.
static boolean run_process(struct user_program * program, const char * image, uint32_t * code)
{
    struct process * process = process_create(program, image);

    if (process == NULL)
    {
        println("No more processes can run.", ERROR_COLOR);
        return FALSE;
    }

    *code = usermode_run(program);
    process_end(process);
    return TRUE;
}

// Loads the shell of the level (0 for the first shell) from its ELF file
// (the module of the boot loader) into its memory, and runs it until it
// ends. Returns FALSE if it could not be loaded.
static boolean run_shell(uint32_t level)
{
    if (shell_file == NULL)
    {
        println("The shell cannot be loaded: the boot loader did not load " SHELL_FILE_PATH ".", ERROR_COLOR);
        return FALSE;
    }

    struct program_source source = {
        .volume = NULL,
        .bytes = shell_file,
        .size = shell_file_size
    };
    struct user_program * program = &shell_programs[level];
    uint8_t read_result = VFS_OK;

    program->name = "The shell";
    program->code_selector = USER_SHELL_CODE_SELECTOR;
    program->data_selector = USER_SHELL_DATA_SELECTOR;

    if (load_program(&source, shell_memories[level], SHELL_MEMORY_SIZE, SHELL_STACK_SIZE, program,
                     &read_result) != APP_ELF_OK)
    {
        println("The shell cannot be loaded.", ERROR_COLOR);
        return FALSE;
    }

    uint32_t code = 0;
    shell_count = level + 1;
    boolean ran = run_process(program, SHELL_FILE_NAME, &code);
    shell_count = level;
    return ran;
}

void app_loader_start_shell(void)
{
    println("Starting the shell...", OUTPUT_COLOR);

    while (TRUE)
    {
        if (!run_shell(0))
        {
            halt();
        }

        // An exception stopped it (the first shell does not end otherwise)
        println("Starting the shell again...", WARNING_COLOR);
    }
}

uint32_t app_loader_shell_level(struct user_program * program)
{
    for (uint32_t i = 0; i < shell_count; i++)
    {
        if (program == &shell_programs[i])
        {
            return i + 1;
        }
    }

    return 0;
}

uint32_t app_loader_run_shell(void)
{
    uint32_t level = shell_count;

    if (level >= SHELL_LEVELS_MAX)
    {
        char number[12] = "";
        int_to_ascii(SHELL_LEVELS_MAX, number);
        print("No more shells can be started: at most ", ERROR_COLOR);
        print(number, ERROR_COLOR);
        println(" can run.", ERROR_COLOR);
        return E93_RUN_FAILED;
    }

    if (shell_memories[level] == NULL)
    {
        shell_memories[level] = (uint8_t *) kmalloc(SHELL_MEMORY_SIZE, 1, NULL);

        if (shell_memories[level] == NULL)
        {
            println("Out of memory: the kernel heap has no room for another shell.", ERROR_COLOR);
            return E93_RUN_FAILED;
        }
    }

    if (!run_shell(level))
    {
        return E93_RUN_FAILED;
    }

    return shell_programs[level].stopped ? E93_RUN_STOPPED : E93_RUN_OK;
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

uint32_t app_loader_run(char * arguments, uint32_t * exit_code)
{
    *exit_code = 0;

    char * path = path_argument("RUN", arguments);

    if (path == NULL)
    {
        return E93_RUN_FAILED;
    }

    if (path[0] == '\0')
    {
        println("Usage: RUN <file>", ERROR_COLOR);
        return E93_RUN_FAILED;
    }

    struct vfs_volume * volume = NULL;
    path = open_application(path, &volume);

    if (path == NULL)
    {
        return E93_RUN_FAILED;
    }

    if (app_memory == NULL)
    {
        app_memory = (uint8_t *) kmalloc(APP_MEMORY_SIZE, 1, NULL);

        if (app_memory == NULL)
        {
            println("Out of memory: the kernel heap has no room for applications.", ERROR_COLOR);
            return E93_RUN_FAILED;
        }
    }

    struct program_source source = {
        .volume = volume,
        .node = app_entry.node,
        .bytes = NULL,
        .size = (app_entry.node.size > 0xFFFFFFFF) ? 0xFFFFFFFF : (uint32_t) app_entry.node.size
    };
    uint8_t read_result = VFS_OK;
    uint8_t result = load_program(&source, app_memory, APP_MEMORY_SIZE, APP_STACK_SIZE, &app_program,
                                  &read_result);

    switch (result)
    {
        case APP_ELF_OK:
            break;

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

    // Its name as it is on the disk, for the messages
    uint32_t length = 0;

    while (app_entry.name[length] != '\0' && length < sizeof(app_name) - 1)
    {
        app_name[length] = app_entry.name[length];
        length++;
    }

    app_name[length] = '\0';
    app_program.name = app_name;
    app_program.code_selector = USER_APP_CODE_SELECTOR;
    app_program.data_selector = USER_APP_DATA_SELECTOR;

    uint32_t code = 0;

    // The mode of the console comes back after an application's graphics
    graphics_program_start();
    boolean ran = run_process(&app_program, app_name, &code);
    graphics_program_end();

    if (!ran)
    {
        return E93_RUN_FAILED;
    }

    if (app_program.stopped)
    {
        return E93_RUN_STOPPED;
    }

    *exit_code = code;
    return E93_RUN_OK;
}
