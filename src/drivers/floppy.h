/* DESCRIPTION: E93 Floppy Disk Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FLOPPY_H
#define FLOPPY_H

#include <stdint.h>

#include "../libc/boolean.h"

// The driver of the floppy disk controller at 3F0h (IRQ 6, ISA DMA
// channel 2), for an NEC 765 compatible controller or an 82077AA and its
// successors. It registers the drives that the CMOS lists as the block
// devices "Floppy A" and "Floppy B" (drivers/block.h), which get the
// drive letters A: and B: whether a disk is in them or not. See README.md
// for what it does with the media.

// The results of floppy_init()
#define FLOPPY_INIT_OK              0
#define FLOPPY_INIT_NO_CONTROLLER   1   // Nothing answers at 3F0h
#define FLOPPY_INIT_NO_DRIVES       2   // The CMOS lists no floppy drives
#define FLOPPY_INIT_NO_DMA_BUFFER   3   // No buffer that ISA DMA can reach
#define FLOPPY_INIT_NOT_ANSWERING   4   // The controller does not finish its reset

// Finds the controller and the drives, resets the controller and
// registers the drives. It does not start a motor, so it is quick with or
// without disks. Call it after the interrupts are on and before
// vfs_init(). It does not print.
uint8_t floppy_init(void);

// The type of the drive (0 for A:, 1 for B:), such as "1.44 MB 3.5\"", or
// NULL without one
const char * floppy_drive_name(uint32_t drive);

#endif
