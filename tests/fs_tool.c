/* DESCRIPTION: E93 File System Test Tool
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

// Runs the kernel's block device layer, partition code, volume table and
// file system drivers on the host, with disk image files as block
// devices. tests/test_fs.py makes images with independent tools (mkfs.fat,
// mtools, mkfs.exfat, sfdisk, tests/fatx_image.py), runs commands on them
// with this tool and checks the results with the same tools.
//
// Usage: fs_tool [options] command [arguments] [command [arguments] ...]
//
// Options (before the commands):
//   -d image      Adds a hard disk (it is written by MKDIR and RMDIR)
//   -r image      Adds a read-only hard disk
//   -f image      Adds floppy drive A: with the image as its disk
//   -c image      Adds a CD-ROM drive with the image (UDF or ISO 9660) as
//                 its disc, in the next IDE slot; only one is mounted
//
// Commands:
//   drives                 Lists the volumes
//   cdinfo                 Prints the extensions or the revision of the CD
//   partitions N           Lists the partition table of block device N
//   dir PATH               Lists a directory
//   tree PATH              Lists a directory and all directories in it
//   type PATH              Prints a file
//   cd PATH, pwd, drive X  As in the shell
//   mkdir PATH, rmdir PATH
//   newfile PATH           Makes an empty file
//   write PATH FILE        Makes a file with the bytes of FILE of the host,
//                          written in parts of 3000 bytes; a file that
//                          cannot be written whole is deleted
//   append PATH FILE       Adds the bytes of FILE of the host to a file
//   del PATH               Deletes a file
//   rename PATH NEW_PATH   Renames or moves a file or a directory
//   copy PATH NEW_PATH     Copies a file, from any volume
//   match PATTERN NAME     Prints whether the name matches the pattern
//   space X                Total and free bytes of drive X
//   change                 Tells drive A: that its disk was changed
//   swap IMAGE             Puts another disk into drive A:
//   eject, insert          Takes the disk out of drive A:, or puts it back
//   cp437                  Prints the Unicode character of each code page 437 byte
//   upcase                 Prints fs_upcase() and fs_downcase() of the characters up to U+04FF
//
// The file handles of the system calls (kernel/file_handle.c), as process
// 1 unless pid chooses another:
//   pid N                  The process that the next commands are made for
//   open FLAGS PATH        Opens a file with the letters of FLAGS: r(ead),
//                          w(rite), c(reate), t(runcate), n(ew), x (a bit
//                          that is not a flag) or - (none); prints the handle
//   read H N               Reads up to N bytes; prints their number and hex
//   readall H FILE         Reads the rest of the file to FILE of the host,
//                          in parts of 777 bytes
//   fwrite H FILE          Writes the bytes of FILE of the host, in parts of
//                          3000 bytes; prints how many were written
//   seek H WHENCE:OFFSET   WHENCE is set, cur, end or bad; prints the position
//   readdir H              Lists the rest of the directory
//   close H, closeall      Closes a handle, or all of the process
//   stat PATH              Prints the entry of the path as the calls give it
//
// Each command prints "OK" or "ERROR <message>" after its output. The
// exit code is 0 unless the options are wrong.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/drivers/block.h"
#include "../src/drivers/cdrom.h"
#include "../src/fs/cd_volume.h"
#include "../src/fs/fs_name.h"
#include "../src/fs/iso9660.h"
#include "../src/fs/partition.h"
#include "../src/fs/udf.h"
#include "../src/fs/vfs.h"
#include "../src/kernel/file_handle.h"

#define MAX_IMAGES 8

struct image
{
    FILE * file;
    uint8_t changed;    // Floppy: the next check reports a media change
    uint8_t present;    // Floppy: a disk is in the drive
};

static struct image images[MAX_IMAGES];
static uint32_t image_count = 0;

static FILE * cd_images[CDROM_DRIVE_SLOTS];
static uint8_t cd_count = 0;

uint8_t cdrom_is_present(uint8_t drive)
{
    return drive < cd_count;
}

uint8_t cdrom_read_sectors(uint8_t drive, uint32_t lba, uint8_t count, void * buffer)
{
    if (drive >= cd_count || count == 0 || fseek(cd_images[drive], (long) lba * CDROM_SECTOR_SIZE, SEEK_SET) != 0 ||
        fread(buffer, CDROM_SECTOR_SIZE, count, cd_images[drive]) != count)
    {
        return 1;
    }

    return 0;
}

uint8_t cdrom_get_last_block(uint8_t drive, uint32_t * last_block)
{
    if (drive >= cd_count || fseek(cd_images[drive], 0, SEEK_END) != 0)
    {
        return 1;
    }

    *last_block = (uint32_t) (ftell(cd_images[drive]) / CDROM_SECTOR_SIZE) - 1;
    return 0;
}

static uint8_t image_read(struct block_device * device, uint64_t lba, uint32_t count, void * buffer)
{
    struct image * image = &images[device->driver_index];

    if (!image->present)
    {
        return BLOCK_ERROR_NO_MEDIUM;
    }

    if (fseek(image->file, (long) (lba * device->sector_size), SEEK_SET) != 0 ||
        fread(buffer, device->sector_size, count, image->file) != count)
    {
        return BLOCK_ERROR_IO;
    }

    return BLOCK_OK;
}

static uint8_t image_write(struct block_device * device, uint64_t lba, uint32_t count, const void * buffer)
{
    struct image * image = &images[device->driver_index];

    if (!image->present)
    {
        return BLOCK_ERROR_NO_MEDIUM;
    }

    if (fseek(image->file, (long) (lba * device->sector_size), SEEK_SET) != 0 ||
        fwrite(buffer, device->sector_size, count, image->file) != count || fflush(image->file) != 0)
    {
        return BLOCK_ERROR_IO;
    }

    return BLOCK_OK;
}

static uint8_t image_check_medium(struct block_device * device)
{
    struct image * image = &images[device->driver_index];

    if (!image->present)
    {
        return BLOCK_ERROR_NO_MEDIUM;
    }

    if (image->changed)
    {
        // A new disk: the driver tells its size
        image->changed = 0;
        fseek(image->file, 0, SEEK_END);
        device->sector_count = (uint64_t) ftell(image->file) / 512;
        return BLOCK_ERROR_MEDIA_CHANGED;
    }

    return BLOCK_OK;
}

static const struct block_operations disk_operations = {
    .read = image_read,
    .write = image_write,
    .check_medium = NULL,
};

static const struct block_operations floppy_operations = {
    .read = image_read,
    .write = image_write,
    .check_medium = image_check_medium,
};

static void fixed_clock(struct vfs_time * now)
{
    now->year = 2026;
    now->month = 11;
    now->day = 29;
    now->hour = 12;
    now->minute = 34;
    now->second = 56;
}

static int add_image(const char * path, char kind)
{
    if (image_count >= MAX_IMAGES)
    {
        return 0;
    }

    FILE * file = fopen(path, (kind == 'r') ? "rb" : "r+b");

    if (file == NULL)
    {
        perror(path);
        return 0;
    }

    fseek(file, 0, SEEK_END);
    long size = ftell(file);

    struct block_device device;
    memset(&device, 0, sizeof(device));
    device.kind = (kind == 'f') ? BLOCK_KIND_FLOPPY : BLOCK_KIND_MEMORY;
    device.flags = (kind == 'r') ? BLOCK_FLAG_READ_ONLY : 0;
    device.sector_size = 512;
    device.sector_count = (uint64_t) size / 512;
    device.max_transfer = 255;
    device.driver_index = image_count;
    device.operations = &disk_operations;
    snprintf(device.name, sizeof(device.name), "Image %u", image_count);

    if (kind == 'f')
    {
        device.flags |= BLOCK_FLAG_REMOVABLE | BLOCK_FLAG_NO_PARTITIONS;
        device.letter = 'A';
        device.operations = &floppy_operations;
        snprintf(device.name, sizeof(device.name), "Floppy A:");
    }

    images[image_count].file = file;
    images[image_count].present = 1;
    images[image_count].changed = 0;
    image_count++;

    return block_register(&device) != BLOCK_NO_DEVICE;
}

static void print_result(uint8_t result)
{
    if (result == VFS_OK)
    {
        printf("OK\n");
        return;
    }

    struct vfs_volume * volume = vfs_error_volume();
    struct block_device * device = (volume != NULL) ? block_get(volume->device) : NULL;

    if ((result == VFS_ERROR_IO || result == VFS_ERROR_NO_MEDIUM) && device != NULL)
    {
        printf("ERROR %s on %s\n", vfs_error_string(result), device->name);
    }
    else
    {
        printf("ERROR %s\n", vfs_error_string(result));
    }
}

static void print_time(const struct vfs_time * time)
{
    if (time->year == 0)
    {
        printf("-");
        return;
    }

    printf("%04u-%02u-%02u %02u:%02u:%02u", time->year, time->month, time->day, time->hour, time->minute,
           time->second);
}

static struct vfs_dir_entry entry;
static struct vfs_dir_entry child;
static char text[PATH_SIZE * 2];

static uint8_t list_directory(const char * input, uint8_t recursive);

static uint8_t list_node(struct vfs_volume * volume, struct vfs_node * directory, const char * path,
                         uint8_t recursive, uint32_t depth)
{
    uint32_t position = 0;
    uint8_t result = 0;

    if (depth > 32)
    {
        return VFS_ERROR_PATH_TOO_LONG;
    }

    while ((result = volume->operations->read_directory(volume, directory, &position, &child)) == VFS_OK)
    {
        printf("%c\t%llu\t", child.is_link ? 'L' : child.node.is_directory ? 'D' : 'F', (unsigned long long) child.node.size);
        print_time(&child.modified);
        printf("\t%s\t%s%s%s\n", child.short_name[0] ? child.short_name : "-", path,
               (path[0] != '\0' && path[strlen(path) - 1] != '/') ? "/" : "", child.name);

        if (recursive && child.node.is_directory)
        {
            char sub[PATH_SIZE * 4];
            struct vfs_node node = child.node;

            snprintf(sub, sizeof(sub), "%s%s%s", path, (path[strlen(path) - 1] != '/') ? "/" : "", child.name);

            uint32_t saved = position;
            result = list_node(volume, &node, sub, recursive, depth + 1);

            if (result != VFS_OK)
            {
                return result;
            }

            position = saved;
        }
    }

    return (result == VFS_END) ? VFS_OK : result;
}

static uint8_t list_directory(const char * input, uint8_t recursive)
{
    struct vfs_volume * volume = NULL;
    char actual[PATH_SIZE];
    uint8_t result = vfs_open(input, &volume, &entry, actual, sizeof(actual));

    if (result != VFS_OK)
    {
        return result;
    }

    if (!entry.node.is_directory)
    {
        return VFS_ERROR_NOT_DIRECTORY;
    }

    struct vfs_node node = entry.node;

    return list_node(volume, &node, actual, recursive, 0);
}

static uint8_t type_file(const char * input)
{
    struct vfs_volume * volume = NULL;
    static uint8_t buffer[3000];
    uint8_t result = vfs_open(input, &volume, &entry, NULL, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    if (entry.node.is_directory)
    {
        return VFS_ERROR_IS_DIRECTORY;
    }

    uint64_t offset = 0;
    struct vfs_node node = entry.node;

    while (1)
    {
        uint32_t done = 0;

        result = volume->operations->read(volume, &node, offset, buffer, sizeof(buffer), &done);
        fwrite(buffer, 1, done, stdout);
        offset += done;

        if (result != VFS_OK || done == 0)
        {
            break;
        }
    }

    if (offset > 0)
    {
        printf("\n");
    }

    return result;
}

// Writes the bytes of a host file at the end of the file, in parts of an
// odd size, so that writes start and end inside sectors and clusters
static uint8_t write_host_file(struct vfs_volume * volume, struct vfs_dir_entry * file, const char * host_path)
{
    static uint8_t buffer[3000];
    FILE * source = fopen(host_path, "rb");
    uint8_t result = VFS_OK;

    if (source == NULL)
    {
        perror(host_path);
        exit(2);
    }

    while (result == VFS_OK)
    {
        size_t count = fread(buffer, 1, sizeof(buffer), source);

        if (count == 0)
        {
            break;
        }

        result = vfs_write_file(volume, file, buffer, (uint32_t) count);
    }

    fclose(source);
    return result;
}

static uint8_t new_file(const char * input, const char * host_path)
{
    struct vfs_volume * volume = NULL;
    static char name[VFS_NAME_SIZE];
    uint8_t result = vfs_open_parent(input, &volume, &entry, name, sizeof(name), NULL, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    struct vfs_node directory = entry.node;

    result = vfs_create_file(volume, &directory, name, &child);

    if (result != VFS_OK || host_path == NULL)
    {
        return result;
    }

    result = write_host_file(volume, &child, host_path);

    if (result != VFS_OK)
    {
        // As the shell does: the part written is deleted
        uint8_t deleted = vfs_delete_file(volume, &child);

        if (deleted != VFS_OK)
        {
            printf("delete: %s\n", vfs_error_string(deleted));
        }
    }

    return result;
}

static uint8_t append_file(const char * input, const char * host_path)
{
    struct vfs_volume * volume = NULL;
    uint8_t result = vfs_open(input, &volume, &child, NULL, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    return write_host_file(volume, &child, host_path);
}

static uint8_t delete_file(const char * input)
{
    struct vfs_volume * volume = NULL;
    uint8_t result = vfs_open(input, &volume, &child, NULL, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    return vfs_delete_file(volume, &child);
}

static uint8_t copy_file(const char * input, const char * destination)
{
    static uint8_t buffer[4096];
    static char name[VFS_NAME_SIZE];
    struct vfs_volume * from = NULL;
    struct vfs_volume * to = NULL;
    uint8_t result = vfs_open(input, &from, &child, NULL, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    result = vfs_open_parent(destination, &to, &entry, name, sizeof(name), NULL, 0);

    if (result != VFS_OK)
    {
        return result;
    }

    struct vfs_node directory = entry.node;

    return vfs_copy_file(from, &child, to, &directory, name, buffer, sizeof(buffer));
}

// File handles

static uint32_t process_id = 1;

static void print_handle_result(uint32_t result)
{
    if (result == E93_SYS_ERROR)
    {
        printf("ERROR Bad address\n");
    }
    else if (result == E93_FILE_ERROR_BAD_HANDLE)
    {
        printf("ERROR Bad handle\n");
    }
    else if (result == E93_FILE_ERROR_TOO_MANY_OPEN)
    {
        printf("ERROR Too many open files\n");
    }
    else if (result == E93_FILE_ERROR_WRONG_MODE)
    {
        printf("ERROR Wrong mode\n");
    }
    else if (result == E93_FILE_ERROR_BUSY)
    {
        printf("ERROR Busy\n");
    }
    else if (result >= E93_FILE_ERROR_BASE)
    {
        printf("ERROR %s\n", vfs_error_string((uint8_t) (result & 0xFF)));
    }
    else
    {
        printf("OK\n");
    }
}

static uint32_t open_flags(const char * letters)
{
    uint32_t flags = 0;

    for (uint32_t i = 0; letters[i] != '\0'; i++)
    {
        switch (letters[i])
        {
            case 'r': flags |= E93_OPEN_READ; break;
            case 'w': flags |= E93_OPEN_WRITE; break;
            case 'c': flags |= E93_OPEN_CREATE; break;
            case 't': flags |= E93_OPEN_TRUNCATE; break;
            case 'n': flags |= E93_OPEN_NEW; break;
            case 'x': flags |= 0x100; break;
            default: break;
        }
    }

    return flags;
}

static uint32_t handle_open(const char * letters, const char * path)
{
    uint32_t result = file_handle_open(process_id, path, open_flags(letters));

    if (result < E93_FILE_ERROR_BASE)
    {
        printf("handle=%u\n", result);
    }

    return result;
}

static uint32_t handle_read(uint32_t handle, uint32_t count)
{
    static uint8_t buffer[65536];
    uint32_t result = file_handle_read(process_id, handle, buffer, (count > sizeof(buffer)) ? sizeof(buffer) : count);

    if (result < E93_FILE_ERROR_BASE)
    {
        printf("read=%u ", result);

        for (uint32_t i = 0; i < result; i++)
        {
            printf("%02x", buffer[i]);
        }

        printf("\n");
    }

    return result;
}

static uint32_t handle_read_all(uint32_t handle, const char * host_path)
{
    static uint8_t buffer[777];
    FILE * target = fopen(host_path, "wb");
    uint32_t result = 0;
    uint64_t total = 0;

    if (target == NULL)
    {
        perror(host_path);
        exit(2);
    }

    while ((result = file_handle_read(process_id, handle, buffer, sizeof(buffer))) != 0 &&
           result < E93_FILE_ERROR_BASE)
    {
        fwrite(buffer, 1, result, target);
        total += result;
    }

    fclose(target);
    printf("read=%llu\n", (unsigned long long) total);
    return result;
}

static uint32_t handle_write(uint32_t handle, const char * host_path)
{
    static uint8_t buffer[3000];
    FILE * source = fopen(host_path, "rb");
    uint32_t result = 0;
    uint64_t total = 0;

    if (source == NULL)
    {
        perror(host_path);
        exit(2);
    }

    while (result < E93_FILE_ERROR_BASE)
    {
        size_t count = fread(buffer, 1, sizeof(buffer), source);

        if (count == 0)
        {
            break;
        }

        result = file_handle_write(process_id, handle, buffer, (uint32_t) count);

        if (result < E93_FILE_ERROR_BASE)
        {
            total += result;
        }
    }

    fclose(source);
    printf("written=%llu\n", (unsigned long long) total);
    return result;
}

static uint32_t handle_seek(uint32_t handle, const char * where)
{
    uint32_t whence = 7;

    if (strncmp(where, "set:", 4) == 0)
    {
        whence = E93_SEEK_SET;
    }
    else if (strncmp(where, "cur:", 4) == 0)
    {
        whence = E93_SEEK_CUR;
    }
    else if (strncmp(where, "end:", 4) == 0)
    {
        whence = E93_SEEK_END;
    }

    uint32_t result = file_handle_seek(process_id, handle, (int32_t) atoi(where + 4), whence);

    if (result < E93_FILE_ERROR_BASE)
    {
        printf("position=%u\n", result);
    }

    return result;
}

static void print_call_entry(const struct e93_dir_entry * call_entry)
{
    printf("%c\t%llu\t%04u-%02u-%02u %02u:%02u:%02u\t%s\t%02X\t%s\n", call_entry->is_directory ? 'D' : 'F',
           (unsigned long long) call_entry->size_low | ((unsigned long long) call_entry->size_high << 32),
           call_entry->year, call_entry->month, call_entry->day, call_entry->hour, call_entry->minute,
           call_entry->second, call_entry->short_name[0] ? call_entry->short_name : "-", call_entry->attributes,
           call_entry->name);
}

static uint32_t handle_read_directory(uint32_t handle)
{
    static struct e93_dir_entry call_entry;
    uint32_t result = 0;

    while ((result = file_handle_read_dir(process_id, handle, &call_entry)) == 1)
    {
        print_call_entry(&call_entry);
    }

    return result;
}

static uint32_t handle_stat(const char * path)
{
    static struct e93_dir_entry call_entry;
    uint32_t result = file_handle_stat(path, &call_entry);

    if (result == 0)
    {
        print_call_entry(&call_entry);
    }

    return result;
}

static void list_drives(void)
{
    for (uint32_t i = 0; i < vfs_volume_count(); i++)
    {
        struct vfs_volume * volume = vfs_volume_at(i);
        char where[16];
        uint64_t total = 0;
        uint64_t free = 0;

        partition_describe(&volume->partition, where);

        uint8_t result = (volume->letter != 0) ? vfs_space(volume, &total, &free) : volume->last_error;

        printf("%c\tdevice=%u\t%s\ttype=%02X\t%s\tstate=%u\tro=%u\tlabel=%s\ttotal=%llu\tfree=%llu\t%s\n",
               volume->letter ? volume->letter : '-', volume->device, where, volume->partition.type,
               vfs_fs_name(volume->fs_type), volume->state, volume->read_only, volume->label,
               (unsigned long long) total, (unsigned long long) free, vfs_error_string(result));
    }
}

static void list_partitions(uint8_t device)
{
    static struct partition_table table;
    uint8_t result = partition_scan(device, &table);

    printf("result=%u scheme=%u problems=0x%X count=%u\n", result, table.scheme, table.problems, table.count);

    for (uint32_t i = 0; i < table.count; i++)
    {
        char where[16];

        partition_describe(&table.entries[i], where);
        printf("%s\tstart=%llu\tcount=%llu\ttype=%02X\n", where, (unsigned long long) table.entries[i].start,
               (unsigned long long) table.entries[i].count, table.entries[i].type);
    }
}

int main(int argc, char * argv[])
{
    int index = 1;

    vfs_set_clock(fixed_clock);

    while (index + 1 < argc && argv[index][0] == '-' && strlen(argv[index]) == 2)
    {
        if (argv[index][1] == 'c')
        {
            if (cd_count >= CDROM_DRIVE_SLOTS || (cd_images[cd_count] = fopen(argv[index + 1], "rb")) == NULL)
            {
                perror(argv[index + 1]);
                return 2;
            }
            cd_count++;
        }
        else if (!add_image(argv[index + 1], argv[index][1]))
        {
            return 2;
        }
        index += 2;
    }

    if (cd_count > 0)
    {
        uint8_t mounted = cd_mount();

        if (mounted != ISO9660_OK)
        {
            printf("CD: %s\n", iso9660_error_string(mounted));
        }
    }

    vfs_init();

    if (cd_count > 0)
    {
        cd_volume_add();
    }

    while (index < argc)
    {
        const char * command = argv[index++];
        const char * argument = (index < argc) ? argv[index] : "";
        const char * second = (index + 1 < argc) ? argv[index + 1] : "";
        uint8_t takes_argument = 1;
        uint8_t result = VFS_OK;

        printf("> %s", command);

        uint8_t handle_command = 0;
        uint32_t handle_result = 0;

        if (strcmp(command, "drives") == 0 || strcmp(command, "pwd") == 0 || strcmp(command, "change") == 0 ||
            strcmp(command, "eject") == 0 || strcmp(command, "insert") == 0 || strcmp(command, "cp437") == 0 ||
            strcmp(command, "upcase") == 0 || strcmp(command, "cdinfo") == 0 || strcmp(command, "closeall") == 0)
        {
            takes_argument = 0;
            printf("\n");
        }
        else if (strcmp(command, "write") == 0 || strcmp(command, "append") == 0 || strcmp(command, "rename") == 0 ||
                 strcmp(command, "copy") == 0 || strcmp(command, "match") == 0 || strcmp(command, "open") == 0 ||
                 strcmp(command, "read") == 0 || strcmp(command, "readall") == 0 || strcmp(command, "fwrite") == 0 ||
                 strcmp(command, "seek") == 0)
        {
            printf(" %s %s\n", argument, second);
            index += 2;
        }
        else
        {
            printf(" %s\n", argument);
            index++;
        }

        if (strcmp(command, "drives") == 0)
        {
            list_drives();
        }
        else if (strcmp(command, "cdinfo") == 0)
        {
            static const char * const names[] = { "plain", "rockridge", "joliet" };

            if (udf_is_mounted())
            {
                printf("udf=%04X iso=%s\n", udf_get_revision(), iso9660_is_mounted() ? "yes" : "no");
            }
            else if (iso9660_is_mounted())
            {
                printf("iso=%s\n", names[iso9660_get_names()]);
            }
        }
        else if (strcmp(command, "partitions") == 0)
        {
            list_partitions((uint8_t) atoi(argument));
        }
        else if (strcmp(command, "dir") == 0)
        {
            result = list_directory(argument, 0);
        }
        else if (strcmp(command, "tree") == 0)
        {
            result = list_directory(argument, 1);
        }
        else if (strcmp(command, "type") == 0)
        {
            result = type_file(argument);
        }
        else if (strcmp(command, "cd") == 0)
        {
            result = vfs_change_directory(argument);
        }
        else if (strcmp(command, "pwd") == 0)
        {
            struct vfs_volume * volume = vfs_current_drive();

            if (volume == NULL)
            {
                result = VFS_ERROR_NO_DRIVE;
            }
            else
            {
                vfs_format_path(volume, volume->current, text, sizeof(text));
                printf("%s\n", text);
            }
        }
        else if (strcmp(command, "drive") == 0)
        {
            result = vfs_set_current_drive(argument[0]);
        }
        else if (strcmp(command, "mkdir") == 0)
        {
            result = vfs_make_directory(argument);
        }
        else if (strcmp(command, "rmdir") == 0)
        {
            result = vfs_remove_directory(argument);
        }
        else if (strcmp(command, "newfile") == 0)
        {
            result = new_file(argument, NULL);
        }
        else if (strcmp(command, "write") == 0)
        {
            result = new_file(argument, second);
        }
        else if (strcmp(command, "append") == 0)
        {
            result = append_file(argument, second);
        }
        else if (strcmp(command, "del") == 0)
        {
            result = delete_file(argument);
        }
        else if (strcmp(command, "rename") == 0)
        {
            result = vfs_rename(argument, second);
        }
        else if (strcmp(command, "copy") == 0)
        {
            result = copy_file(argument, second);
        }
        else if (strcmp(command, "match") == 0)
        {
            printf("%s\n", fs_name_matches(argument, second) ? "yes" : "no");
        }
        else if (strcmp(command, "space") == 0)
        {
            struct vfs_volume * volume = vfs_find_drive(argument[0]);
            uint64_t total = 0;
            uint64_t free = 0;

            result = (volume == NULL) ? VFS_ERROR_INVALID_DRIVE : vfs_space(volume, &total, &free);
            printf("total=%llu free=%llu\n", (unsigned long long) total, (unsigned long long) free);
        }
        else if (strcmp(command, "change") == 0)
        {
            images[0].changed = 1;
        }
        else if (strcmp(command, "cp437") == 0)
        {
            for (uint32_t byte = 0; byte < 256; byte++)
            {
                uint16_t character = fs_cp437_to_unicode((uint8_t) byte);

                printf("%02X %04X %02X\n", byte, character, fs_unicode_to_cp437(character));
            }
        }
        else if (strcmp(command, "upcase") == 0)
        {
            for (uint32_t character = 0; character < 0x500; character++)
            {
                printf("%04X %04X %04X\n", character, fs_upcase((uint16_t) character),
                       fs_downcase((uint16_t) character));
            }
        }
        else if (strcmp(command, "swap") == 0)
        {
            FILE * file = fopen(argument, "r+b");

            if (file == NULL)
            {
                perror(argument);
                return 2;
            }

            fclose(images[0].file);
            images[0].file = file;
            images[0].changed = 1;
        }
        else if (strcmp(command, "eject") == 0)
        {
            images[0].present = 0;
        }
        else if (strcmp(command, "insert") == 0)
        {
            images[0].present = 1;
            images[0].changed = 1;
        }
        else
        {
            handle_command = 1;

            if (strcmp(command, "pid") == 0)
            {
                process_id = (uint32_t) atoi(argument);
            }
            else if (strcmp(command, "open") == 0)
            {
                handle_result = handle_open(argument, second);
            }
            else if (strcmp(command, "read") == 0)
            {
                handle_result = handle_read((uint32_t) atoi(argument), (uint32_t) atoi(second));
            }
            else if (strcmp(command, "readall") == 0)
            {
                handle_result = handle_read_all((uint32_t) atoi(argument), second);
            }
            else if (strcmp(command, "fwrite") == 0)
            {
                handle_result = handle_write((uint32_t) atoi(argument), second);
            }
            else if (strcmp(command, "seek") == 0)
            {
                handle_result = handle_seek((uint32_t) atoi(argument), second);
            }
            else if (strcmp(command, "readdir") == 0)
            {
                handle_result = handle_read_directory((uint32_t) atoi(argument));
            }
            else if (strcmp(command, "close") == 0)
            {
                handle_result = file_handle_close(process_id, (uint32_t) atoi(argument));
            }
            else if (strcmp(command, "closeall") == 0)
            {
                file_handle_close_all(process_id);
            }
            else if (strcmp(command, "stat") == 0)
            {
                handle_result = handle_stat(argument);
            }
            else
            {
                printf("Unknown command\n");
                return 2;
            }
        }

        (void) takes_argument;

        if (handle_command)
        {
            print_handle_result(handle_result);
        }
        else
        {
            print_result(result);
        }
    }

    for (uint32_t i = 0; i < image_count; i++)
    {
        fclose(images[i].file);
    }

    return 0;
}
