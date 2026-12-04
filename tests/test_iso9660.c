/* DESCRIPTION: E93 ISO 9660 File System and PCI ID Database Unit Tests
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// Runs the kernel's ISO 9660 and pci.ids code on the host, and the ISO
// 9660 volume behind the common file system interface (fs/vfs.h) as the
// shell uses it. The CD-ROM driver is replaced by functions that read
// sectors from the E93 ISO image.
//
// Usage: test_iso9660 path/to/E93.iso path/to/pci.ids

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../src/drivers/block.h"
#include "../src/drivers/cdrom.h"
#include "../src/fs/iso9660.h"
#include "../src/fs/cd_volume.h"
#include "../src/fs/vfs.h"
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

uint8_t cdrom_get_last_block(uint8_t drive, uint32_t * last_block)
{
    if (drive != TEST_DRIVE || fseek(iso_image, 0, SEEK_END) != 0)
    {
        return 1;
    }

    *last_block = (uint32_t) (ftell(iso_image) / CDROM_SECTOR_SIZE) - 1;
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

    CHECK(list_directory("/", "DOCS", 1, &found) == 5);  // apps, boot, boot.catalog (made by xorriso), docs, etc
    CHECK(found);
    // E93DEMO.ELF, E93EDIT.ELF, E93FILES.ELF, E93HELLO.ELF, E93PAINT.ELF, E93SHELL.ELF
    CHECK(list_directory("/APPS", "E93HELLO.ELF", 0, &found) == 6);
    CHECK(found);
    CHECK(list_directory("/APPS", "E93DEMO.ELF", 0, &found) == 6);
    CHECK(found);
    CHECK(list_directory("/APPS", "E93EDIT.ELF", 0, &found) == 6);
    CHECK(found);
    CHECK(list_directory("/APPS", "E93FILES.ELF", 0, &found) == 6);
    CHECK(found);
    CHECK(list_directory("/APPS", "E93PAINT.ELF", 0, &found) == 6);
    CHECK(found);
    CHECK(list_directory("/APPS", "E93SHELL.ELF", 0, &found) == 6);
    CHECK(found);
    CHECK(list_directory("/BOOT", "GRUB", 1, &found) == 5);  // E93.ELF, GRUB, RAMDISK.IMG, TEST.TXT, UNICODE.TXT
    CHECK(found);
    CHECK(list_directory("/DOCS", "GPLV3.TXT", 0, &found) == 4);  // BSD3.TXT, CC0.TXT, GPLV3.TXT, LICENSE.TXT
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
    check_license_file("/docs/gplv3.txt", "This license applies to GNU GRUB 2");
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

static void set_details(struct pci_ids_details * details, uint16_t subsystem_vendor_id, uint16_t subsystem_id,
                        uint8_t class_id, uint8_t subclass_id, uint8_t prog_if)
{
    memset(details, 'x', sizeof(*details));
    details->subsystem_vendor_id = subsystem_vendor_id;
    details->subsystem_id = subsystem_id;
    details->class_id = class_id;
    details->subclass_id = subclass_id;
    details->prog_if = prog_if;
}

static void test_pci_ids_lookup_details(void)
{
    struct pci_ids_entry entries[] =
    {
        {0x8086, 0x1237, "", ""},  // QEMU's host bridge
        {0x8086, 0x7010, "", ""},  // QEMU's IDE controller
        {0x1234, 0x1111, "", ""},  // QEMU's VGA, its vendor is not listed
        {0x1af4, 0x1000, "", ""},  // virtio network card, a subsystem of a higher vendor
        {0x8086, 0x10d3, "", ""},  // e1000e, its subsystem is not listed
        {0x1b36, 0x0001, "", ""},  // QEMU's PCI-to-PCI bridge
    };
    struct pci_ids_details details[6];
    uint32_t reads_before = sector_reads;

    set_details(&details[0], 0x1af4, 0x1100, 0x06, 0x00, 0x00);
    set_details(&details[1], 0x1af4, 0x1100, 0x01, 0x01, 0x80);
    set_details(&details[2], 0x1af4, 0x1100, 0x03, 0x00, 0x00);
    set_details(&details[3], 0x8086, 0x0000, 0x00, 0xff, 0x00);
    set_details(&details[4], 0x8086, 0x0000, 0xff, 0x00, 0x00);
    set_details(&details[5], 0x0000, 0x0000, 0x06, 0x04, 0x01);

    CHECK(pci_ids_lookup_details(entries, details, 6) == ISO9660_OK);
    // The whole file is read, for the classes at its end
    CHECK(sector_reads > reads_before);

    // The names of the entries are as with pci_ids_lookup()
    CHECK(strcmp(entries[0].vendor_name, "Intel Corporation") == 0);
    CHECK(strcmp(entries[0].device_name, "440FX - 82441FX PMC [Natoma]") == 0);
    CHECK(strcmp(entries[1].device_name, "82371SB PIIX3 IDE [Natoma/Triton II]") == 0);
    CHECK(entries[2].vendor_name[0] == '\0' && entries[2].device_name[0] == '\0');
    CHECK(strcmp(entries[3].device_name, "Virtio network device") == 0);
    CHECK(strcmp(entries[5].device_name, "QEMU PCI-PCI bridge") == 0);

    CHECK(strcmp(details[0].subsystem_vendor_name, "Red Hat, Inc.") == 0);
    CHECK(strcmp(details[0].subsystem_name, "Qemu virtual machine") == 0);
    CHECK(strcmp(details[0].class_name, "Bridge") == 0);
    CHECK(strcmp(details[0].subclass_name, "Host bridge") == 0);
    CHECK(details[0].prog_if_name[0] == '\0');

    CHECK(strcmp(details[1].subsystem_name, "Qemu virtual machine") == 0);
    CHECK(strcmp(details[1].class_name, "Mass storage controller") == 0);
    CHECK(strcmp(details[1].subclass_name, "IDE interface") == 0);
    CHECK(strcmp(details[1].prog_if_name, "ISA Compatibility mode-only controller, supports bus mastering") == 0);

    // The subsystem vendor is listed, but the device is not
    CHECK(strcmp(details[2].subsystem_vendor_name, "Red Hat, Inc.") == 0);
    CHECK(details[2].subsystem_name[0] == '\0');
    CHECK(strcmp(details[2].class_name, "Display controller") == 0);
    CHECK(strcmp(details[2].subclass_name, "VGA compatible controller") == 0);
    CHECK(strcmp(details[2].prog_if_name, "VGA controller") == 0);

    // A subsystem vendor with a higher ID than all the entries' vendors;
    // a subclass that is not listed
    CHECK(strcmp(details[3].subsystem_vendor_name, "Intel Corporation") == 0);
    CHECK(strcmp(details[3].class_name, "Unclassified device") == 0);
    CHECK(details[3].subclass_name[0] == '\0');

    // The last class of the list
    CHECK(strcmp(details[4].subsystem_vendor_name, "Intel Corporation") == 0);
    CHECK(details[4].subsystem_name[0] == '\0');
    CHECK(strcmp(details[4].class_name, "Unassigned class") == 0);
    CHECK(details[4].subclass_name[0] == '\0');

    CHECK(strcmp(details[5].subclass_name, "PCI bridge") == 0);
    CHECK(strcmp(details[5].prog_if_name, "Subtractive decode") == 0);

    // A class that is not listed
    struct pci_ids_entry entry = {0x8086, 0x1237, "", ""};
    set_details(&details[0], 0x1af4, 0x1100, 0x7e, 0x00, 0x00);
    CHECK(pci_ids_lookup_details(&entry, details, 1) == ISO9660_OK);
    CHECK(details[0].class_name[0] == '\0' && details[0].subclass_name[0] == '\0');
    CHECK(details[0].prog_if_name[0] == '\0');
    CHECK(strcmp(details[0].subsystem_name, "Qemu virtual machine") == 0);
}

// The volume as the shell sees it: the CD-ROM is the current drive, D:
// without hard disks (C: is kept for a hard disk), and cannot be written
static void test_volume(void)
{
    static struct vfs_dir_entry entry;
    struct vfs_volume * volume = NULL;
    char path[PATH_SIZE];
    char text[PATH_SIZE];
    char buffer[64];
    uint32_t done = 0;

    block_reset();
    vfs_reset();
    CHECK(cd_mount() == ISO9660_OK);
    CHECK(iso9660_get_names() == ISO9660_NAMES_ROCK_RIDGE);
    vfs_init();
    CHECK(cd_volume_add() == 'D');
    CHECK(vfs_current_drive() == vfs_find_drive('d'));
    CHECK(strcmp(vfs_current_drive()->label, "ISOIMAGE") == 0);

    CHECK(vfs_open("/boot/test.txt", &volume, &entry, path, sizeof(path)) == VFS_OK);
    CHECK(strcmp(path, "/boot/test.txt") == 0);
    CHECK(!entry.node.is_directory && entry.node.size == 27);
    CHECK(volume->operations->read(volume, &entry.node, 6, buffer, 4, &done) == VFS_OK && done == 4);
    CHECK(memcmp(buffer, "from", 4) == 0);

    // Either separator, the drive, and case do not matter; the actual
    // path has the names as on the CD
    CHECK(vfs_open("D:\\BOOT\\Grub", &volume, &entry, path, sizeof(path)) == VFS_OK);
    CHECK(strcmp(path, "/boot/grub") == 0 && entry.node.is_directory);
    CHECK(vfs_open("C:\\BOOT", &volume, &entry, NULL, 0) == VFS_ERROR_INVALID_DRIVE);
    CHECK(vfs_open("/boot/missing.txt", &volume, &entry, NULL, 0) == VFS_ERROR_NOT_FOUND);
    CHECK(vfs_open("/boot/test.txt/x", &volume, &entry, NULL, 0) == VFS_ERROR_NOT_DIRECTORY);

    // CD keeps the case of the CD, and relative paths start there
    CHECK(vfs_change_directory("BOOT") == VFS_OK);
    vfs_format_path(vfs_current_drive(), vfs_current_drive()->current, text, sizeof(text));
    CHECK(strcmp(text, "D:\\boot") == 0);
    CHECK(vfs_open("test.txt", &volume, &entry, NULL, 0) == VFS_OK);
    CHECK(vfs_open("D:grub", &volume, &entry, NULL, 0) == VFS_OK && entry.node.is_directory);
    CHECK(vfs_change_directory("..\\docs") == VFS_OK);
    CHECK(strcmp(vfs_current_drive()->current, "/docs") == 0);
    CHECK(vfs_change_directory("/boot/test.txt") == VFS_ERROR_NOT_DIRECTORY);
    CHECK(strcmp(vfs_current_drive()->current, "/docs") == 0);

    // The directory has the 4 license files, with their dates
    CHECK(vfs_open("\\docs", &volume, &entry, NULL, 0) == VFS_OK);
    struct vfs_node directory = entry.node;
    uint32_t position = 0;
    uint32_t count = 0;

    while (volume->operations->read_directory(volume, &directory, &position, &entry) == VFS_OK)
    {
        CHECK(!entry.node.is_directory && entry.node.size > 0 && entry.modified.year >= 2024);
        count++;
    }
    CHECK(count == 4);

    // Read-only
    CHECK(vfs_make_directory("D:\\NEW") == VFS_ERROR_READ_ONLY);
    CHECK(vfs_remove_directory("/boot/grub") == VFS_ERROR_READ_ONLY);
    CHECK(vfs_remove_directory("/") == VFS_ERROR_IS_ROOT);

    uint64_t total = 0;
    uint64_t free = 0;
    CHECK(vfs_space(volume, &total, &free) == VFS_OK && total == (uint64_t) iso9660_get_blocks() * 2048 && free == 0);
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
    test_pci_ids_lookup_details();
    test_volume();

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
