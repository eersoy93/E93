/* DESCRIPTION: E93 C Library File Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "file_libc.h"

#include "../cpu/cpu_decode.h"
#include "../drivers/block.h"
#include "../drivers/cdrom.h"
#include "../drivers/floppy.h"
#include "../drivers/ide_block.h"
#include "../drivers/ramdisk.h"
#include "../drivers/rtc.h"
#include "../fs/cd_volume.h"
#include "../fs/iso9660.h"
#include "../fs/partition.h"
#include "../fs/path.h"
#include "../fs/vfs.h"
#include "../kernel/command_service.h"
#include "boolean.h"
#include "io.h"
#include "memory.h"
#include "memory_map.h"
#include "pager.h"
#include "string.h"

// Room for a line with a path or a long name, and a message
#define LINE_SIZE (PATH_SIZE + 128)

static uint8_t file_buffer[CDROM_SECTOR_SIZE];
static struct vfs_dir_entry entry;
static struct vfs_dir_entry listed;
static char actual_path[PATH_SIZE];
static char line[LINE_SIZE];

static void append_text(char * text, const char * part)
{
    uint32_t length = strlen(text);

    for (uint32_t i = 0; part[i] != '\0' && length + 1 < LINE_SIZE; i++)
    {
        text[length++] = part[i];
    }

    text[length] = '\0';
}

// Writes a 64-bit number in decimal, without the 64-bit division that the
// kernel does not have. Needs 21 bytes.
static void format_number(uint64_t value, char text[21])
{
    char digits[21];
    uint32_t count = 0;

    do
    {
        uint64_t quotient = cpu_divide_64(value, 10);

        digits[count++] = (char) ('0' + (value - quotient * 10));
        value = quotient;
    } while (value != 0 && count < 20);

    for (uint32_t i = 0; i < count; i++)
    {
        text[i] = digits[count - 1 - i];
    }

    text[count] = '\0';
}

// Why a volume cannot be written, for the messages
static const char * read_only_reason(struct vfs_volume * volume)
{
    if (volume->read_only & VFS_READ_ONLY_FILE_SYSTEM)
    {
        return "CD-ROM";
    }

    if (volume->read_only & VFS_READ_ONLY_DEVICE)
    {
        return "write-protected";
    }

    if (volume->read_only & VFS_READ_ONLY_DAMAGED)
    {
        return "the file system looks damaged";
    }

    if (volume->read_only & VFS_READ_ONLY_DIRTY)
    {
        return "marked as not cleanly unmounted; check it with a disk tool";
    }

    if (volume->read_only & VFS_READ_ONLY_FEATURE)
    {
        return "E93 cannot write this kind of volume";
    }

    return NULL;
}

// Prints "<message>: <path>". I/O and medium errors name the device, and
// a read-only drive tells why.
void print_file_error(char * path, uint8_t result)
{
    struct vfs_volume * volume = vfs_error_volume();
    struct block_device * device = (volume != NULL) ? block_get(volume->device) : NULL;

    line[0] = '\0';

    if (result == VFS_ERROR_NO_MEDIUM && device != NULL && device->kind == BLOCK_KIND_FLOPPY)
    {
        // "No disk in drive A"
        char letter[2] = { volume->letter, '\0' };

        append_text(line, "No disk in drive ");
        append_text(line, letter);
    }
    else
    {
        append_text(line, vfs_error_string(result));
    }

    if (device != NULL &&
        (result == VFS_ERROR_IO || (result == VFS_ERROR_NO_MEDIUM && device->kind != BLOCK_KIND_FLOPPY)))
    {
        append_text(line, " on ");
        append_text(line, device->name);
    }

    if (result == VFS_ERROR_READ_ONLY && volume != NULL && read_only_reason(volume) != NULL)
    {
        append_text(line, " (");
        append_text(line, read_only_reason(volume));
        append_text(line, ")");
    }

    print(line, ERROR_COLOR);

    if (path[0] != '\0')
    {
        print(": ", ERROR_COLOR);
        println(path, INPUT_COLOR);
    }
    else
    {
        print("\n", ERROR_COLOR);
    }
}

// Takes the path from the arguments of a command: the text up to its end,
// spaces included, or a text in double quotes. Prints an error and returns
// NULL if more follows the quotes.
char * path_argument(char * command_name, char * arguments)
{
    uint32_t length = strlen(arguments);

    while (length > 0 && arguments[length - 1] == ' ')
    {
        arguments[--length] = '\0';
    }

    if (arguments[0] != '"')
    {
        return arguments;
    }

    char * end = arguments + 1;

    while (*end != '\0' && *end != '"')
    {
        end++;
    }

    if (*end != '"')
    {
        println("The closing \" is missing.", ERROR_COLOR);
        return NULL;
    }

    *end = '\0';

    char * rest = end + 1;

    while (*rest == ' ')
    {
        rest++;
    }

    if (*rest != '\0')
    {
        command_argument_error(command_name, rest);
        return NULL;
    }

    return arguments + 1;
}

static void rtc_clock(struct vfs_time * now)
{
    struct rtc_time time;

    now->year = 0;

    if (rtc_read(&time))
    {
        now->year = time.year;
        now->month = time.month;
        now->day = time.day;
        now->hour = time.hour;
        now->minute = time.minute;
        now->second = time.second;
    }
}

// Whether a CD-ROM drive has a disc in it: READ CAPACITY fails without one
static boolean cdrom_has_disc(void)
{
    for (uint8_t drive = 0; drive < CDROM_DRIVE_SLOTS; drive++)
    {
        uint32_t last_block;

        if (cdrom_is_present(drive) && cdrom_get_last_block(drive, &last_block) == 0)
        {
            return TRUE;
        }
    }

    return FALSE;
}

void mount_cdrom(void)
{
    uint8_t result = cd_mount();

    // Only a failure is shown at startup; DRIVES lists the volumes. Without
    // a CD-ROM drive or without a disc, such as when E93 is started from a
    // hard disk, there is nothing to say.
    if (result != ISO9660_OK && cdrom_has_disc())
    {
        print("CD-ROM file system is not mounted: ", ERROR_COLOR);
        println((char *) iso9660_error_string(result), ERROR_COLOR);
    }
}

// "IDE 0, MBR 1"
static void describe_place(struct vfs_volume * volume, char * text)
{
    struct block_device * device = block_get(volume->device);
    char where[16];

    text[0] = '\0';
    append_text(text, (device != NULL) ? device->name : "?");

    if (device != NULL && device->kind == BLOCK_KIND_CDROM)
    {
        append_text(text, ", CD-ROM");
        return;
    }

    // The RAM disk is a volume as a whole
    if (device != NULL && device->kind == BLOCK_KIND_RAM)
    {
        return;
    }

    if (device != NULL && device->kind == BLOCK_KIND_FLOPPY)
    {
        const char * drive = floppy_drive_name(device->driver_index);

        if (drive != NULL)
        {
            append_text(text, ", ");
            append_text(text, drive);
        }
        return;
    }

    partition_describe(&volume->partition, where);
    append_text(text, ", ");
    append_text(text, where);
}

// Starts the floppy driver. The controller and the drives that it found
// are not shown here; a controller that cannot be used is.
static void start_floppy_drives(void)
{
    println("Detecting the floppy drives...", OUTPUT_COLOR);

    switch (floppy_init())
    {
        case FLOPPY_INIT_OK:
        case FLOPPY_INIT_NO_CONTROLLER:
        case FLOPPY_INIT_NO_DRIVES:
            break;
        case FLOPPY_INIT_NO_DMA_BUFFER:
            println("The floppy drives are not used: no buffer for ISA DMA.", ERROR_COLOR);
            break;
        default:
            println("The floppy controller does not answer; the floppy drives are not used.", ERROR_COLOR);
            break;
    }
}

void file_system_init(void)
{
    start_floppy_drives();
    ide_block_register();

    println("Mounting the file systems...", OUTPUT_COLOR);
    mount_cdrom();

    vfs_set_clock(rtc_clock);
    vfs_init();
    cd_volume_add();

    // The RAM disk of the RAM disk entries of the GRUB menu, as Z:
    uint8_t ramdisk = ramdisk_register();

    if (ramdisk != BLOCK_NO_DEVICE)
    {
        vfs_add_ram_disk(ramdisk);
    }
}

// Prints the current directory of the volume, such as "C:\BOOT"
static void print_directory_of(struct vfs_volume * volume)
{
    vfs_format_path(volume, volume->current, line, LINE_SIZE);
    println(line, OUTPUT_COLOR);
}

void change_drive(char letter)
{
    uint8_t result = vfs_set_current_drive(letter);

    if (result != VFS_OK)
    {
        char drive[3] = { letter, ':', '\0' };
        print_file_error(drive, result);
    }
}

// Whether the path is only a drive, such as "C:"
static uint8_t is_drive_only(const char * path)
{
    return ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':' &&
           path[2] == '\0';
}

void change_directory(char * arguments)
{
    char * path = path_argument("CD", arguments);

    if (path == NULL)
    {
        return;
    }

    if (path[0] == '\0')
    {
        print_working_directory();
        return;
    }

    // "CD X:" prints the current directory of that drive, as in DOS
    if (is_drive_only(path))
    {
        struct vfs_volume * volume = vfs_find_drive(path[0]);
        uint8_t result = (volume != NULL) ? vfs_check_volume(volume) : VFS_ERROR_INVALID_DRIVE;

        if (result != VFS_OK)
        {
            print_file_error(path, result);
            return;
        }

        print_directory_of(volume);
        return;
    }

    uint8_t result = vfs_change_directory(path);

    if (result != VFS_OK)
    {
        print_file_error(path, result);
    }
}

void print_working_directory(void)
{
    struct vfs_volume * volume = vfs_current_drive();

    if (volume == NULL)
    {
        println("No drive.", ERROR_COLOR);
        return;
    }

    print_directory_of(volume);
}

// "2026-11-29 12:34  " or spaces without a date
static void append_time(char * text, const struct vfs_time * time)
{
    char number[12];

    if (time->year == 0)
    {
        append_text(text, "                  ");
        return;
    }

    uint32_t values[5] = { time->month, time->day, time->hour, time->minute, 0 };
    const char * separators[4] = { "-", " ", ":", "  " };

    int_to_ascii(time->year, number);
    append_text(text, number);
    append_text(text, "-");

    for (uint32_t i = 0; i < 4; i++)
    {
        if (values[i] < 10)
        {
            append_text(text, "0");
        }

        int_to_ascii((int32_t) values[i], number);
        append_text(text, number);
        append_text(text, separators[i]);
    }
}

static void append_padded(char * text, const char * part, uint32_t width, uint8_t right)
{
    uint32_t length = strlen((char *) part);

    if (right)
    {
        for (uint32_t i = length; i < width; i++)
        {
            append_text(text, " ");
        }
    }

    append_text(text, part);

    if (!right)
    {
        for (uint32_t i = length; i < width; i++)
        {
            append_text(text, " ");
        }
    }
}

void list_directory(char * arguments)
{
    char * path = path_argument("DIR", arguments);

    if (path == NULL)
    {
        return;
    }

    struct vfs_volume * volume = NULL;
    uint8_t result = vfs_open(path, &volume, &entry, actual_path, PATH_SIZE);

    if (result == VFS_OK && !entry.node.is_directory)
    {
        result = VFS_ERROR_NOT_DIRECTORY;
    }

    if (result != VFS_OK)
    {
        print_file_error(path, result);
        return;
    }

    struct vfs_node directory = entry.node;
    uint32_t position = 0;
    uint32_t entries = 0;
    uint32_t files = 0;
    uint64_t bytes = 0;
    uint8_t printing = TRUE;

    pager_start();

    line[0] = '\0';
    append_text(line, "Directory of ");
    vfs_format_path(volume, actual_path, line + strlen(line), LINE_SIZE - strlen(line));
    printing = pager_println(line, OUTPUT_COLOR);

    while (printing && (result = volume->operations->read_directory(volume, &directory, &position, &listed)) == VFS_OK)
    {
        char number[21];

        line[0] = '\0';
        append_time(line, &listed.modified);

        if (listed.is_link)
        {
            append_text(line, "<LINK>      ");
        }
        else if (listed.node.is_directory)
        {
            append_text(line, "<DIR>       ");
        }
        else
        {
            format_number(listed.node.size, number);
            append_padded(line, number, 11, 1);
            append_text(line, " ");
            files++;
            bytes += listed.node.size;
        }

        // FAT volumes show the short name too, as DOS does
        if (listed.short_name[0] != '\0')
        {
            append_padded(line, listed.short_name, 13, 0);
        }

        append_text(line, listed.name);

        printing = pager_println(line, listed.node.is_directory ? VARIABLE_COLOR : OUTPUT_COLOR);
        entries++;
    }

    if (!printing)
    {
        return;
    }

    if (result != VFS_END)
    {
        print_file_error(path, result);
        return;
    }

    char number[21];
    char size_text[16];

    int_to_ascii((int32_t) entries, number);
    line[0] = '\0';
    append_text(line, number);
    append_text(line, " entries");
    printing = pager_println(line, OUTPUT_COLOR);

    format_number(bytes, number);
    line[0] = '\0';
    append_text(line, number);
    append_text(line, " bytes in ");
    int_to_ascii((int32_t) files, number);
    append_text(line, number);
    append_text(line, (files == 1) ? " file" : " files");

    uint64_t total = 0;
    uint64_t free = 0;

    if (!(volume->read_only & VFS_READ_ONLY_FILE_SYSTEM) && vfs_space(volume, &total, &free) == VFS_OK)
    {
        memory_format_size(free, size_text);
        append_text(line, ", ");
        append_text(line, size_text);
        append_text(line, " free");
    }

    if (printing)
    {
        pager_println(line, OUTPUT_COLOR);
    }
}

void print_file(char * arguments)
{
    char * path = path_argument("TYPE", arguments);

    if (path == NULL)
    {
        return;
    }

    if (path[0] == '\0')
    {
        println("Usage: TYPE <file>", ERROR_COLOR);
        return;
    }

    struct vfs_volume * volume = NULL;
    uint8_t result = vfs_open(path, &volume, &entry, NULL, 0);

    if (result == VFS_OK && entry.node.is_directory)
    {
        println("This is a directory, use DIR to list it.", ERROR_COLOR);
        return;
    }

    struct vfs_node file = entry.node;
    uint64_t offset = 0;
    uint32_t bytes_read = 0;
    char last_character = '\n';
    uint8_t printing = TRUE;  // FALSE when Q was pressed at the pager prompt

    pager_start();

    // The file is read a part at a time, so a file of any size can be shown
    while (result == VFS_OK && printing)
    {
        result = volume->operations->read(volume, &file, offset, file_buffer, sizeof(file_buffer), &bytes_read);

        if (bytes_read == 0)
        {
            break;
        }

        for (uint32_t i = 0; i < bytes_read && printing; i++)
        {
            char character = (char) file_buffer[i];

            if (character == '\t')
            {
                printing = pager_print("    ", OUTPUT_COLOR);
            }
            else if (character == '\n' || (character >= ' ' && character <= '~') || (uint8_t) character >= 0x80)
            {
                // Bytes from 80h are parts of UTF-8 characters, which the
                // screen decodes
                printing = pager_print_char(character, OUTPUT_COLOR);
            }
            else if (character != '\r')
            {
                // Control characters
                printing = pager_print_char('?', OUTPUT_COLOR);
            }

            last_character = character;
        }

        offset += bytes_read;
    }

    if (!printing)
    {
        // The pager erased its prompt; the shell prompt goes in its place
        return;
    }

    // Keep the prompt on its own line
    if (last_character != '\n')
    {
        print("\n", OUTPUT_COLOR);
    }

    if (result != VFS_OK)
    {
        print_file_error(path, result);
    }
}

static void directory_command(char * name, char * arguments, uint8_t make)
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
        println(" <path>", ERROR_COLOR);
        return;
    }

    uint8_t result = make ? vfs_make_directory(path) : vfs_remove_directory(path);

    if (result != VFS_OK)
    {
        print_file_error(path, result);
    }
}

void make_directory(char * arguments)
{
    directory_command("MKDIR", arguments, 1);
}

void make_directory_short(char * arguments)
{
    directory_command("MD", arguments, 1);
}

void remove_directory(char * arguments)
{
    directory_command("RMDIR", arguments, 0);
}

void remove_directory_short(char * arguments)
{
    directory_command("RD", arguments, 0);
}

// The notes under a volume in DRIVES: why it cannot be used or written
static uint8_t print_volume_notes(struct vfs_volume * volume, uint8_t result)
{
    static const char hex_digits[] = "0123456789ABCDEF";
    struct block_device * device = block_get(volume->device);

    line[0] = '\0';

    if (volume->state == VFS_STATE_NO_FILE_SYSTEM && volume->partition.type != 0)
    {
        char type[4] = { hex_digits[volume->partition.type >> 4], hex_digits[volume->partition.type & 0x0F], 'h',
                         '\0' };

        append_text(line, "  No file system that E93 knows (type ");
        append_text(line, type);
        append_text(line, ")");
    }
    else if (volume->state == VFS_STATE_NO_FILE_SYSTEM)
    {
        append_text(line, "  No file system that E93 knows");
    }
    else if (volume->state == VFS_STATE_NO_MEDIUM && device != NULL && device->kind == BLOCK_KIND_FLOPPY)
    {
        append_text(line, "  No disk in the drive");
    }
    else if (result != VFS_OK)
    {
        append_text(line, "  ");
        append_text(line, vfs_error_string(result));
    }
    else if (read_only_reason(volume) != NULL)
    {
        append_text(line, "  Read-only: ");
        append_text(line, read_only_reason(volume));
    }

    if (line[0] == '\0')
    {
        return TRUE;
    }

    return pager_println(line, WARNING_COLOR);
}

void list_drives(void)
{
    pager_start();

    if (!pager_println("Drive  Type     Size      Free      Label        Where", OUTPUT_COLOR))
    {
        return;
    }

    for (uint32_t i = 0; i < vfs_volume_count(); i++)
    {
        struct vfs_volume * volume = vfs_volume_at(i);
        char letter[3] = { volume->letter ? volume->letter : '-', volume->letter ? ':' : ' ', '\0' };
        char size_text[16];
        static char where[LINE_SIZE];  // append_text() needs LINE_SIZE bytes
        char label[13];
        uint64_t total = 0;
        uint64_t free = 0;
        uint8_t result = volume->last_error;

        if (volume->letter != 0)
        {
            result = vfs_space(volume, &total, &free);
        }

        line[0] = '\0';
        append_padded(line, letter, 7, 0);
        append_padded(line, (volume->state == VFS_STATE_MOUNTED || volume->fs_type != VFS_FS_NONE)
                                ? vfs_fs_name(volume->fs_type) : "-", 9, 0);

        if (result == VFS_OK)
        {
            memory_format_size(total, size_text);
            append_padded(line, size_text, 10, 0);
            memory_format_size(free, size_text);
            append_padded(line, (volume->read_only & VFS_READ_ONLY_FILE_SYSTEM) ? "-" : size_text, 10, 0);
        }
        else
        {
            memory_format_size(volume->partition.count * BLOCK_SECTOR_SIZE, size_text);
            append_padded(line, (volume->partition.count != 0) ? size_text : "-", 10, 0);
            append_padded(line, "-", 10, 0);
        }

        // The label, cut at a character boundary to fit its column
        uint32_t length = 0;

        while (volume->label[length] != '\0' && length < 12)
        {
            length++;
        }

        while (length > 0 && volume->label[length] != '\0' && ((uint8_t) volume->label[length] & 0xC0) == 0x80)
        {
            length--;
        }

        memory_copy((uint8_t *) volume->label, (uint8_t *) label, length);
        label[length] = '\0';
        append_padded(line, (length > 0) ? label : "-", 13, 0);

        describe_place(volume, where);
        append_text(line, where);

        if (!pager_println(line, OUTPUT_COLOR) || !print_volume_notes(volume, result))
        {
            return;
        }
    }

    struct vfs_volume * current = vfs_current_drive();

    if (current != NULL)
    {
        char drive[4] = { current->letter, ':', '\0', '\0' };

        line[0] = '\0';
        append_text(line, "Current drive: ");
        append_text(line, drive);
        pager_println(line, OUTPUT_COLOR);
    }
}
