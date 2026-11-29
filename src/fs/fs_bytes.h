/* DESCRIPTION: E93 File System Byte Access Helpers Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FS_BYTES_H
#define FS_BYTES_H

#include <stdint.h>

// On-disk structures are read and written byte by byte, so that they do
// not depend on the alignment and the byte order of the CPU

static inline uint16_t fs_get16(const uint8_t * p)
{
    return (uint16_t) (p[0] | (p[1] << 8));
}

static inline uint32_t fs_get32(const uint8_t * p)
{
    return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24);
}

static inline uint64_t fs_get64(const uint8_t * p)
{
    return (uint64_t) fs_get32(p) | ((uint64_t) fs_get32(p + 4) << 32);
}

static inline uint32_t fs_get32_be(const uint8_t * p)
{
    return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | (uint32_t) p[3];
}

static inline void fs_put16(uint8_t * p, uint16_t value)
{
    p[0] = (uint8_t) value;
    p[1] = (uint8_t) (value >> 8);
}

static inline void fs_put32(uint8_t * p, uint32_t value)
{
    p[0] = (uint8_t) value;
    p[1] = (uint8_t) (value >> 8);
    p[2] = (uint8_t) (value >> 16);
    p[3] = (uint8_t) (value >> 24);
}

static inline void fs_put64(uint8_t * p, uint64_t value)
{
    fs_put32(p, (uint32_t) value);
    fs_put32(p + 4, (uint32_t) (value >> 32));
}

static inline void fs_copy(void * destination, const void * source, uint32_t count)
{
    uint8_t * to = (uint8_t *) destination;
    const uint8_t * from = (const uint8_t *) source;

    for (uint32_t i = 0; i < count; i++)
    {
        to[i] = from[i];
    }
}

static inline void fs_fill(void * destination, uint8_t value, uint32_t count)
{
    uint8_t * to = (uint8_t *) destination;

    for (uint32_t i = 0; i < count; i++)
    {
        to[i] = value;
    }
}

static inline uint8_t fs_equal(const void * a, const void * b, uint32_t count)
{
    const uint8_t * x = (const uint8_t *) a;
    const uint8_t * y = (const uint8_t *) b;

    for (uint32_t i = 0; i < count; i++)
    {
        if (x[i] != y[i])
        {
            return 0;
        }
    }

    return 1;
}

// Returns n if value is 2 to the power of n, or 0xFF if it is not a power of 2
static inline uint8_t fs_log2(uint32_t value)
{
    for (uint8_t n = 0; n < 32; n++)
    {
        if (value == ((uint32_t) 1 << n))
        {
            return n;
        }
    }

    return 0xFF;
}

#endif
