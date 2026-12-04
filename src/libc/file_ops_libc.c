/* DESCRIPTION: E93 C Library File Writing Commands Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "file_ops_libc.h"

#include "../fs/fs_name.h"
#include "../fs/path.h"
#include "../fs/vfs.h"
#include "../kernel/command_service.h"
#include "boolean.h"
#include "file_libc.h"
#include "io.h"
#include "string.h"

// Files are copied through this buffer, a part at a time
#define COPY_BUFFER_SIZE 8192

// Room for "X:" and a path
#define CALL_PATH_SIZE (PATH_SIZE + 2)

// The answers of ask()
#define ANSWER_YES 'Y'
#define ANSWER_NO  'N'
#define ANSWER_ALL 'A'

// The files that a command works on: the files of a directory whose names
// match a pattern, or one entry
struct source_set
{
    struct vfs_volume * volume;
    struct vfs_dir_entry directory;    // The directory that has them
    char directory_path[PATH_SIZE];    // Its path on the volume, with the names as on the disk
    char pattern[VFS_NAME_SIZE];
    uint8_t whole;                     // All files of the directory
    uint8_t single;                    // Only entry
    uint8_t given;                     // single: entry was given out
    struct vfs_dir_entry entry;
    uint32_t position;
};

// Where a command puts files: a directory, and a name for one file ("" if
// the files keep their names)
struct destination
{
    struct vfs_volume * volume;
    struct vfs_dir_entry directory;
    char directory_path[PATH_SIZE];
    char name[VFS_NAME_SIZE];
};

static uint8_t copy_buffer[COPY_BUFFER_SIZE];
static struct source_set sources;
static struct destination target;
static struct vfs_dir_entry file;
static struct vfs_dir_entry existing;
static char path_text[PATH_SIZE];
static char call_source[CALL_PATH_SIZE];
static char call_target[CALL_PATH_SIZE];
static char source_shown[CALL_PATH_SIZE];
static char target_shown[CALL_PATH_SIZE];

static uint32_t text_length(const char * text)
{
    uint32_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    return length;
}

static void copy_text(char * to, const char * from, uint32_t size)
{
    uint32_t i = 0;

    while (from[i] != '\0' && i + 1 < size)
    {
        to[i] = from[i];
        i++;
    }

    to[i] = '\0';
}

// Splits the arguments into words, in place: a word is a text in double
// quotes, or ends at a space. A word of a '/' and a letter of switches (in
// upper case) is a switch: its bit (1 << its index in switches) is set in
// *given. Returns the number of other words, or -1 after printing an error.
static int32_t read_words(char * name, char * arguments, char ** words, uint32_t max, const char * switches,
                          uint32_t * given)
{
    uint32_t count = 0;
    char * at = arguments;

    *given = 0;

    while (1)
    {
        while (*at == ' ')
        {
            at++;
        }

        if (*at == '\0')
        {
            return (int32_t) count;
        }

        char * word = at;
        uint8_t quoted = (*at == '"');

        if (quoted)
        {
            word = ++at;

            while (*at != '\0' && *at != '"')
            {
                at++;
            }

            if (*at != '"')
            {
                println("The closing \" is missing.", ERROR_COLOR);
                return -1;
            }

            *at++ = '\0';

            if (*at != ' ' && *at != '\0')
            {
                command_argument_error(name, at);
                return -1;
            }
        }
        else
        {
            while (*at != '\0' && *at != ' ')
            {
                at++;
            }

            if (*at == ' ')
            {
                *at++ = '\0';
            }
        }

        if (!quoted && word[0] == '/' && word[1] != '\0' && word[2] == '\0')
        {
            char letter = (word[1] >= 'a' && word[1] <= 'z') ? (char) (word[1] - 'a' + 'A') : word[1];
            uint8_t known = FALSE;

            for (uint32_t i = 0; switches[i] != '\0'; i++)
            {
                if (switches[i] == letter)
                {
                    *given |= 1U << i;
                    known = TRUE;
                }
            }

            if (known)
            {
                continue;
            }
        }

        if (count == max)
        {
            command_argument_error(name, word);
            return -1;
        }

        words[count++] = word;
    }
}

// Prints the question and waits for one of the keys (upper case letters,
// typed in either case); shows the key and returns it
static char ask(char * question, const char * keys)
{
    print(question, WARNING_COLOR);

    while (1)
    {
        char key = read_char();

        if (key >= 'a' && key <= 'z')
        {
            key = (char) (key - 'a' + 'A');
        }

        for (uint32_t i = 0; keys[i] != '\0'; i++)
        {
            if (keys[i] == key)
            {
                char shown[3] = { key, '\n', '\0' };

                print(shown, INPUT_COLOR);
                return key;
            }
        }
    }
}

// Writes the path of the name in the directory (a path on the volume) into
// path_text; returns FALSE if it is too long
static uint8_t join_path(const char * directory, const char * name)
{
    uint32_t length = text_length(directory);
    uint32_t name_length = text_length(name);
    uint32_t separator = (length > 1) ? 1 : 0;

    if (length + separator + name_length >= PATH_SIZE)
    {
        return FALSE;
    }

    copy_text(path_text, directory, PATH_SIZE);

    if (separator)
    {
        path_text[length++] = '/';
    }

    copy_text(path_text + length, name, PATH_SIZE - length);
    return TRUE;
}

// Writes "X:" and path_text for the vfs_ functions
static void call_path(struct vfs_volume * volume, char * text)
{
    text[0] = volume->letter;
    text[1] = ':';
    copy_text(text + 2, path_text, CALL_PATH_SIZE - 2);
}

// Makes the path of the name in the directory, for the messages ("C:\DOCS\A.TXT")
// and, with call, for the vfs_ functions. Returns FALSE if it is too long.
static uint8_t make_paths(struct vfs_volume * volume, const char * directory, const char * name, char * shown,
                          char * call)
{
    if (!join_path(directory, name))
    {
        return FALSE;
    }

    vfs_format_path(volume, path_text, shown, CALL_PATH_SIZE);

    if (call != NULL)
    {
        call_path(volume, call);
    }

    return TRUE;
}

// Cuts the last name from a path on a volume: "/DOCS/A.TXT" becomes "/DOCS",
// "/A.TXT" becomes "/"
static void cut_last_name(char * path)
{
    uint32_t last = 0;

    for (uint32_t i = 0; path[i] != '\0'; i++)
    {
        if (path[i] == '/')
        {
            last = i;
        }
    }

    path[(last == 0) ? 1 : last] = '\0';
}

// Opens what the input names: the files whose names match the wildcards in
// its last name, all files of a directory (unless keep_directory, when a
// directory is itself the entry), or one entry
static uint8_t open_sources(char * input, uint8_t keep_directory, struct source_set * set)
{
    uint32_t start = 0;

    set->whole = FALSE;
    set->single = FALSE;
    set->given = FALSE;
    set->position = 0;
    set->pattern[0] = '\0';

    // The last name starts after the last separator, or after "X:"
    if (((input[0] >= 'A' && input[0] <= 'Z') || (input[0] >= 'a' && input[0] <= 'z')) && input[1] == ':')
    {
        start = 2;
    }

    for (uint32_t i = 0; input[i] != '\0'; i++)
    {
        if (input[i] == '\\' || input[i] == '/')
        {
            start = i + 1;
        }
    }

    if (fs_has_wildcards(input + start))
    {
        char saved = input[start];

        if (text_length(input + start) >= VFS_NAME_SIZE)
        {
            return VFS_ERROR_INVALID_NAME;
        }

        copy_text(set->pattern, input + start, VFS_NAME_SIZE);

        // The directory: the input without its last name
        input[start] = '\0';
        uint8_t result = vfs_open(input, &set->volume, &set->directory, set->directory_path, PATH_SIZE);
        input[start] = saved;

        if (result == VFS_OK && !set->directory.node.is_directory)
        {
            result = VFS_ERROR_NOT_DIRECTORY;
        }

        set->whole = (strcmp(set->pattern, "*") == 0 || strcmp(set->pattern, "*.*") == 0);
        return result;
    }

    uint8_t result = vfs_open(input, &set->volume, &set->entry, set->directory_path, PATH_SIZE);

    if (result != VFS_OK)
    {
        return result;
    }

    if (set->entry.node.is_directory && !keep_directory)
    {
        set->directory = set->entry;
        copy_text(set->pattern, "*", VFS_NAME_SIZE);
        set->whole = TRUE;
        return VFS_OK;
    }

    set->single = TRUE;
    cut_last_name(set->directory_path);
    vfs_parent_node(&set->entry, &set->directory.node);

    return VFS_OK;
}

// Gives the next source: VFS_OK, VFS_END after the last one, or an error
static uint8_t next_source(struct source_set * set, struct vfs_dir_entry * found)
{
    if (set->single)
    {
        if (set->given)
        {
            return VFS_END;
        }

        set->given = TRUE;
        *found = set->entry;
        return VFS_OK;
    }

    uint8_t result = VFS_OK;

    while ((result = set->volume->operations->read_directory(set->volume, &set->directory.node, &set->position,
                                                             found)) == VFS_OK)
    {
        // Files only; links of the CD-ROM have no data of their own
        if (found->node.is_directory || found->is_link)
        {
            continue;
        }

        if (fs_name_matches(set->pattern, found->name) ||
            (found->short_name[0] != '\0' && fs_name_matches(set->pattern, found->short_name)))
        {
            return VFS_OK;
        }
    }

    return result;
}

// Opens the destination: an existing directory, an existing file (its
// directory and name), or a new name in an existing directory
static uint8_t open_destination(char * input, struct destination * place)
{
    place->name[0] = '\0';

    uint8_t result = vfs_open(input, &place->volume, &place->directory, place->directory_path, PATH_SIZE);

    if (result == VFS_OK)
    {
        if (!place->directory.node.is_directory)
        {
            copy_text(place->name, place->directory.name, VFS_NAME_SIZE);
            cut_last_name(place->directory_path);
            vfs_parent_node(&place->directory, &place->directory.node);
        }

        return VFS_OK;
    }

    if (result != VFS_ERROR_NOT_FOUND)
    {
        return result;
    }

    return vfs_open_parent(input, &place->volume, &place->directory, place->name, VFS_NAME_SIZE,
                           place->directory_path, PATH_SIZE);
}

// Prints "<count> <what>"
static void print_count(uint32_t count, char * what)
{
    char number[12];

    int_to_ascii((int32_t) count, number);
    print(number, OUTPUT_COLOR);
    print(" ", OUTPUT_COLOR);
    println(what, OUTPUT_COLOR);
}

// Makes room for the name in the destination directory: an existing file
// of it is deleted, after asking unless *all is set ("All" sets it).
// Returns VFS_OK to go on, VFS_END to skip the file, or an error.
static uint8_t clear_target(struct vfs_volume * from, struct vfs_dir_entry * source, const char * name, uint8_t * all)
{
    uint8_t result = vfs_lookup(target.volume, &target.directory.node, name, &existing);

    if (result == VFS_ERROR_NOT_FOUND)
    {
        return VFS_OK;
    }

    if (result != VFS_OK)
    {
        return result;
    }

    if (vfs_same_entry(from, source, target.volume, &existing))
    {
        return VFS_ERROR_SAME_FILE;
    }

    if (existing.node.is_directory || source->node.is_directory)
    {
        return VFS_ERROR_EXISTS;
    }

    if (!*all)
    {
        print("Overwrite ", WARNING_COLOR);
        print(target_shown, INPUT_COLOR);

        char answer = ask(" (Yes/No/All)? ", "YNA");

        if (answer == ANSWER_NO)
        {
            return VFS_END;
        }

        *all = (answer == ANSWER_ALL);
    }

    return vfs_delete_file(target.volume, &existing);
}

// Prints the error with the source's path if it happened there, or else
// with the destination's
static void print_copy_error(struct vfs_volume * from, uint8_t result)
{
    print_file_error((vfs_error_volume() == from && from != target.volume) ? source_shown : target_shown, result);
}

static void delete_files(char * name, char * arguments)
{
    char * path = path_argument(name, arguments);

    if (path == NULL)
    {
        return;
    }

    if (path[0] == '\0')
    {
        print("Usage: ", ERROR_COLOR);
        print(name, ERROR_COLOR);
        println(" <file>", ERROR_COLOR);
        return;
    }

    uint8_t result = open_sources(path, FALSE, &sources);

    if (result == VFS_OK)
    {
        result = vfs_check_writable(sources.volume);
    }

    if (result != VFS_OK)
    {
        print_file_error(path, result);
        return;
    }

    if (sources.whole)
    {
        vfs_format_path(sources.volume, sources.directory_path, source_shown, CALL_PATH_SIZE);
        print("All files in ", WARNING_COLOR);
        print(source_shown, INPUT_COLOR);
        println(" will be deleted!", WARNING_COLOR);

        if (ask("Are you sure (Y/N)? ", "YN") != ANSWER_YES)
        {
            return;
        }
    }

    uint32_t found = 0;

    while ((result = next_source(&sources, &file)) == VFS_OK)
    {
        found++;

        if (!make_paths(sources.volume, sources.directory_path, file.name, source_shown, NULL))
        {
            print_file_error(file.name, VFS_ERROR_PATH_TOO_LONG);
            continue;
        }

        uint8_t deleted = vfs_delete_file(sources.volume, &file);

        if (deleted != VFS_OK)
        {
            print_file_error(source_shown, deleted);

            // A read-only file or one that a program has open is left,
            // the others go on
            if (deleted != VFS_ERROR_ACCESS_DENIED && deleted != VFS_ERROR_IN_USE)
            {
                return;
            }
        }
    }

    if (result != VFS_END)
    {
        print_file_error(path, result);
    }
    else if (found == 0)
    {
        print_file_error(path, VFS_ERROR_NOT_FOUND);
    }
}

void delete_command(char * arguments)
{
    delete_files("DEL", arguments);
}

void delete_command_long(char * arguments)
{
    delete_files("DELETE", arguments);
}

// Opens the sources and the destination of COPY and MOVE; prints an error
// and returns FALSE if it cannot
static uint8_t open_both(char * source, char * destination, uint8_t keep_directory)
{
    uint8_t result = open_sources(source, keep_directory, &sources);

    if (result != VFS_OK)
    {
        print_file_error(source, result);
        return FALSE;
    }

    result = open_destination(destination, &target);

    if (result == VFS_OK)
    {
        result = vfs_check_writable(target.volume);
    }

    if (result != VFS_OK)
    {
        print_file_error(destination, result);
        return FALSE;
    }

    // Many files cannot get one name
    if (target.name[0] != '\0' && !sources.single)
    {
        print("The destination must be a directory: ", ERROR_COLOR);
        println(destination, INPUT_COLOR);
        return FALSE;
    }

    return TRUE;
}

void copy_command(char * arguments)
{
    char * words[2];
    uint32_t given = 0;
    int32_t count = read_words("COPY", arguments, words, 2, "Y", &given);

    if (count < 0)
    {
        return;
    }

    if (count == 0)
    {
        println("Usage: COPY [/Y] <source> [destination]", ERROR_COLOR);
        return;
    }

    // Without a destination, into the current directory
    if (!open_both(words[0], (count == 2) ? words[1] : "", FALSE))
    {
        return;
    }

    uint8_t all = (given & 1) != 0;
    uint32_t copied = 0;
    uint8_t result = VFS_OK;

    while ((result = next_source(&sources, &file)) == VFS_OK)
    {
        const char * name = (target.name[0] != '\0') ? target.name : file.name;

        if (!make_paths(sources.volume, sources.directory_path, file.name, source_shown, NULL) ||
            !make_paths(target.volume, target.directory_path, name, target_shown, NULL))
        {
            print_file_error(file.name, VFS_ERROR_PATH_TOO_LONG);
            break;
        }

        uint8_t copy = clear_target(sources.volume, &file, name, &all);

        if (copy == VFS_END)
        {
            continue;
        }

        if (copy == VFS_OK)
        {
            copy = vfs_copy_file(sources.volume, &file, target.volume, &target.directory.node, name, copy_buffer,
                                 COPY_BUFFER_SIZE);
        }

        if (copy != VFS_OK)
        {
            print_copy_error(sources.volume, copy);

            // A file onto itself is left; the other errors stop
            if (copy != VFS_ERROR_SAME_FILE)
            {
                result = VFS_END;
                break;
            }

            continue;
        }

        copied++;
    }

    if (result != VFS_END)
    {
        print_file_error(words[0], result);
    }

    print_count(copied, "file(s) copied");
}

// Moves the file or directory to the name in the destination directory
static uint8_t move_entry(const char * name, uint8_t * all)
{
    uint8_t result = VFS_OK;

    if (sources.volume == target.volume)
    {
        // On the same drive, a rename. The entry itself, with a name that
        // differs only in case, is not in the way.
        result = vfs_lookup(target.volume, &target.directory.node, name, &existing);

        if (result == VFS_OK && vfs_same_entry(sources.volume, &file, target.volume, &existing))
        {
            result = VFS_ERROR_NOT_FOUND;
        }

        if (result == VFS_OK)
        {
            result = clear_target(sources.volume, &file, name, all);
        }
        else if (result == VFS_ERROR_NOT_FOUND)
        {
            result = VFS_OK;
        }

        if (result != VFS_OK)
        {
            return result;
        }

        make_paths(sources.volume, sources.directory_path, file.name, source_shown, call_source);
        make_paths(target.volume, target.directory_path, name, target_shown, call_target);

        return vfs_rename(call_source, call_target);
    }

    // To another drive: files are copied, then deleted
    if (file.node.is_directory)
    {
        return VFS_ERROR_OTHER_DRIVE;
    }

    result = vfs_check_writable(sources.volume);

    if (result == VFS_OK && (file.attributes & VFS_ATTRIBUTE_READ_ONLY))
    {
        result = VFS_ERROR_ACCESS_DENIED;
    }

    if (result == VFS_OK)
    {
        result = clear_target(sources.volume, &file, name, all);
    }

    if (result == VFS_OK)
    {
        result = vfs_copy_file(sources.volume, &file, target.volume, &target.directory.node, name, copy_buffer,
                               COPY_BUFFER_SIZE);
    }

    if (result == VFS_OK)
    {
        result = vfs_delete_file(sources.volume, &file);
    }

    return result;
}

void move_command(char * arguments)
{
    char * words[2];
    uint32_t given = 0;
    int32_t count = read_words("MOVE", arguments, words, 2, "Y", &given);

    if (count < 0)
    {
        return;
    }

    if (count != 2)
    {
        println("Usage: MOVE [/Y] <source> <destination>", ERROR_COLOR);
        return;
    }

    if (!open_both(words[0], words[1], TRUE))
    {
        return;
    }

    uint8_t all = (given & 1) != 0;
    uint32_t files = 0;
    uint32_t directories = 0;
    uint8_t result = VFS_OK;

    while ((result = next_source(&sources, &file)) == VFS_OK)
    {
        const char * name = (target.name[0] != '\0') ? target.name : file.name;

        if (!make_paths(sources.volume, sources.directory_path, file.name, source_shown, NULL) ||
            !make_paths(target.volume, target.directory_path, name, target_shown, NULL))
        {
            print_file_error(file.name, VFS_ERROR_PATH_TOO_LONG);
            break;
        }

        uint8_t moved = move_entry(name, &all);

        if (moved == VFS_END)
        {
            continue;
        }

        if (moved == VFS_ERROR_OTHER_DRIVE)
        {
            print("A directory can be moved only on its drive: ", ERROR_COLOR);
            println(source_shown, INPUT_COLOR);
            result = VFS_END;
            break;
        }

        if (moved != VFS_OK)
        {
            print_copy_error(sources.volume, moved);
            result = VFS_END;
            break;
        }

        if (file.node.is_directory)
        {
            directories++;
        }
        else
        {
            files++;
        }
    }

    if (result != VFS_END)
    {
        print_file_error(words[0], result);
    }

    if (directories > 0)
    {
        print_count(directories, (directories == 1) ? "directory moved" : "directories moved");
    }
    else
    {
        print_count(files, "file(s) moved");
    }
}

void new_file_command(char * arguments)
{
    static char name[VFS_NAME_SIZE];
    struct vfs_volume * volume = NULL;
    char * path = arguments;
    char * text = NULL;

    while (*path == ' ')
    {
        path++;
    }

    // The file: a text in double quotes, or a word; then the text
    if (*path == '"')
    {
        path++;
        text = path;

        while (*text != '\0' && *text != '"')
        {
            text++;
        }

        if (*text != '"')
        {
            println("The closing \" is missing.", ERROR_COLOR);
            return;
        }

        *text++ = '\0';

        if (*text != ' ' && *text != '\0')
        {
            command_argument_error("NEWFILE", text);
            return;
        }
    }
    else
    {
        text = path;

        while (*text != '\0' && *text != ' ')
        {
            text++;
        }

        if (*text == ' ')
        {
            *text++ = '\0';
        }
    }

    while (*text == ' ')
    {
        text++;
    }

    if (path[0] == '\0')
    {
        println("Usage: NEWFILE <file> [text]", ERROR_COLOR);
        return;
    }

    uint8_t result = vfs_open_parent(path, &volume, &existing, name, VFS_NAME_SIZE, NULL, 0);

    // The root directory is there
    if (result == VFS_OK && name[0] == '\0')
    {
        result = VFS_ERROR_EXISTS;
    }

    if (result == VFS_OK)
    {
        struct vfs_node directory = existing.node;

        result = vfs_create_file(volume, &directory, name, &file);
    }

    if (result == VFS_OK && text[0] != '\0')
    {
        // The text and a DOS line ending; the input line is shorter than the buffer
        uint32_t length = text_length(text);

        if (length + 2 > COPY_BUFFER_SIZE)
        {
            length = COPY_BUFFER_SIZE - 2;
        }

        for (uint32_t i = 0; i < length; i++)
        {
            copy_buffer[i] = (uint8_t) text[i];
        }

        copy_buffer[length] = '\r';
        copy_buffer[length + 1] = '\n';
        result = vfs_write_file(volume, &file, copy_buffer, length + 2);

        if (result != VFS_OK)
        {
            vfs_delete_file(volume, &file);
        }
    }

    if (result != VFS_OK)
    {
        print_file_error(path, result);
    }
}
