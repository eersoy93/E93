/* DESCRIPTION: E93 ISO 9660 File System and PCI ID Database Unit Tests
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// Runs the kernel's ISO 9660 and pci.ids code on the host. The CD-ROM
// driver is replaced by functions that read sectors from the E93 ISO image.
//
// Usage: test_iso9660 path/to/E93.iso path/to/pci.ids

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../src/drivers/cdrom.h"
#include "../src/fs/iso9660.h"
#include "../src/libc/pci_ids.h"

// kmalloc() in memory.c refers to this linker symbol of the kernel
uint8_t kernel_end[1];

// The fake CD-ROM is in IDE device slot 2, so that the mount code has to
// skip the empty slots before it
#define TEST_DRIVE 2

static FILE * iso_image = NULL;
static uint32_t sector_reads = 0;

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

uint8_t cdrom_is_present(uint8_t drive)
{
    return drive == TEST_DRIVE;
}

uint8_t cdrom_read_sectors(uint8_t drive, uint32_t lba, uint8_t count, void * buffer)
{
    if (drive != TEST_DRIVE || count == 0)
    {
        return 1;
    }

    sector_reads++;

    size_t size = (size_t) count * CDROM_SECTOR_SIZE;

    if (fseek(iso_image, (long) lba * CDROM_SECTOR_SIZE, SEEK_SET) != 0 ||
        fread(buffer, 1, size, iso_image) != size)
    {
        return 1;
    }

    return 0;
}

static unsigned char * load_file(const char * path, size_t * size)
{
    FILE * file = fopen(path, "rb");

    if (file == NULL)
    {
        return NULL;
    }

    fseek(file, 0, SEEK_END);
    *size = (size_t) ftell(file);
    fseek(file, 0, SEEK_SET);

    unsigned char * data = malloc(*size);

    if (data != NULL && fread(data, 1, *size, file) != *size)
    {
        free(data);
        data = NULL;
    }

    fclose(file);

    return data;
}

static void test_not_mounted(void)
{
    iso9660_file_t file;

    CHECK(!iso9660_is_mounted());
    CHECK(iso9660_open("/BOOT", &file) == ISO9660_ERROR_NOT_MOUNTED);
}

static void test_mount(void)
{
    CHECK(iso9660_mount() == ISO9660_OK);
    CHECK(iso9660_is_mounted());
    CHECK(iso9660_get_drive() == TEST_DRIVE);
}

static void test_open(void)
{
    iso9660_file_t file;

    CHECK(iso9660_open("/", &file) == ISO9660_OK);
    CHECK(file.flags & ISO9660_FILE_FLAG_DIRECTORY);

    CHECK(iso9660_open("/BOOT", &file) == ISO9660_OK);
    CHECK(file.flags & ISO9660_FILE_FLAG_DIRECTORY);

    // Case, repeated slashes, "." and ".." do not matter
    CHECK(iso9660_open("boot//e93.elf", &file) == ISO9660_OK);
    CHECK(!(file.flags & ISO9660_FILE_FLAG_DIRECTORY));
    CHECK(file.size > 0);

    CHECK(iso9660_open("/BOOT/./GRUB/../TEST.TXT", &file) == ISO9660_OK);

    CHECK(iso9660_open("/BOOT/MISSING.TXT", &file) == ISO9660_ERROR_NOT_FOUND);
    CHECK(iso9660_open("/MISSING/TEST.TXT", &file) == ISO9660_ERROR_NOT_FOUND);
    CHECK(iso9660_open("/BOOT/TEST.TXT/X", &file) == ISO9660_ERROR_NOT_DIRECTORY);
    CHECK(iso9660_open("/BOOT/TEST.TX", &file) == ISO9660_ERROR_NOT_FOUND);
}

static void test_read_small_file(void)
{
    const char expected[] = "Hello from the E93 CD-ROM!\n";
    char buffer[64];
    uint32_t bytes_read = 0;
    iso9660_file_t file;

    CHECK(iso9660_open("/boot/test.txt", &file) == ISO9660_OK);
    CHECK(file.size == sizeof(expected) - 1);

    // Asking for more than the file holds stops at the end of the file
    CHECK(iso9660_read(&file, 0, buffer, sizeof(buffer), &bytes_read) == ISO9660_OK);
    CHECK(bytes_read == sizeof(expected) - 1);
    CHECK(memcmp(buffer, expected, sizeof(expected) - 1) == 0);

    CHECK(iso9660_read(&file, 6, buffer, 4, &bytes_read) == ISO9660_OK);
    CHECK(bytes_read == 4);
    CHECK(memcmp(buffer, "from", 4) == 0);

    CHECK(iso9660_read(&file, file.size, buffer, 1, &bytes_read) == ISO9660_OK);
    CHECK(bytes_read == 0);
}

static void test_read_large_file(const unsigned char * pci_ids, size_t pci_ids_size)
{
    static unsigned char buffer[3 * CDROM_SECTOR_SIZE];
    uint32_t bytes_read = 0;
    iso9660_file_t file;

    CHECK(iso9660_open(PCI_IDS_PATH, &file) == ISO9660_OK);
    CHECK(file.size == pci_ids_size);

    // A read that crosses sector and read-ahead cache boundaries
    uint32_t offset = 15 * CDROM_SECTOR_SIZE + 100;
    CHECK(iso9660_read(&file, offset, buffer, sizeof(buffer), &bytes_read) == ISO9660_OK);
    CHECK(bytes_read == sizeof(buffer));
    CHECK(memcmp(buffer, pci_ids + offset, sizeof(buffer)) == 0);

    // The last bytes of the file
    offset = (uint32_t) pci_ids_size - 10;
    CHECK(iso9660_read(&file, offset, buffer, sizeof(buffer), &bytes_read) == ISO9660_OK);
    CHECK(bytes_read == 10);
    CHECK(memcmp(buffer, pci_ids + offset, 10) == 0);

    // The whole file, chunk by chunk, compared with the source file
    uint32_t total = 0;
    int same = 1;
    sector_reads = 0;

    while (iso9660_read(&file, total, buffer, CDROM_SECTOR_SIZE, &bytes_read) == ISO9660_OK && bytes_read > 0)
    {
        same = same && memcmp(buffer, pci_ids + total, bytes_read) == 0;
        total += bytes_read;
    }

    CHECK(total == pci_ids_size);
    CHECK(same);

    // The read-ahead cache reads several sectors with one command
    CHECK(sector_reads <= (pci_ids_size / CDROM_SECTOR_SIZE) / 4 + 2);
}

// Lists a directory and returns how many entries it has. Sets *found when
// one of them is called name (without case) and is a directory if is_dir
// is set or a non-empty file otherwise.
static int list_directory(const char * path, const char * name, int is_dir, int * found)
{
    iso9660_file_t directory;
    iso9660_dir_entry_t entry;
    uint32_t position = 0;
    int entries = 0;
    uint8_t result = 0;

    *found = 0;
    CHECK(iso9660_open(path, &directory) == ISO9660_OK);

    while ((result = iso9660_read_directory(&directory, &position, &entry)) == ISO9660_OK)
    {
        entries++;

        // The names are stored as xorriso wrote them, so compare without case
        if (strcasecmp(entry.name, name) == 0)
        {
            *found = is_dir ? entry.is_directory : (!entry.is_directory && entry.size > 0);
        }

        // "." and ".." are not listed, and the ";1" suffix is removed
        CHECK(entry.name[0] != '\0' && entry.name[0] != '\1');
        CHECK(strchr(entry.name, ';') == NULL);
    }

    CHECK(result == ISO9660_END);
    return entries;
}

static void test_read_directory(void)
{
    int found = 0;

    CHECK(list_directory("/", "DOCS", 1, &found) == 4);  // boot, boot.catalog (made by xorriso), docs, etc
    CHECK(found);
    CHECK(list_directory("/BOOT", "GRUB", 1, &found) == 4);  // E93.ELF, GRUB, TEST.TXT, UNICODE.TXT
    CHECK(found);
    CHECK(list_directory("/DOCS", "GPLV2.TXT", 0, &found) == 4);  // BSD3.TXT, CC0.TXT, GPLV2.TXT, LICENSE.TXT
    CHECK(found);
    CHECK(list_directory("/ETC", "PCI.IDS", 0, &found) == 1);
    CHECK(found);

    iso9660_dir_entry_t entry;
    iso9660_file_t file;
    uint32_t position = 0;
    CHECK(iso9660_open("/BOOT/TEST.TXT", &file) == ISO9660_OK);
    CHECK(iso9660_read_directory(&file, &position, &entry) == ISO9660_ERROR_NOT_DIRECTORY);
}

// Checks that a license file is on the CD and starts with the given text
static void check_license_file(const char * path, const char * start)
{
    char buffer[64];
    uint32_t length = (uint32_t) strlen(start);
    uint32_t bytes_read = 0;
    iso9660_file_t file;

    CHECK(iso9660_open(path, &file) == ISO9660_OK);
    CHECK(!(file.flags & ISO9660_FILE_FLAG_DIRECTORY) && file.size > length);
    CHECK(iso9660_read(&file, 0, buffer, length, &bytes_read) == ISO9660_OK);
    CHECK(bytes_read == length && memcmp(buffer, start, length) == 0);
}

static void test_license_files(void)
{
    check_license_file("/docs/license.txt", "Copyright 2022-2026 Erdem Ersoy");
    check_license_file("/docs/gplv2.txt", "\t\t    GNU GENERAL PUBLIC LICENSE");
    check_license_file("/docs/bsd3.txt", "This license applies to src/data/pci.ids");
    check_license_file("/docs/cc0.txt", "This license applies to the fonts in src/data/fonts");
}

static void test_pci_ids_lookup(void)
{
    struct pci_ids_entry entries[] =
    {
        {0x8086, 0x1237, "", ""},  // QEMU's host bridge
        {0x8086, 0x7113, "", ""},  // QEMU's ACPI controller
        {0x1af4, 0x1000, "", ""},  // virtio network card
        {0x8086, 0xfffe, "x", "x"},  // Not listed device of a listed vendor
        {0x1234, 0x1111, "x", "x"},  // QEMU's VGA, its vendor is not listed
    };

    CHECK(pci_ids_lookup(entries, sizeof(entries) / sizeof(entries[0])) == ISO9660_OK);

    CHECK(strcmp(entries[0].vendor_name, "Intel Corporation") == 0);
    CHECK(strcmp(entries[0].device_name, "440FX - 82441FX PMC [Natoma]") == 0);
    CHECK(strcmp(entries[1].device_name, "82371AB/EB/MB PIIX4 ACPI") == 0);
    CHECK(strcmp(entries[2].vendor_name, "Red Hat, Inc.") == 0);
    CHECK(strcmp(entries[2].device_name, "Virtio network device") == 0);
    CHECK(strcmp(entries[3].vendor_name, "Intel Corporation") == 0);
    CHECK(entries[3].device_name[0] == '\0');
    CHECK(entries[4].vendor_name[0] == '\0');
    CHECK(entries[4].device_name[0] == '\0');

    // A device with a non-ASCII name, the Cyrillic letter Es (U+0421): the
    // name is kept in UTF-8
    struct pci_ids_entry utf8_entry = {0x1045, 0xc935, "", ""};
    CHECK(pci_ids_lookup(&utf8_entry, 1) == ISO9660_OK);
    CHECK(strcmp(utf8_entry.device_name, "82\xD0\xA1" "935 [MachOne] Integrated PCI Audio Processor") == 0);
}

int main(int argc, char * argv[])
{
    if (argc != 3)
    {
        printf("Usage: %s path/to/E93.iso path/to/pci.ids\n", argv[0]);
        return 2;
    }

    iso_image = fopen(argv[1], "rb");

    if (iso_image == NULL)
    {
        printf("Can not open %s, build it first with: make -C src iso\n", argv[1]);
        return 1;
    }

    size_t pci_ids_size = 0;
    unsigned char * pci_ids = load_file(argv[2], &pci_ids_size);

    if (pci_ids == NULL)
    {
        printf("Can not read %s\n", argv[2]);
        fclose(iso_image);
        return 1;
    }

    test_not_mounted();
    test_mount();
    test_open();
    test_read_small_file();
    test_read_large_file(pci_ids, pci_ids_size);
    test_read_directory();
    test_license_files();
    test_pci_ids_lookup();

    free(pci_ids);
    fclose(iso_image);

    if (failures != 0)
    {
        printf("%d of %d checks failed.\n", failures, checks);
        return 1;
    }

    printf("All %d ISO 9660 checks passed.\n", checks);
    return 0;
}
