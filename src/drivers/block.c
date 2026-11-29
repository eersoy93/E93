/* DESCRIPTION: E93 Block Device Layer Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "block.h"

#include <stddef.h>

// One cached sector. age is the value of cache_clock when it was last used,
// so the entry with the smallest age is the one to reuse.
struct cache_entry
{
    uint8_t valid;
    uint8_t device;
    uint64_t lba;
    uint32_t age;
    uint8_t data[BLOCK_SECTOR_SIZE];
};

static struct block_device devices[BLOCK_MAX_DEVICES];
static uint8_t device_count = 0;

static struct cache_entry cache[BLOCK_CACHE_SECTORS];
static uint32_t cache_clock = 0;

static void copy_bytes(void * destination, const void * source, uint32_t count)
{
    uint8_t * to = (uint8_t *) destination;
    const uint8_t * from = (const uint8_t *) source;

    for (uint32_t i = 0; i < count; i++)
    {
        to[i] = from[i];
    }
}

uint8_t block_register(const struct block_device * device)
{
    if (device_count >= BLOCK_MAX_DEVICES || device->operations == NULL || device->sector_size == 0)
    {
        return BLOCK_NO_DEVICE;
    }

    uint8_t number = device_count++;

    copy_bytes(&devices[number], device, sizeof(struct block_device));
    devices[number].used = 1;
    devices[number].media_generation = 0;
    devices[number].name[BLOCK_NAME_SIZE - 1] = '\0';

    if (devices[number].max_transfer == 0)
    {
        devices[number].max_transfer = 1;
    }

    return number;
}

void block_reset(void)
{
    for (uint8_t i = 0; i < BLOCK_MAX_DEVICES; i++)
    {
        devices[i].used = 0;
    }

    device_count = 0;
    block_cache_flush();
}

uint8_t block_device_count(void)
{
    return device_count;
}

struct block_device * block_get(uint8_t number)
{
    if (number >= device_count || !devices[number].used)
    {
        return NULL;
    }

    return &devices[number];
}

void block_cache_flush(void)
{
    for (uint32_t i = 0; i < BLOCK_CACHE_SECTORS; i++)
    {
        cache[i].valid = 0;
    }
}

void block_media_changed(uint8_t number)
{
    for (uint32_t i = 0; i < BLOCK_CACHE_SECTORS; i++)
    {
        if (cache[i].device == number)
        {
            cache[i].valid = 0;
        }
    }

    if (number < device_count)
    {
        devices[number].media_generation++;
    }
}

// The errors that mean another medium, or none, is in the drive now
static uint8_t check_media_result(uint8_t number, uint8_t result)
{
    if (result == BLOCK_ERROR_MEDIA_CHANGED || result == BLOCK_ERROR_NO_MEDIUM)
    {
        block_media_changed(number);
    }

    return result;
}

// Checks that the device exists and that count sectors from lba are on it
static uint8_t check_range(uint8_t number, uint64_t lba, uint32_t count, struct block_device ** found)
{
    struct block_device * device = block_get(number);

    if (device == NULL)
    {
        return BLOCK_ERROR_NO_DEVICE;
    }

    if (lba >= device->sector_count || count > device->sector_count - lba)
    {
        return BLOCK_ERROR_RANGE;
    }

    *found = device;
    return BLOCK_OK;
}

uint8_t block_read(uint8_t number, uint64_t lba, uint32_t count, void * buffer)
{
    struct block_device * device = NULL;
    uint8_t result = check_range(number, lba, count, &device);

    if (result != BLOCK_OK)
    {
        return result;
    }

    uint8_t * to = (uint8_t *) buffer;

    while (count > 0)
    {
        uint32_t part = (count > device->max_transfer) ? device->max_transfer : count;

        result = device->operations->read(device, lba, part, to);

        if (result != BLOCK_OK)
        {
            return check_media_result(number, result);
        }

        lba += part;
        count -= part;
        to += part * device->sector_size;
    }

    return BLOCK_OK;
}

// Puts the new data of written sectors into the cache entries that have them
static void update_cache(uint8_t number, uint64_t lba, uint32_t count, const uint8_t * data)
{
    for (uint32_t i = 0; i < BLOCK_CACHE_SECTORS; i++)
    {
        if (cache[i].valid && cache[i].device == number && cache[i].lba >= lba && cache[i].lba - lba < count)
        {
            copy_bytes(cache[i].data, data + (uint32_t) (cache[i].lba - lba) * BLOCK_SECTOR_SIZE,
                       BLOCK_SECTOR_SIZE);
        }
    }
}

// Drops the cache entries of sectors whose write failed: the device may
// have written some of them
static void drop_cache(uint8_t number, uint64_t lba, uint32_t count)
{
    for (uint32_t i = 0; i < BLOCK_CACHE_SECTORS; i++)
    {
        if (cache[i].valid && cache[i].device == number && cache[i].lba >= lba && cache[i].lba - lba < count)
        {
            cache[i].valid = 0;
        }
    }
}

uint8_t block_write(uint8_t number, uint64_t lba, uint32_t count, const void * buffer)
{
    struct block_device * device = NULL;
    uint8_t result = check_range(number, lba, count, &device);

    if (result != BLOCK_OK)
    {
        return result;
    }

    if ((device->flags & BLOCK_FLAG_READ_ONLY) || device->operations->write == NULL)
    {
        return BLOCK_ERROR_READ_ONLY;
    }

    const uint8_t * from = (const uint8_t *) buffer;

    while (count > 0)
    {
        uint32_t part = (count > device->max_transfer) ? device->max_transfer : count;

        result = device->operations->write(device, lba, part, from);

        if (result != BLOCK_OK)
        {
            drop_cache(number, lba, part);
            return check_media_result(number, result);
        }

        if (device->sector_size == BLOCK_SECTOR_SIZE)
        {
            update_cache(number, lba, part, from);
        }

        lba += part;
        count -= part;
        from += part * device->sector_size;
    }

    return BLOCK_OK;
}

uint8_t block_read_sector(uint8_t number, uint64_t lba, void * buffer)
{
    struct block_device * device = NULL;
    uint8_t result = check_range(number, lba, 1, &device);

    if (result != BLOCK_OK)
    {
        return result;
    }

    if (device->sector_size != BLOCK_SECTOR_SIZE)
    {
        return BLOCK_ERROR_UNSUPPORTED;
    }

    cache_clock++;

    struct cache_entry * oldest = &cache[0];

    for (uint32_t i = 0; i < BLOCK_CACHE_SECTORS; i++)
    {
        struct cache_entry * entry = &cache[i];

        if (entry->valid && entry->device == number && entry->lba == lba)
        {
            entry->age = cache_clock;
            copy_bytes(buffer, entry->data, BLOCK_SECTOR_SIZE);
            return BLOCK_OK;
        }

        if (!entry->valid || (oldest->valid && entry->age < oldest->age))
        {
            oldest = entry;
        }
    }

    oldest->valid = 0;
    result = device->operations->read(device, lba, 1, oldest->data);

    if (result != BLOCK_OK)
    {
        return check_media_result(number, result);
    }

    oldest->valid = 1;
    oldest->device = number;
    oldest->lba = lba;
    oldest->age = cache_clock;
    copy_bytes(buffer, oldest->data, BLOCK_SECTOR_SIZE);

    return BLOCK_OK;
}

uint8_t block_write_sector(uint8_t number, uint64_t lba, const void * buffer)
{
    struct block_device * device = block_get(number);

    if (device != NULL && device->sector_size != BLOCK_SECTOR_SIZE)
    {
        return BLOCK_ERROR_UNSUPPORTED;
    }

    return block_write(number, lba, 1, buffer);
}

uint8_t block_check_medium(uint8_t number)
{
    struct block_device * device = block_get(number);

    if (device == NULL)
    {
        return BLOCK_ERROR_NO_DEVICE;
    }

    if (device->operations->check_medium == NULL)
    {
        return BLOCK_OK;
    }

    return check_media_result(number, device->operations->check_medium(device));
}

const char * block_error_string(uint8_t result)
{
    switch (result)
    {
        case BLOCK_OK:
            return "Success";
        case BLOCK_ERROR_NO_DEVICE:
            return "No such device";
        case BLOCK_ERROR_NO_MEDIUM:
            return "No medium in the drive";
        case BLOCK_ERROR_MEDIA_CHANGED:
            return "The medium was changed";
        case BLOCK_ERROR_RANGE:
            return "Sector out of range";
        case BLOCK_ERROR_IO:
            return "I/O error";
        case BLOCK_ERROR_READ_ONLY:
            return "Write-protected";
        case BLOCK_ERROR_TIMEOUT:
            return "The device does not answer";
        case BLOCK_ERROR_UNSUPPORTED:
            return "Not supported by the device";
        default:
            return "Unknown error";
    }
}
