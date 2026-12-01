/* DESCRIPTION: E93 User-Mode Program Linker Script
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

/* The shell and the applications are linked at address 0: the kernel
   loads them at the start of their own memory, where their segments
   start (kernel/app_elf.h). */

ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5);      /* Read and execute */
    data PT_LOAD FLAGS(6);      /* Read and write */
}

SECTIONS
{
    . = 0;

    .text : {
        *(.text.start)
        *(.text .text.*)
        *(.rodata .rodata.*)
    } :text

    . = ALIGN(16);
    .data : {
        *(.data .data.*)
    } :data

    .bss ALIGN(16) : {
        *(.bss .bss.*)
        *(COMMON)
    } :data

    /DISCARD/ : {
        *(.comment)
        *(.note .note.*)
        *(.eh_frame .eh_frame_hdr)
    }
}
