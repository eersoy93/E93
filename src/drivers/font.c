/* DESCRIPTION: E93 Font Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "font.h"

#include <stdint.h>

// Returns the index of the code point in the sorted list, or count if the
// list does not have it
static uint32_t find_codepoint(const uint32_t * codepoints, uint32_t count, uint32_t codepoint)
{
    uint32_t low = 0;
    uint32_t high = count;

    while (low < high)
    {
        uint32_t middle = low + (high - low) / 2;

        if (codepoints[middle] == codepoint)
        {
            return middle;
        }

        if (codepoints[middle] < codepoint)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }

    return count;
}

const uint8_t * font_unicode_glyph(uint32_t codepoint, uint8_t height)
{
    const uint32_t * codepoints = font_unicode_16_codepoints;
    const uint8_t * glyphs = font_unicode_16_glyphs;
    uint32_t count = font_unicode_16_count;

    if (height == 8)
    {
        codepoints = font_unicode_8_codepoints;
        glyphs = font_unicode_8_glyphs;
        count = font_unicode_8_count;
    }

    uint32_t index = find_codepoint(codepoints, count, codepoint);

    if (index == count)
    {
        index = find_codepoint(codepoints, count, FONT_MISSING_CHARACTER);
    }

    return &glyphs[index * height];
}

uint8_t font_unicode_to_cp437(uint32_t codepoint)
{
    // ASCII, and the control characters that the VGA shows as symbols
    if (codepoint < 0x80)
    {
        return (uint8_t) codepoint;
    }

    uint32_t index = find_codepoint(font_cp437_codepoints, font_cp437_count, codepoint);

    if (index == font_cp437_count)
    {
        return FONT_MISSING_CHARACTER;
    }

    return font_cp437_bytes[index];
}
