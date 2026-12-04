/* DESCRIPTION: E93 RAM Disk Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef RAMDISK_H
#define RAMDISK_H

#include <stdint.h>

#include "../kernel/multiboot.h"
#include "../libc/boolean.h"

// The writable RAM disk: a disk image (a FAT volume without a partition
// table, /boot/ramdisk.img on the CD and on E93.img) that the boot loader
// loads as a module of this name in the RAM disk entries of grub.cfg. It
// is read and written in its memory, so what is written to it is lost when
// the computer is turned off or restarted. Without the module there is no
// RAM disk.
#define RAMDISK_FILE_NAME "RAMDISK.IMG"

// Finds the module and keeps the kernel heap from giving its memory.
// Called at startup, before the first kmalloc() and before the first BIOS
// call, as app_loader_find_shell() is. Returns FALSE without the module.
boolean ramdisk_find(const struct multiboot_info * info);

// The size of the RAM disk in bytes (whole sectors), 0 without it
uint32_t ramdisk_size(void);

// Registers the RAM disk as a block device (block.h) and returns its
// number, or BLOCK_NO_DEVICE without a RAM disk
uint8_t ramdisk_register(void);

#endif
