/* DESCRIPTION: E93 File Calls Test Application Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// Tries the file calls of the kernel in the current directory: it makes,
// writes, reads, lists, renames and deletes FTEST.TXT and the directory
// FTESTDIR, and prints a PASS line for each part, or a FAIL line and ends
// with exit code 1. On a read-only drive (a CD) it checks that writing is
// refused and reads \APPS\E93FILES.ELF instead.
//
//     C:
//     RUN \APPS\E93FILES

#include "../../user/e93.h"

#define TEST_FILE    "FTEST.TXT"
#define TEST_DIR     "FTESTDIR"
#define MOVED_FILE   "FTESTDIR\\FTEST2.TXT"
#define TEST_SIZE    10000
#define WRITE_PART   1000

static uint8_t data[TEST_SIZE];
static uint8_t back[TEST_SIZE];
static struct e93_dir_entry entry;

static uint8_t pattern(uint32_t index)
{
    return (uint8_t) (index * 7 + (index >> 8));
}

static void print_hex(uint32_t value)
{
    char text[11] = "0x";

    for (int i = 0; i < 8; i++)
    {
        uint32_t digit = (value >> (28 - 4 * i)) & 0xF;

        text[2 + i] = (char) ((digit < 10) ? '0' + digit : 'A' + digit - 10);
    }

    text[10] = '\0';
    e93_print(text, ERROR_COLOR);
}

// Ends the program after a step that did not give what it should
static void check(int good, const char * step, uint32_t result)
{
    if (!good)
    {
        e93_print("FAIL ", ERROR_COLOR);
        e93_print(step, ERROR_COLOR);
        e93_print(" ", ERROR_COLOR);
        print_hex(result);
        e93_print("\n", ERROR_COLOR);
        e93_exit(1);
    }
}

static void pass(const char * part)
{
    e93_print("PASS ", OUTPUT_COLOR);
    e93_print(part, OUTPUT_COLOR);
    e93_print("\n", OUTPUT_COLOR);
}

static int same_name(const char * name, const char * wanted)
{
    for (uint32_t i = 0;; i++)
    {
        char a = name[i];
        char b = wanted[i];

        a = (a >= 'a' && a <= 'z') ? (char) (a - 'a' + 'A') : a;

        if (a != b)
        {
            return 0;
        }

        if (a == '\0')
        {
            return 1;
        }
    }
}

static int same_bytes(const uint8_t * a, const uint8_t * b, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (a[i] != b[i])
        {
            return 0;
        }
    }

    return 1;
}

// What every drive gets: wrong handles, flags and addresses
static void check_errors(void)
{
    uint32_t result = e93_read(99, back, 1);

    check(result == E93_FILE_ERROR_BAD_HANDLE, "bad handle", result);
    result = e93_close(0);
    check(result == E93_FILE_ERROR_BAD_HANDLE, "close 0", result);
    result = e93_open("NOFILE.XYZ", E93_OPEN_READ);
    check(result == E93_FILE_ERROR_NOT_FOUND, "missing file", result);
    result = e93_open("NODIR\\NOFILE.XYZ", E93_OPEN_READ);
    check(result == E93_FILE_ERROR_NOT_FOUND, "missing directory", result);
    result = e93_open("\\", E93_OPEN_WRITE);
    check(result == E93_FILE_ERROR_IS_DIRECTORY || result == E93_FILE_ERROR_READ_ONLY, "write root", result);
    result = e93_open(TEST_FILE, 0);
    check(result == E93_FILE_ERROR_WRONG_MODE, "no flags", result);
    result = e93_open(TEST_FILE, 0x100);
    check(result == E93_FILE_ERROR_WRONG_MODE, "unknown flag", result);
    // Addresses outside the program's memory
    result = e93_open((const char *) 0x10000000, E93_OPEN_READ);
    check(result == E93_SYS_ERROR, "bad path", result);
    result = e93_stat(".", (struct e93_dir_entry *) 0x10000000);
    check(result == E93_SYS_ERROR, "bad entry", result);
    pass("errors");
}

// A CD: nothing is written, and a file is read
static void check_read_only(void)
{
    uint32_t result = e93_delete(TEST_FILE);

    check(result == E93_FILE_ERROR_READ_ONLY || result == E93_FILE_ERROR_NOT_FOUND, "delete", result);
    result = e93_mkdir(TEST_DIR);
    check(result == E93_FILE_ERROR_READ_ONLY, "mkdir", result);
    pass("read-only");

    uint32_t file = e93_open("\\APPS\\E93FILES.ELF", E93_OPEN_READ);

    check(!e93_is_error(file), "open", file);
    result = e93_read(file, back, 4);
    check(result == 4 && back[0] == 0x7F && back[1] == 'E' && back[2] == 'L' && back[3] == 'F', "read", result);
    result = e93_open("\\APPS\\E93FILES.ELF", E93_OPEN_WRITE);
    check(result == E93_FILE_ERROR_READ_ONLY, "write", result);
    e93_close(file);
    pass("read");
}

static void check_write(void)
{
    // Left by a test that failed
    e93_delete(MOVED_FILE);
    e93_rmdir(TEST_DIR);

    uint32_t file = e93_open(TEST_FILE, E93_OPEN_CREATE | E93_OPEN_TRUNCATE);

    check(!e93_is_error(file), "create", file);

    for (uint32_t i = 0; i < TEST_SIZE; i++)
    {
        data[i] = pattern(i);
    }

    // In parts, across sectors and clusters
    for (uint32_t done = 0; done < TEST_SIZE; done += WRITE_PART)
    {
        uint32_t result = e93_file_write(file, data + done, WRITE_PART);

        check(result == WRITE_PART, "write", result);
    }

    uint32_t result = e93_read(file, back, 1);

    check(result == E93_FILE_ERROR_WRONG_MODE, "read a write handle", result);
    result = e93_seek(file, 0, E93_SEEK_END);
    check(result == TEST_SIZE, "size", result);
    pass("write");

    // One writer: the file cannot be opened again, deleted or renamed
    result = e93_open(TEST_FILE, E93_OPEN_READ);
    check(result == E93_FILE_ERROR_BUSY, "read while written", result);
    result = e93_open(TEST_FILE, E93_OPEN_WRITE);
    check(result == E93_FILE_ERROR_BUSY, "write while written", result);
    result = e93_delete(TEST_FILE);
    check(result == E93_FILE_ERROR_IN_USE, "delete while open", result);
    result = e93_rename(TEST_FILE, "FTEST3.TXT");
    check(result == E93_FILE_ERROR_IN_USE, "rename while open", result);
    result = e93_open(TEST_FILE, E93_OPEN_TRUNCATE);
    check(result == E93_FILE_ERROR_BUSY, "truncate while open", result);
    result = e93_close(file);
    check(result == 0, "close", result);
    result = e93_close(file);
    check(result == E93_FILE_ERROR_BAD_HANDLE, "close again", result);
    pass("share");
}

static void check_read(void)
{
    // Many readers
    uint32_t file = e93_open(TEST_FILE, E93_OPEN_READ);
    uint32_t other = e93_open(TEST_FILE, E93_OPEN_READ);

    check(!e93_is_error(file), "open", file);
    check(!e93_is_error(other), "open again", other);

    uint32_t result = e93_open(TEST_FILE, E93_OPEN_WRITE);

    check(result == E93_FILE_ERROR_BUSY, "write while read", result);
    result = e93_file_write(file, data, 1);
    check(result == E93_FILE_ERROR_WRONG_MODE, "write a read handle", result);
    result = e93_read(file, back, TEST_SIZE + 100);
    check(result == TEST_SIZE && same_bytes(back, data, TEST_SIZE), "read", result);
    result = e93_read(file, back, 10);
    check(result == 0, "read at the end", result);
    result = e93_read(file, (void *) 0x10000000, 10);
    check(result == E93_SYS_ERROR, "bad buffer", result);
    pass("read");

    result = e93_seek(file, 5000, E93_SEEK_SET);
    check(result == 5000, "seek set", result);
    result = e93_read(file, back, 10);
    check(result == 10 && same_bytes(back, data + 5000, 10), "read after seek", result);
    result = e93_seek(file, -4100, E93_SEEK_CUR);
    check(result == 910, "seek back", result);
    result = e93_read(file, back, 3000);
    check(result == 3000 && same_bytes(back, data + 910, 3000), "read after seek back", result);
    result = e93_seek(file, -10, E93_SEEK_END);
    check(result == TEST_SIZE - 10, "seek end", result);
    result = e93_seek(file, 100, E93_SEEK_END);
    check(result == TEST_SIZE, "seek after the end", result);
    result = e93_seek(file, -1, E93_SEEK_SET);
    check(result == E93_FILE_ERROR_BAD_POSITION, "seek before the start", result);
    result = e93_seek(file, 0, 7);
    check(result == E93_FILE_ERROR_BAD_POSITION, "seek from nowhere", result);
    result = e93_read(other, back, 100);
    check(result == 100 && same_bytes(back, data, 100), "read the other", result);
    e93_close(other);
    e93_close(file);
    pass("seek");
}

static void check_append(void)
{
    uint32_t file = e93_open(TEST_FILE, E93_OPEN_WRITE | E93_OPEN_READ);

    check(!e93_is_error(file), "open", file);

    uint32_t result = e93_file_write(file, "END", 3);

    check(result == 3, "append", result);
    result = e93_seek(file, -3, E93_SEEK_END);
    check(result == TEST_SIZE, "seek", result);
    result = e93_read(file, back, 10);
    check(result == 3 && same_bytes(back, (const uint8_t *) "END", 3), "read", result);
    e93_close(file);

    result = e93_open(TEST_FILE, E93_OPEN_NEW);
    check(result == E93_FILE_ERROR_EXISTS, "new", result);
    pass("append");

    result = e93_stat(TEST_FILE, &entry);
    check(result == 0 && entry.size_low == TEST_SIZE + 3 && entry.size_high == 0 && !entry.is_directory &&
          same_name(entry.name, TEST_FILE), "stat", result);
    result = e93_stat("\\", &entry);
    check(result == 0 && entry.is_directory && entry.name[0] == '\0', "stat root", result);
    result = e93_stat("NOFILE.XYZ", &entry);
    check(result == E93_FILE_ERROR_NOT_FOUND, "stat missing", result);
    pass("stat");
}

static void check_directory(void)
{
    uint32_t result = e93_mkdir(TEST_DIR);

    check(result == 0, "mkdir", result);
    result = e93_mkdir(TEST_DIR);
    check(result == E93_FILE_ERROR_EXISTS, "mkdir again", result);
    result = e93_rename(TEST_FILE, MOVED_FILE);
    check(result == 0, "rename", result);
    result = e93_open(TEST_DIR, E93_OPEN_WRITE);
    check(result == E93_FILE_ERROR_IS_DIRECTORY, "write a directory", result);

    uint32_t directory = e93_open(TEST_DIR, E93_OPEN_READ);

    check(!e93_is_error(directory), "open", directory);
    result = e93_read(directory, back, 1);
    check(result == E93_FILE_ERROR_IS_DIRECTORY, "read a directory", result);

    uint32_t count = 0;
    uint32_t found = 0;

    while ((result = e93_read_dir(directory, &entry)) == 1)
    {
        count++;
        found += same_name(entry.name, "FTEST2.TXT") && entry.size_low == TEST_SIZE + 3 && !entry.is_directory;
    }

    check(result == 0 && count == 1 && found == 1, "list", result);
    result = e93_rmdir(TEST_DIR);
    check(result == E93_FILE_ERROR_NOT_EMPTY || result == E93_FILE_ERROR_IN_USE, "rmdir open", result);
    e93_close(directory);

    uint32_t file = e93_open(MOVED_FILE, E93_OPEN_READ);

    result = e93_read_dir(file, &entry);
    check(result == E93_FILE_ERROR_NOT_DIRECTORY, "list a file", result);
    result = e93_read(file, back, TEST_SIZE);
    check(result == TEST_SIZE && same_bytes(back, data, TEST_SIZE), "read moved", result);
    result = e93_read(file, back, 10);
    check(result == 3 && same_bytes(back, (const uint8_t *) "END", 3), "read moved end", result);
    e93_close(file);
    result = e93_stat(TEST_FILE, &entry);
    check(result == E93_FILE_ERROR_NOT_FOUND, "old name", result);
    result = e93_rmdir(TEST_DIR);
    check(result == E93_FILE_ERROR_NOT_EMPTY, "rmdir full", result);
    pass("directory");

    // TRUNCATE empties it
    file = e93_open(MOVED_FILE, E93_OPEN_TRUNCATE);
    check(!e93_is_error(file), "truncate", file);
    e93_close(file);
    result = e93_stat(MOVED_FILE, &entry);
    check(result == 0 && entry.size_low == 0, "empty", result);
    pass("truncate");

    // Eight handles at most
    uint32_t handles[E93_FILE_HANDLES_PER_PROCESS];

    for (uint32_t i = 0; i < E93_FILE_HANDLES_PER_PROCESS; i++)
    {
        handles[i] = e93_open(MOVED_FILE, E93_OPEN_READ);
        check(!e93_is_error(handles[i]), "open many", handles[i]);
    }

    result = e93_open(MOVED_FILE, E93_OPEN_READ);
    check(result == E93_FILE_ERROR_TOO_MANY_OPEN, "too many", result);

    for (uint32_t i = 0; i < E93_FILE_HANDLES_PER_PROCESS; i++)
    {
        e93_close(handles[i]);
    }

    pass("handles");

    result = e93_delete(MOVED_FILE);
    check(result == 0, "delete", result);
    result = e93_delete(MOVED_FILE);
    check(result == E93_FILE_ERROR_NOT_FOUND, "delete again", result);
    result = e93_delete(TEST_DIR);
    check(result == E93_FILE_ERROR_IS_DIRECTORY, "delete a directory", result);
    result = e93_rmdir(TEST_DIR);
    check(result == 0, "rmdir", result);
    pass("delete");
}

int main(void)
{
    // Writing is refused at once on a read-only drive
    uint32_t file = e93_open(TEST_FILE, E93_OPEN_CREATE);

    if (file == E93_FILE_ERROR_READ_ONLY)
    {
        check_read_only();
    }
    else
    {
        check(!e93_is_error(file), "open", file);
        e93_close(file);
        check_write();
        check_read();
        check_append();
        check_directory();
    }

    check_errors();
    e93_print("All file tests passed.\n", OUTPUT_COLOR);
    return 0;
}
