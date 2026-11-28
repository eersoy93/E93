/* DESCRIPTION: E93 C Library Unit Tests
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stdint.h>
#include <stdio.h>

#include "../src/fs/path.h"
#include "../src/libc/memory.h"
#include "../src/libc/string.h"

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

int main(void)
{
    test_int_to_ascii();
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

    printf("%d checks, %d failures\n", checks, failures);

    return failures == 0 ? 0 : 1;
}
