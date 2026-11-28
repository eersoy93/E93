/* DESCRIPTION: E93 C Library Unit Tests
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stdint.h>
#include <stdio.h>

#include "../src/fs/path.h"
#include "../src/libc/shell_history.h"
#include "../src/libc/memory.h"
#include "../src/libc/string.h"
#include "../src/libc/utf8.h"

// Compiling this header checks its on-disk structure sizes (_Static_assert)
#include "../src/fs/iso9660.h"

// kmalloc() starts the heap at this linker symbol in the kernel
uint8_t kernel_end[1];

static int failures = 0;
static int checks = 0;

#define CHECK(condition) \
    do \
    { \
        checks++; \
        if (!(condition)) \
        { \
            failures++; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        } \
    } while (0)

static int same(const char * a, const char * b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return *a == *b;
}

static void test_int_to_ascii(void)
{
    char buffer[16];

    int_to_ascii(0, buffer);
    CHECK(same(buffer, "0"));

    int_to_ascii(12345, buffer);
    CHECK(same(buffer, "12345"));

    int_to_ascii(-42, buffer);
    CHECK(same(buffer, "-42"));

    int_to_ascii(INT32_MIN, buffer);
    CHECK(same(buffer, "-2147483648"));
}

static void test_hex_to_ascii(void)
{
    char buffer[16] = "";
    hex_to_ascii(0, buffer);
    CHECK(same(buffer, "0x0"));

    char buffer_2[16] = "";
    hex_to_ascii(0x1F0, buffer_2);
    CHECK(same(buffer_2, "0x1F0"));

    char buffer_3[16] = "";
    hex_to_ascii(0xFFFFFFFF, buffer_3);
    CHECK(same(buffer_3, "0xFFFFFFFF"));

    // Writes from the start of the buffer instead of appending
    char buffer_4[16] = "old";
    hex_to_ascii(0xA0, buffer_4);
    CHECK(same(buffer_4, "0xA0"));
}

static void test_reverse(void)
{
    char empty[4] = "";
    reverse(empty);
    CHECK(same(empty, ""));

    char text[8] = "abc";
    reverse(text);
    CHECK(same(text, "cba"));

    char even[8] = "abcd";
    reverse(even);
    CHECK(same(even, "dcba"));
}

static void test_append_and_backspace(void)
{
    char buffer[8] = "";

    backspace(buffer);  // Must not write before the buffer
    CHECK(same(buffer, ""));

    append(buffer, 'h');
    append(buffer, 'i');
    CHECK(same(buffer, "hi"));
    CHECK(strlen(buffer) == 2);

    backspace(buffer);
    CHECK(same(buffer, "h"));
}

static void test_strcat(void)
{
    char buffer[16] = "PCI: ";
    strcat(buffer, "6");
    CHECK(same(buffer, "PCI: 6"));
}

static void test_strcmp(void)
{
    CHECK(strcmp("HELP", "HELP") == 0);
    CHECK(strcmp("A", "B") < 0);
    CHECK(strcmp("B", "A") > 0);
    CHECK(strcmp("", "A") < 0);
    CHECK(strcmp("\x80", "A") > 0);  // Compared as unsigned characters
}

static void test_strstr(void)
{
    char cmdline[] = "/boot/E93.elf win_mode=1";
    char needle[] = "win_mode=";
    char missing[] = "debug";
    char empty[] = "";

    CHECK(strstr(cmdline, needle) == cmdline + 14);
    CHECK(strstr(cmdline, missing) == NULL);
    CHECK(strstr(cmdline, empty) == cmdline);
    CHECK(strstr(empty, empty) == empty);
    CHECK(strstr(cmdline, "elf") == cmdline + 10);
}

static void test_atoi(void)
{
    CHECK(atoi("0") == 0);
    CHECK(atoi("  42") == 42);
    CHECK(atoi("-17") == -17);
    CHECK(atoi("+8x") == 8);
}

static void test_str_to_upper(void)
{
    char buffer[16] = "help me 2!";
    str_to_upper(buffer);
    CHECK(same(buffer, "HELP ME 2!"));
}

static void test_memory_copy(void)
{
    uint8_t source[4] = {1, 2, 3, 4};
    uint8_t destination[4] = {0};

    memory_copy(source, destination, 4);
    CHECK(destination[0] == 1 && destination[3] == 4);
}

static void test_kmalloc(void)
{
    uint32_t physical_address = 0;

    // Already aligned addresses stay where they are
    free_memory_address = 0x200000;
    CHECK(kmalloc(16, 1, &physical_address) == 0x200000);
    CHECK(physical_address == 0x200000);

    // Unaligned addresses move to the next page
    CHECK(free_memory_address == 0x200010);
    CHECK(kmalloc(16, 1, NULL) == 0x201000);

    // Unaligned allocations follow each other
    CHECK(kmalloc(8, 0, NULL) == 0x201010);
    CHECK(free_memory_address == 0x201018);
}

static int resolves_to(const char * current, const char * path, const char * expected)
{
    char result[PATH_SIZE];

    return path_resolve(current, path, result, sizeof(result)) == PATH_OK && same(result, expected);
}

static void test_path_resolve(void)
{
    // Absolute paths ignore the current directory
    CHECK(resolves_to("/BOOT", "/", "/"));
    CHECK(resolves_to("/BOOT", "/ETC", "/ETC"));
    CHECK(resolves_to("/", "//BOOT//GRUB/", "/BOOT/GRUB"));

    // Relative paths start from the current directory
    CHECK(resolves_to("/", "", "/"));
    CHECK(resolves_to("/BOOT", "", "/BOOT"));
    CHECK(resolves_to("/", "BOOT", "/BOOT"));
    CHECK(resolves_to("/BOOT", "GRUB/MENU.LST", "/BOOT/GRUB/MENU.LST"));

    // "." and ".."
    CHECK(resolves_to("/BOOT/GRUB", ".", "/BOOT/GRUB"));
    CHECK(resolves_to("/BOOT/GRUB", "..", "/BOOT"));
    CHECK(resolves_to("/BOOT/GRUB", "../..", "/"));
    CHECK(resolves_to("/BOOT", "../../../ETC", "/ETC"));
    CHECK(resolves_to("/", "..", "/"));
    CHECK(resolves_to("/BOOT", "./GRUB/../TEST.TXT", "/BOOT/TEST.TXT"));
    CHECK(resolves_to("/", "...", "/..."));
    CHECK(resolves_to("/", ".A/..B", "/.A/..B"));

    // The result must fit in the buffer with its NUL
    char small[6];
    CHECK(path_resolve("/", "BOOT", small, sizeof(small)) == PATH_OK && same(small, "/BOOT"));
    CHECK(path_resolve("/", "BOOTS", small, sizeof(small)) == PATH_ERROR_TOO_LONG);
    CHECK(path_resolve("/A", "BCD", small, sizeof(small)) == PATH_ERROR_TOO_LONG);
    CHECK(path_resolve("/A", "BC", small, sizeof(small)) == PATH_OK && same(small, "/A/BC"));
    CHECK(path_resolve("/", "", small, 1) == PATH_ERROR_TOO_LONG);
}

// Decodes the bytes and returns how many characters were written
static int decode(const char * bytes, uint32_t * characters, int limit)
{
    struct utf8_decoder decoder = {0, 0, 0};
    int count = 0;

    for (int i = 0; bytes[i] != '\0'; i++)
    {
        uint32_t output[2];
        uint8_t written = utf8_decode_byte(&decoder, (uint8_t) bytes[i], output);

        for (uint8_t j = 0; j < written && count < limit; j++)
        {
            characters[count++] = output[j];
        }
    }

    return count;
}

static void test_utf8_decode(void)
{
    uint32_t c[8];

    CHECK(decode("Az", c, 8) == 2 && c[0] == 'A' && c[1] == 'z');
    // "ş", "€" and U+1FB00 in 2, 3 and 4 bytes
    CHECK(decode("\xC5\x9F", c, 8) == 1 && c[0] == 0x015F);
    CHECK(decode("\xE2\x82\xAC", c, 8) == 1 && c[0] == 0x20AC);
    CHECK(decode("\xF0\x9F\xAC\x80", c, 8) == 1 && c[0] == 0x1FB00);
    CHECK(decode("a\xC3\xA7" "b", c, 8) == 3 && c[0] == 'a' && c[1] == 0xE7 && c[2] == 'b');

    // A character cut by an ASCII byte or by a new first byte
    CHECK(decode("\xE2\x82" "a", c, 8) == 2 && c[0] == UTF8_REPLACEMENT_CHARACTER && c[1] == 'a');
    CHECK(decode("\xC5\xC5\x9F", c, 8) == 2 && c[0] == UTF8_REPLACEMENT_CHARACTER && c[1] == 0x015F);

    // Bytes that are never valid, continuation bytes alone, too long
    // encodings, surrogates and values above U+10FFFF
    CHECK(decode("\xC0\xFF\x80", c, 8) == 3 && c[0] == UTF8_REPLACEMENT_CHARACTER
          && c[1] == UTF8_REPLACEMENT_CHARACTER && c[2] == UTF8_REPLACEMENT_CHARACTER);
    CHECK(decode("\xE0\x81\x81", c, 8) == 1 && c[0] == UTF8_REPLACEMENT_CHARACTER);
    CHECK(decode("\xED\xA0\x80", c, 8) == 1 && c[0] == UTF8_REPLACEMENT_CHARACTER);
    CHECK(decode("\xF4\x90\x80\x80", c, 8) == 1 && c[0] == UTF8_REPLACEMENT_CHARACTER);
    CHECK(decode("\xF4\x8F\xBF\xBF", c, 8) == 1 && c[0] == 0x10FFFF);

    // The decoder keeps an unfinished character between calls
    struct utf8_decoder decoder;
    uint32_t output[2];

    utf8_decoder_reset(&decoder);
    CHECK(utf8_decode_byte(&decoder, 0xC4, output) == 0);
    CHECK(utf8_decode_byte(&decoder, 0x9F, output) == 1 && output[0] == 0x011F);
}

static void test_shell_history(void)
{
    char line[SHELL_HISTORY_LINE_SIZE];

    // Nothing to browse in an empty history
    CHECK(shell_history_count() == 0);
    CHECK(shell_history_previous("typed") == NULL);
    CHECK(shell_history_next() == NULL);

    // Empty lines and repeats of the newest line are not added
    shell_history_add("");
    shell_history_add("pwd");
    shell_history_add("pwd");
    shell_history_add("dir /boot");
    CHECK(shell_history_count() == 2);

    // Up goes back to the oldest line and stops there; Down goes forward to
    // the line that was being typed
    CHECK(same(shell_history_previous("cd"), "dir /boot"));
    CHECK(same(shell_history_previous("dir /boot"), "pwd"));
    CHECK(shell_history_previous("pwd") == NULL);
    CHECK(same(shell_history_next(), "dir /boot"));
    CHECK(same(shell_history_next(), "cd"));
    CHECK(shell_history_next() == NULL);

    // A line that is the same as an older one, but not the newest, is added
    shell_history_add("pwd");
    CHECK(shell_history_count() == 3);
    CHECK(same(shell_history_previous(""), "pwd"));
    CHECK(same(shell_history_previous(""), "dir /boot"));

    // Adding a line stops browsing
    shell_history_add("cls");
    CHECK(same(shell_history_previous(""), "cls"));
    shell_history_reset();
    CHECK(same(shell_history_previous(""), "cls"));
    shell_history_reset();

    // When the history is full, the oldest lines are forgotten
    for (int i = 0; i < SHELL_HISTORY_SIZE + 3; i++)
    {
        line[0] = 'a' + i;
        line[1] = '\0';
        shell_history_add(line);
    }
    CHECK(shell_history_count() == SHELL_HISTORY_SIZE);
    for (int i = SHELL_HISTORY_SIZE + 2; i >= 3; i--)
    {
        char * older = shell_history_previous("");
        CHECK(older != NULL && older[0] == 'a' + i && older[1] == '\0');
    }
    CHECK(shell_history_previous("") == NULL);
    shell_history_reset();

    // The longest line that the input buffer holds is kept whole
    for (int i = 0; i < SHELL_HISTORY_LINE_SIZE - 1; i++)
    {
        line[i] = 'x';
    }
    line[SHELL_HISTORY_LINE_SIZE - 1] = '\0';
    shell_history_add(line);
    CHECK(same(shell_history_previous(""), line));
    shell_history_reset();
}

int main(void)
{
    test_int_to_ascii();
    test_shell_history();
    test_hex_to_ascii();
    test_reverse();
    test_append_and_backspace();
    test_strcat();
    test_strcmp();
    test_strstr();
    test_atoi();
    test_str_to_upper();
    test_memory_copy();
    test_kmalloc();
    test_path_resolve();
    test_utf8_decode();

    printf("%d checks, %d failures\n", checks, failures);

    return failures == 0 ? 0 : 1;
}
