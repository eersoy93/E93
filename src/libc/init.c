/* DESCRIPTION: E93 C Library Shell Init Function Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "init.h"

#include "../cpu/cpu.h"
#include "../cpu/halt.h"
#include "../cpu/isr.h"
#include "../cpu/usermode.h"
#include "../drivers/ide.h"
#include "../drivers/sb16.h"
#include "file_libc.h"
#include "io.h"
#include "video.h"

void init(void)
{
    // E93 requires at least a VGA compatible video card; a monochrome
    // display is fine
    enum video_types video_type = get_video_type();

    if (video_type == VIDEO_TYPE_VGA)
    {
        println("Your video card is VGA compatible!", OUTPUT_COLOR);
    }
    else if (video_type == VIDEO_TYPE_VGA_MONO)
    {
        println("Your video card is VGA compatible, with a monochrome display!", OUTPUT_COLOR);
    }
    else
    {
        println("E93 requires a VGA compatible video card!", ERROR_COLOR);
        println("Halting the CPU...", ERROR_COLOR);
        halt();
    }

    isr_install();
    usermode_init();
    irq_install();
    cpu_init();
    ide_init();
    file_system_init();

    // Without a Sound Blaster 16, AUDIODEVS says so
    sb16_init();
}
