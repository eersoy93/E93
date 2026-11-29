/* DESCRIPTION: E93 C Library IDE Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef IDE_LIBC_H
#define IDE_LIBC_H

#include <stdint.h>

#include "../drivers/ide.h"

// Returns a copy of the device slot (IDEDevices[] in drivers/ide.h)
struct ide_device get_ide_device_information(uint8_t device_number);

// The IDEDEVS command: lists the IDE devices with their position, kind,
// model and size. With /V, also the channel, the controller and what their
// IDENTIFY data tells (see drivers/ata_identify.h).
void list_ide_devices(char * arguments);

#endif
