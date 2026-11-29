/* DESCRIPTION: E93 C Library Shell Init Function Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "init.h"

#include "../cpu/cpu.h"
#include "../cpu/isr.h"
#include "../drivers/ide.h"
#include "ending.h"
#include "file_libc.h"
#include "io.h"
#include "video.h"

void init(void)
{
    // E93 requires at least a VGA compatible video card
    if (get_video_type() == VIDEO_TYPE_VGA)
    {
        println("Your video card is VGA compatible!", OUTPUT_COLOR);
    }
    else
    {
        println("E93 requires a VGA compatible video card!", ERROR_COLOR);
        end();
    }

    isr_install();
    irq_install();
    cpu_init();
    ide_init();
    file_system_init();
}
