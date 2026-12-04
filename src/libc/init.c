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
    // E93 requires an MDA, CGA, EGA, MCGA or VGA compatible video card
    static const char * found[] = {
        [VIDEO_TYPE_VGA] = "Found a VGA compatible video card.",
        [VIDEO_TYPE_MDA] = "Found an MDA compatible video card.",
        [VIDEO_TYPE_VGA_MONO] = "Found a VGA compatible video card with a monochrome display.",
        [VIDEO_TYPE_EGA] = "Found an EGA compatible video card.",
        [VIDEO_TYPE_EGA_MONO] = "Found an EGA compatible video card with a monochrome display.",
        [VIDEO_TYPE_CGA] = "Found a CGA compatible video card.",
        [VIDEO_TYPE_MCGA] = "Found an MCGA compatible video card.",
        [VIDEO_TYPE_MCGA_MONO] = "Found an MCGA compatible video card with a monochrome display.",
        [VIDEO_TYPE_HERCULES] = "Found a Hercules compatible video card.",
        [VIDEO_TYPE_HERCULES_INCOLOR] = "Found a Hercules InColor compatible video card.",
        [VIDEO_TYPE_OLIVETTI] = "Found an Olivetti compatible video card.",
    };
    enum video_types video_type = get_video_type();

    if (video_type == VIDEO_TYPE_UNKNOWN)
    {
        println("E93 requires an MDA, CGA, EGA, MCGA or VGA compatible video card!", ERROR_COLOR);
        println("Halting the CPU...", ERROR_COLOR);
        halt();
    }

    println((char *) found[video_type], OUTPUT_COLOR);

    isr_install();
    usermode_init();
    irq_install();
    cpu_init();
    ide_init();
    file_system_init();

    // Without a Sound Blaster 16, AUDIODEVS says so
    sb16_init();
}
