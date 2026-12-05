/* DESCRIPTION: E93 Kernel Main Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "kernel_main.h"

#include <stddef.h>

#include "app_loader.h"
#include "../cpu/halt.h"
#include "../drivers/display.h"
#include "../drivers/mouse.h"
#include "../drivers/ramdisk.h"
#include "../drivers/screen.h"
#include "../drivers/serial.h"
#include "../drivers/vga.h"
#include "../libc/boolean.h"
#include "../libc/init.h"
#include "../libc/io.h"
#include "../libc/mem_libc.h"
#include "../libc/string.h"
#include "../libc/vidmode_libc.h"
#include "../libc/video.h"

void kernel_main(uint32_t magic, struct multiboot_info * mb_info)
{
    // Without the magic number, mb_info is not the Multiboot information
    if (magic != MULTIBOOT_LOADER_MAGIC)
    {
        cls();
        println("Invalid magic number!", ERROR_COLOR);

        halt();
    }

    // The memory information is in GRUB's memory, so it is read first
    uint32_t map_address = 0;
    uint32_t map_length = 0;

    if (mb_info->flags & MULTIBOOT_HAS_MEMORY_MAP)
    {
        map_address = mb_info->memory_map_address;
        map_length = mb_info->memory_map_length;
    }

    memory_init(map_address, map_length, (mb_info->flags & MULTIBOOT_HAS_MEMORY) != 0, mb_info->mem_lower,
                mb_info->mem_upper);

    // The shell's ELF file is a module, which the heap must not give
    boolean shell_found = app_loader_find_shell(mb_info);

    // So is the disk image of the RAM disk, in the RAM disk entries
    ramdisk_find(mb_info);

    cls();

    if (!shell_found)
    {
        println("The boot loader did not load the shell (" SHELL_FILE_PATH ") as a module.", ERROR_COLOR);

        halt();
    }

    uint32_t win_mode = 0;

    if (!(mb_info->flags & MULTIBOOT_HAS_COMMAND))
    {
        println("Multiboot command line is not available!", ERROR_COLOR);

        halt();
    }

    char * cmdline = (char *) (uintptr_t) mb_info->command_line;
    char * win_mode_parameter = "win_mode=";
    char * win_mode_str = strstr(cmdline, win_mode_parameter);

    if (win_mode_str != NULL)
    {
        win_mode_str += strlen(win_mode_parameter);
        win_mode = atoi(win_mode_str);
    }
    else
    {
        println("Mode parameter not found in command line!", ERROR_COLOR);

        halt();
    }

    // The video mode is optional; without it E93 uses 80x25 text. Its
    // parameter is video_mode=N, or vga_mode=N, the older name. It is
    // read before display_init(), whose BIOS calls use low memory.
    int video_mode = -1;
    uint8_t video_mode_valid = TRUE;
    char * video_mode_parameter = "video_mode=";
    char * video_mode_str = strstr(cmdline, video_mode_parameter);

    if (video_mode_str == NULL)
    {
        video_mode_parameter = "vga_mode=";
        video_mode_str = strstr(cmdline, video_mode_parameter);
    }

    if (video_mode_str != NULL)
    {
        video_mode = parse_video_mode_number(video_mode_str + strlen(video_mode_parameter));
        video_mode_valid = (video_mode >= 0);
    }

    // mono=1 takes the display for a monochrome one
    if (strstr(cmdline, "mono=1") != NULL)
    {
        video_force_mono();
    }

    // Without a video card that E93 supports the BIOS text mode is kept;
    // init() stops E93 then
    enum video_types video_type = get_video_type();
    uint8_t video_device = video_type_device(video_type);
    uint8_t video_mode_set = TRUE;

    if (video_device != VIDEO_DEVICE_COUNT)
    {
        display_init(video_device, video_type == VIDEO_TYPE_VGA_MONO || video_type == VIDEO_TYPE_EGA_MONO ||
                                       video_type == VIDEO_TYPE_MCGA_MONO || video_type == VIDEO_TYPE_MDA ||
                                       video_type == VIDEO_TYPE_HERCULES);

        // The 80x25 text entry of the GRUB menu starts in the default mode:
        // monochrome text on a monochrome display (other modes are shown
        // in grays), and the 80x25 text mode of the cards without a VGA
        if (video_mode == VGA_MODE_DEFAULT)
        {
            video_mode = display_default_mode();
        }

        if (display_find_mode(video_mode) == NULL)
        {
            video_mode_valid = (video_mode_str == NULL);
            video_mode = display_default_mode();
        }

        video_mode_set = screen_set_mode((uint16_t) video_mode);
    }

    // The serial ports are looked for after the video devices, whose
    // ports may overlap with them. The serial console (console=comN or
    // console=comN,baud) shows what is on the screen from here on.
    serial_init();

    char * console_parameter = "console=";
    char * console_str = strstr(cmdline, console_parameter);
    uint8_t console_result = SERIAL_CONSOLE_OK;

    if (console_str != NULL)
    {
        console_result = serial_console_start(console_str + strlen(console_parameter));

        if (console_result == SERIAL_CONSOLE_OK)
        {
            screen_mirror_serial();
        }
    }

    if (console_result == SERIAL_CONSOLE_BAD)
    {
        println("Unknown serial console in command line (console=comN or comN,baud).", WARNING_COLOR);
    }
    else if (console_result == SERIAL_CONSOLE_NO_PORT)
    {
        println("The serial port of the serial console was not found.", WARNING_COLOR);
    }

    // mouse=comN or mouse=comN,protocol names a serial mouse, which is
    // started with the interrupts (irq_install())
    char * mouse_parameter = "mouse=";
    char * mouse_str = strstr(cmdline, mouse_parameter);

    if (mouse_str != NULL && !mouse_set_parameter(mouse_str + strlen(mouse_parameter)))
    {
        println("Unknown mouse in command line (mouse=comN or comN,protocol).", WARNING_COLOR);
    }

    if (!video_mode_valid)
    {
        println("Unknown video mode in command line, using 80x25 text.", WARNING_COLOR);
    }
    else if (!video_mode_set)
    {
        println("The BIOS could not set the video mode, using 80x25 text.", WARNING_COLOR);
    }

    if (win_mode == 0)
    {
        init();

        // The shell runs in user mode from here on
        app_loader_start_shell();
    }
    else
    {
        init();

        println("The Windows mode is not implemented yet.", ERROR_COLOR);

        halt();
    }
}
