/* DESCRIPTION: E93 File Name Character Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "fs_name.h"

#include "../libc/utf8.h"

// The characters of the bytes 80h-FFh of code page 437
static const uint16_t cp437_high[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

uint16_t fs_cp437_to_unicode(uint8_t byte)
{
    return (byte < 0x80) ? byte : cp437_high[byte - 0x80];
}

uint8_t fs_unicode_to_cp437(uint16_t character)
{
    if (character < 0x80)
    {
        return (uint8_t) character;
    }

    for (uint32_t i = 0; i < 128; i++)
    {
        if (cp437_high[i] == character)
        {
            return (uint8_t) (0x80 + i);
        }
    }

    return 0;
}

uint32_t fs_utf8_to_utf16(const char * text, uint32_t length, uint16_t * units, uint32_t max_units)
{
    struct utf8_decoder decoder;
    uint32_t count = 0;

    utf8_decoder_reset(&decoder);

    for (uint32_t i = 0; i < length; i++)
    {
        uint32_t output[2];
        uint8_t byte = (uint8_t) text[i];

        if (byte == 0)
        {
            return FS_INVALID_UNITS;
        }

        uint8_t produced = utf8_decode_byte(&decoder, byte, output);

        for (uint8_t j = 0; j < produced; j++)
        {
            uint32_t codepoint = output[j];

            if (codepoint == UTF8_REPLACEMENT_CHARACTER)
            {
                // Bytes that are not UTF-8 (U+FFFD typed as itself is
                // refused too: names do not need it)
                return FS_INVALID_UNITS;
            }

            if (codepoint >= 0x10000)
            {
                if (count + 2 > max_units)
                {
                    return FS_INVALID_UNITS;
                }

                codepoint -= 0x10000;
                units[count++] = (uint16_t) (0xD800 + (codepoint >> 10));
                units[count++] = (uint16_t) (0xDC00 + (codepoint & 0x3FF));
            }
            else
            {
                if (count + 1 > max_units)
                {
                    return FS_INVALID_UNITS;
                }

                units[count++] = (uint16_t) codepoint;
            }
        }
    }

    // A character that the text ends in the middle of
    if (decoder.remaining != 0)
    {
        return FS_INVALID_UNITS;
    }

    return count;
}

uint8_t fs_utf8_append(char * text, uint32_t size, uint32_t * length, uint32_t codepoint)
{
    uint8_t bytes[4];
    uint32_t count = 0;

    if (codepoint < 0x80)
    {
        bytes[count++] = (uint8_t) codepoint;
    }
    else if (codepoint < 0x800)
    {
        bytes[count++] = (uint8_t) (0xC0 | (codepoint >> 6));
        bytes[count++] = (uint8_t) (0x80 | (codepoint & 0x3F));
    }
    else if (codepoint < 0x10000)
    {
        bytes[count++] = (uint8_t) (0xE0 | (codepoint >> 12));
        bytes[count++] = (uint8_t) (0x80 | ((codepoint >> 6) & 0x3F));
        bytes[count++] = (uint8_t) (0x80 | (codepoint & 0x3F));
    }
    else
    {
        bytes[count++] = (uint8_t) (0xF0 | (codepoint >> 18));
        bytes[count++] = (uint8_t) (0x80 | ((codepoint >> 12) & 0x3F));
        bytes[count++] = (uint8_t) (0x80 | ((codepoint >> 6) & 0x3F));
        bytes[count++] = (uint8_t) (0x80 | (codepoint & 0x3F));
    }

    if (*length + count + 1 > size)
    {
        return 0;
    }

    for (uint32_t i = 0; i < count; i++)
    {
        text[(*length)++] = (char) bytes[i];
    }

    text[*length] = '\0';
    return 1;
}

void fs_utf16_to_utf8(const uint16_t * units, uint32_t count, char * text, uint32_t size)
{
    uint32_t length = 0;

    if (size == 0)
    {
        return;
    }

    text[0] = '\0';

    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t codepoint = units[i];

        if (codepoint >= 0xD800 && codepoint <= 0xDBFF && i + 1 < count && units[i + 1] >= 0xDC00 &&
            units[i + 1] <= 0xDFFF)
        {
            codepoint = 0x10000 + ((codepoint - 0xD800) << 10) + (units[i + 1] - 0xDC00);
            i++;
        }
        else if (codepoint >= 0xD800 && codepoint <= 0xDFFF)
        {
            codepoint = UTF8_REPLACEMENT_CHARACTER;
        }

        if (!fs_utf8_append(text, size, &length, codepoint))
        {
            return;
        }
    }
}

void fs_clean_name(char * name)
{
    for (uint32_t i = 0; name[i] != '\0'; i++)
    {
        if (name[i] == '/' || name[i] == '\\')
        {
            name[i] = '_';
        }
        else if ((uint8_t) name[i] < 0x20)
        {
            name[i] = '?';
        }
    }

    if (name[0] == '\0' || (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'))))
    {
        name[0] = '_';
        name[1] = '\0';
    }
}

uint16_t fs_upcase(uint16_t c)
{
    if (c >= 'a' && c <= 'z')
    {
        return (uint16_t) (c - 0x20);
    }

    if (c < 0x80)
    {
        return c;
    }

    // Latin-1: a grave to thorn, without the division sign
    if (c >= 0x00E0 && c <= 0x00FE && c != 0x00F7)
    {
        return (uint16_t) (c - 0x20);
    }

    if (c == 0x00FF)
    {
        return 0x0178;
    }

    // Latin Extended-A: pairs of an upper and a lower case letter
    if ((c >= 0x0100 && c <= 0x012F) || (c >= 0x0132 && c <= 0x0137) || (c >= 0x014A && c <= 0x0177))
    {
        return (uint16_t) (c & ~1);
    }

    if ((c >= 0x0139 && c <= 0x0148) || (c >= 0x0179 && c <= 0x017E))
    {
        return (c & 1) ? c : (uint16_t) (c - 1);
    }

    // Greek
    if ((c >= 0x03B1 && c <= 0x03C1) || (c >= 0x03C3 && c <= 0x03CB))
    {
        return (uint16_t) (c - 0x20);
    }

    switch (c)
    {
        case 0x03C2:
            return 0x03A3;
        case 0x03AC:
            return 0x0386;
        case 0x03AD:
        case 0x03AE:
        case 0x03AF:
            return (uint16_t) (c - 0x25);
        case 0x03CC:
            return 0x038C;
        case 0x03CD:
        case 0x03CE:
            return (uint16_t) (c - 0x3F);
        default:
            break;
    }

    // Cyrillic
    if (c >= 0x0430 && c <= 0x044F)
    {
        return (uint16_t) (c - 0x20);
    }

    if (c >= 0x0450 && c <= 0x045F)
    {
        return (uint16_t) (c - 0x50);
    }

    return c;
}

uint16_t fs_downcase(uint16_t c)
{
    if (c >= 'A' && c <= 'Z')
    {
        return (uint16_t) (c + 0x20);
    }

    if (c < 0x80)
    {
        return c;
    }

    // Latin-1: A grave to Thorn, without the multiplication sign
    if (c >= 0x00C0 && c <= 0x00DE && c != 0x00D7)
    {
        return (uint16_t) (c + 0x20);
    }

    if (c == 0x0178)
    {
        return 0x00FF;
    }

    if ((c >= 0x0100 && c <= 0x012F) || (c >= 0x0132 && c <= 0x0137) || (c >= 0x014A && c <= 0x0177))
    {
        return (uint16_t) (c | 1);
    }

    if ((c >= 0x0139 && c <= 0x0148) || (c >= 0x0179 && c <= 0x017E))
    {
        return (c & 1) ? (uint16_t) (c + 1) : c;
    }

    // Greek, without the final sigma
    if ((c >= 0x0391 && c <= 0x03A1) || (c >= 0x03A3 && c <= 0x03AB))
    {
        return (uint16_t) (c + 0x20);
    }

    switch (c)
    {
        case 0x0386:
            return 0x03AC;
        case 0x0388:
        case 0x0389:
        case 0x038A:
            return (uint16_t) (c + 0x25);
        case 0x038C:
            return 0x03CC;
        case 0x038E:
        case 0x038F:
            return (uint16_t) (c + 0x3F);
        default:
            break;
    }

    // Cyrillic
    if (c >= 0x0410 && c <= 0x042F)
    {
        return (uint16_t) (c + 0x20);
    }

    if (c >= 0x0400 && c <= 0x040F)
    {
        return (uint16_t) (c + 0x50);
    }

    return c;
}

// Decodes the next character of a UTF-8 name; returns 0 at its end
static uint8_t next_character(const char * name, uint32_t length, uint32_t * position, uint32_t * character)
{
    struct utf8_decoder decoder;
    uint32_t output[2];

    utf8_decoder_reset(&decoder);

    while (*position < length)
    {
        uint8_t produced = utf8_decode_byte(&decoder, (uint8_t) name[(*position)++], output);

        if (produced == 2)
        {
            // A broken character: compare what is left byte by byte
            (*position)--;
            *character = UTF8_REPLACEMENT_CHARACTER;
            return 1;
        }

        if (produced == 1)
        {
            *character = output[0];
            return 1;
        }
    }

    if (decoder.remaining != 0)
    {
        *character = UTF8_REPLACEMENT_CHARACTER;
        return 1;
    }

    return 0;
}

uint8_t fs_names_equal(const char * name_1, uint32_t length_1, const char * name_2, uint32_t length_2)
{
    uint32_t position_1 = 0;
    uint32_t position_2 = 0;

    while (1)
    {
        uint32_t character_1 = 0;
        uint32_t character_2 = 0;
        uint8_t more_1 = next_character(name_1, length_1, &position_1, &character_1);
        uint8_t more_2 = next_character(name_2, length_2, &position_2, &character_2);

        if (!more_1 || !more_2)
        {
            return more_1 == more_2;
        }

        if (character_1 < 0x10000)
        {
            character_1 = fs_upcase((uint16_t) character_1);
        }

        if (character_2 < 0x10000)
        {
            character_2 = fs_upcase((uint16_t) character_2);
        }

        if (character_1 != character_2)
        {
            return 0;
        }
    }
}

static uint32_t name_length(const char * name)
{
    uint32_t length = 0;

    while (name[length] != '\0')
    {
        length++;
    }

    return length;
}

static uint32_t folded(uint32_t character)
{
    return (character < 0x10000) ? fs_upcase((uint16_t) character) : character;
}

// Whether the rest of the pattern from position is ".*", ".**", ...
static uint8_t is_any_extension(const char * pattern, uint32_t length, uint32_t position)
{
    if (position + 1 >= length || pattern[position] != '.')
    {
        return 0;
    }

    for (uint32_t i = position + 1; i < length; i++)
    {
        if (pattern[i] != '*')
        {
            return 0;
        }
    }

    return 1;
}

uint8_t fs_name_matches(const char * pattern, const char * name)
{
    uint32_t pattern_length = name_length(pattern);
    uint32_t length = name_length(name);
    uint32_t at_pattern = 0;
    uint32_t at_name = 0;
    // After the last '*': where the pattern goes on, and the first
    // character of the name that the '*' has not taken yet
    uint32_t star_pattern = 0;
    uint32_t star_name = 0;
    uint8_t star = 0;

    while (1)
    {
        uint32_t next_pattern = at_pattern;
        uint32_t next_name = at_name;
        uint32_t wanted = 0;
        uint32_t character = 0;
        uint8_t more_pattern = next_character(pattern, pattern_length, &next_pattern, &wanted);
        uint8_t more_name = next_character(name, length, &next_name, &character);

        if (more_pattern && wanted == '*')
        {
            star = 1;
            star_pattern = next_pattern;
            star_name = at_name;
            at_pattern = next_pattern;
            continue;
        }

        if (more_pattern && more_name && (wanted == '?' || folded(wanted) == folded(character)))
        {
            at_pattern = next_pattern;
            at_name = next_name;
            continue;
        }

        if (!more_name)
        {
            // The name has ended: so must the pattern, but for ".*"
            return !more_pattern || is_any_extension(pattern, pattern_length, at_pattern);
        }

        // A character that does not match: the last '*' takes one more
        // character of the name, and the rest is tried again from there
        if (!star)
        {
            return 0;
        }

        next_character(name, length, &star_name, &character);
        at_name = star_name;
        at_pattern = star_pattern;
    }
}

uint8_t fs_has_wildcards(const char * text)
{
    for (uint32_t i = 0; text[i] != '\0'; i++)
    {
        if (text[i] == '*' || text[i] == '?')
        {
            return 1;
        }
    }

    return 0;
}
