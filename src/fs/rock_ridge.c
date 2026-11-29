/* DESCRIPTION: E93 Rock Ridge (SUSP and RRIP) Decoder Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "rock_ridge.h"

#include "fs_bytes.h"

// Flags of NM, of SL and of the components of SL
#define FLAG_CONTINUE  0x01
#define FLAG_CURRENT   0x02
#define FLAG_PARENT    0x04
#define FLAG_ROOT      0x08

// Flags of TF: the times that it has, in this order
#define TF_CREATION    0x01
#define TF_MODIFY      0x02
#define TF_LONG_FORM   0x80

void rr_reset(struct rr_info * info)
{
    info->found = 0;
    info->mode = 0;
    info->name_length = 0;
    info->name[0] = '\0';
    info->link_length = 0;
    info->link_joins = 0;
    info->link[0] = '\0';
}

static uint8_t is_signature(const uint8_t * entry, char first, char second)
{
    return entry[0] == (uint8_t) first && entry[1] == (uint8_t) second;
}

static void add_to_link(struct rr_info * info, const char * text, uint32_t length)
{
    for (uint32_t i = 0; i < length && info->link_length + 1 < RR_LINK_SIZE; i++)
    {
        info->link[info->link_length++] = text[i];
    }

    info->link[info->link_length] = '\0';
}

// The component records of an SL entry: flags, length and content
static void parse_link(const uint8_t * data, uint32_t length, struct rr_info * info)
{
    uint32_t at = 0;

    while (at + 2 <= length && at + 2 + data[at + 1] <= length)
    {
        uint8_t flags = data[at];
        uint32_t size = data[at + 1];
        uint8_t separator = !info->link_joins && info->link_length > 0 &&
                            info->link[info->link_length - 1] != '/';

        if (separator)
        {
            add_to_link(info, "/", 1);
        }

        if (flags & FLAG_ROOT)
        {
            add_to_link(info, "/", 1);
        }
        else if (flags & FLAG_CURRENT)
        {
            add_to_link(info, ".", 1);
        }
        else if (flags & FLAG_PARENT)
        {
            add_to_link(info, "..", 2);
        }
        else
        {
            add_to_link(info, (const char *) data + at + 2, size);
        }

        info->link_joins = (flags & FLAG_CONTINUE) != 0;
        at += 2 + size;
    }
}

static void parse_time(const uint8_t * entry, uint32_t length, struct rr_info * info)
{
    uint8_t flags = entry[4];
    uint32_t size = (flags & TF_LONG_FORM) ? 17 : 7;
    uint32_t at = 5 + ((flags & TF_CREATION) ? size : 0);

    if (!(flags & TF_MODIFY) || at + size > length)
    {
        return;
    }

    const uint8_t * time = entry + at;

    if (flags & TF_LONG_FORM)
    {
        // "YYYYMMDDHHMMSS" in digits
        uint32_t values[6] = { 0 };
        static const uint8_t ends[6] = { 4, 6, 8, 10, 12, 14 };
        uint32_t digit = 0;

        for (uint32_t i = 0; i < 6; i++)
        {
            for (; digit < ends[i]; digit++)
            {
                if (time[digit] < '0' || time[digit] > '9')
                {
                    return;
                }

                values[i] = values[i] * 10 + (time[digit] - '0');
            }
        }

        if (values[0] < 1900 || values[0] > 1900 + 255)
        {
            return;
        }

        info->time[0] = (uint8_t) (values[0] - 1900);

        for (uint32_t i = 1; i < 6; i++)
        {
            info->time[i] = (uint8_t) values[i];
        }
    }
    else
    {
        fs_copy(info->time, time, 6);
    }

    info->found |= RR_FOUND_TIME;
}

void rr_parse(const uint8_t * area, uint32_t length, struct rr_info * info)
{
    uint32_t at = 0;

    info->found &= (uint8_t) ~RR_FOUND_CONTINUATION;

    // Each entry has a signature of 2 bytes, its length and its version
    while (at + 4 <= length)
    {
        const uint8_t * entry = area + at;
        uint32_t size = entry[2];

        if (size < 4 || at + size > length)
        {
            return;
        }

        // Numbers are in both byte orders; the little-endian one is read
        if (is_signature(entry, 'S', 'T'))
        {
            return;
        }
        else if (is_signature(entry, 'C', 'E') && size >= 28)
        {
            info->continuation_block = fs_get32(entry + 4);
            info->continuation_offset = fs_get32(entry + 12);
            info->continuation_length = fs_get32(entry + 20);
            info->found |= RR_FOUND_CONTINUATION;
        }
        else if (is_signature(entry, 'N', 'M') && size >= 5)
        {
            // "." and ".." are named by their records
            if (!(entry[4] & (FLAG_CURRENT | FLAG_PARENT)))
            {
                for (uint32_t i = 5; i < size && info->name_length + 1 < RR_NAME_SIZE; i++)
                {
                    info->name[info->name_length++] = (char) entry[i];
                }

                info->name[info->name_length] = '\0';
                info->found |= RR_FOUND_NAME;
            }
        }
        else if (is_signature(entry, 'P', 'X') && size >= 12)
        {
            info->mode = fs_get32(entry + 4);
            info->found |= RR_FOUND_MODE;
        }
        else if (is_signature(entry, 'S', 'L') && size >= 5)
        {
            parse_link(entry + 5, size - 5, info);
            info->found |= RR_FOUND_LINK;
        }
        else if (is_signature(entry, 'T', 'F') && size >= 5)
        {
            parse_time(entry, size, info);
        }
        else if (is_signature(entry, 'C', 'L') && size >= 12)
        {
            info->child = fs_get32(entry + 4);
            info->found |= RR_FOUND_CHILD;
        }
        else if (is_signature(entry, 'P', 'L') && size >= 12)
        {
            info->parent = fs_get32(entry + 4);
            info->found |= RR_FOUND_PARENT;
        }
        else if (is_signature(entry, 'R', 'E'))
        {
            info->found |= RR_FOUND_RELOCATED;
        }

        // PD (padding), ER, ES, RR, PN, SF and unknown entries are skipped
        at += size;
    }
}

uint8_t rr_find_sp(const uint8_t * area, uint32_t length, uint8_t * skip)
{
    // "SP", length 7, version 1, the check bytes BEh EFh and the skip count
    if (length < 7 || !is_signature(area, 'S', 'P') || area[2] < 7 || area[4] != 0xBE || area[5] != 0xEF)
    {
        return 0;
    }

    *skip = area[6];
    return 1;
}
