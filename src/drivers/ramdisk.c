/* DESCRIPTION: E93 RAM Disk Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "ramdisk.h"

#include <stddef.h>

#include "block.h"
#include "../kernel/boot_module.h"
#include "../libc/memory.h"

// The memory of the disk image (NULL without it) and its sectors
static uint8_t * ramdisk_memory = NULL;
static uint32_t ramdisk_sectors = 0;

boolean ramdisk_find(const struct multiboot_info * info)
{
    const struct multiboot_module * module = boot_module_find(info, RAMDISK_FILE_NAME);

    if (module == NULL || (module->end - module->start) < BLOCK_SECTOR_SIZE)
    {
        return FALSE;
    }

    ramdisk_memory = (uint8_t *) (uintptr_t) module->start;
    ramdisk_sectors = (module->end - module->start) / BLOCK_SECTOR_SIZE;

    // The heap must not give the memory of the disk
    memory_reserve_until(module->end);

    return TRUE;
}

uint32_t ramdisk_size(void)
{
    return ramdisk_sectors * BLOCK_SECTOR_SIZE;
}

// The block layer has checked that the sectors are on the disk
static uint8_t ramdisk_read(struct block_device * device, uint64_t lba, uint32_t count, void * buffer)
{
    (void) device;

    memory_copy(ramdisk_memory + (uint32_t) lba * BLOCK_SECTOR_SIZE, (uint8_t *) buffer, count * BLOCK_SECTOR_SIZE);
    return BLOCK_OK;
}

static uint8_t ramdisk_write(struct block_device * device, uint64_t lba, uint32_t count, const void * buffer)
{
    (void) device;

    memory_copy((uint8_t *) buffer, ramdisk_memory + (uint32_t) lba * BLOCK_SECTOR_SIZE, count * BLOCK_SECTOR_SIZE);
    return BLOCK_OK;
}

static const struct block_operations ramdisk_operations = {
    .read = ramdisk_read,
    .write = ramdisk_write,
    .check_medium = NULL,
};

uint8_t ramdisk_register(void)
{
    if (ramdisk_memory == NULL)
    {
        return BLOCK_NO_DEVICE;
    }

    struct block_device device = { 0 };
    const char * name = "RAM disk";

    device.kind = BLOCK_KIND_RAM;
    device.flags = BLOCK_FLAG_NO_PARTITIONS;
    device.sector_size = BLOCK_SECTOR_SIZE;
    device.sector_count = ramdisk_sectors;
    device.max_transfer = 128;
    device.operations = &ramdisk_operations;

    for (uint32_t i = 0; name[i] != '\0'; i++)
    {
        device.name[i] = name[i];
    }

    return block_register(&device);
}
