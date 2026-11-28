/* DESCRIPTION: E93 Font Unit Tests
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 *
 * Checks the font data made by tools/fontgen.py against the .hex font files
 * and the Unicode to code page 437 table.
 *
 * Usage: test_font path/to/src/data/fonts
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/drivers/font.h"

static int failures = 0;
static int checks = 0;

#define CHECK(condition) \
    do \
    { \
        checks++; \
        if (!(condition)) \
        { \
            failures++; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        } \
    } \
    while (0)

#define GLYPH_ROWS_LIMIT 32

struct hex_glyph {
    uint32_t codepoint;
    uint8_t rows[GLYPH_ROWS_LIMIT];
    int row_count;  // 0 if the bitmap has an odd number of digits
};

// Reads the next "codepoint:bitmap" line; returns 0 at the end of the file
static int read_hex_glyph(FILE * file, struct hex_glyph * glyph)
{
    char line[256];

    while (fgets(line, sizeof(line), file) != NULL)
    {
        char * bitmap = strchr(line, ':');

        if (bitmap == NULL)
        {
            continue;
        }

        *bitmap++ = '\0';
        bitmap[strcspn(bitmap, "\r\n")] = '\0';

        size_t digits = strlen(bitmap);

        glyph->codepoint = (uint32_t) strtoul(line, NULL, 16);
        glyph->row_count = (digits % 2 == 0 && digits / 2 <= GLYPH_ROWS_LIMIT) ? (int) (digits / 2) : 0;

        for (int i = 0; i < glyph->row_count; i++)
        {
            char pair[3] = {bitmap[i * 2], bitmap[i * 2 + 1], '\0'};
            glyph->rows[i] = (uint8_t) strtoul(pair, NULL, 16);
        }

        return 1;
    }

    return 0;
}

static FILE * open_font(const char * directory, const char * name)
{
    char path[1024];

    snprintf(path, sizeof(path), "%s/%s", directory, name);

    FILE * file = fopen(path, "r");

    if (file == NULL)
    {
        printf("Cannot open %s\n", path);
        exit(2);
    }

    return file;
}

// Every 8 pixels wide glyph of the file is found; wider ones are left out
static void check_unicode_font(const char * directory, const char * name, uint8_t height)
{
    FILE * file = open_font(directory, name);
    const uint8_t * missing = font_unicode_glyph(FONT_MISSING_CHARACTER, height);
    struct hex_glyph glyph;
    int glyphs = 0;
    int wide_glyphs = 0;

    while (read_hex_glyph(file, &glyph))
    {
        const uint8_t * found = font_unicode_glyph(glyph.codepoint, height);

        if (glyph.row_count == height)
        {
            CHECK(memcmp(found, glyph.rows, height) == 0);
            glyphs++;
        }
        else
        {
            CHECK(found == missing);
            wide_glyphs++;
        }
    }

    fclose(file);

    uint32_t count = (height == 8) ? font_unicode_8_count : font_unicode_16_count;

    CHECK(glyphs > 2000 && (uint32_t) glyphs == count);
    printf("%s: %d glyphs, %d wide glyphs left out\n", name, glyphs, wide_glyphs);
}

// The text font has the glyphs of the file in code page 437 order, and the
// Unicode characters of the file are shown with their own byte
static void check_text_font(const char * directory, const char * name, const uint8_t * font, uint8_t height)
{
    FILE * file = open_font(directory, name);
    struct hex_glyph glyph;
    int index = 0;

    while (read_hex_glyph(file, &glyph) && index < 256)
    {
        CHECK(glyph.row_count == height);
        CHECK(memcmp(&font[index * height], glyph.rows, height) == 0);
        CHECK(font_unicode_to_cp437(glyph.codepoint) == index || glyph.codepoint < 0x80);
        index++;
    }

    fclose(file);

    CHECK(index == 256);
}

static void test_cp437_table(void)
{
    // ASCII
    CHECK(font_unicode_to_cp437('A') == 'A');
    CHECK(font_unicode_to_cp437('~') == '~');

    // Characters of code page 437
    CHECK(font_unicode_to_cp437(0x00E7) == 0x87);  // c with cedilla
    CHECK(font_unicode_to_cp437(0x00D6) == 0x99);  // O with diaeresis
    CHECK(font_unicode_to_cp437(0x2500) == 0xC4);  // Box drawing line
    CHECK(font_unicode_to_cp437(0x2588) == 0xDB);  // Full block
    CHECK(font_unicode_to_cp437(0x263A) == 0x01);  // Smiling face
    CHECK(font_unicode_to_cp437(0x00A0) == 0xFF);  // No-break space

    // Characters that code page 437 does not have, Turkish letters too
    CHECK(font_unicode_to_cp437(0x011E) == FONT_MISSING_CHARACTER);
    CHECK(font_unicode_to_cp437(0x011F) == FONT_MISSING_CHARACTER);
    CHECK(font_unicode_to_cp437(0x0130) == FONT_MISSING_CHARACTER);
    CHECK(font_unicode_to_cp437(0x0131) == FONT_MISSING_CHARACTER);
    CHECK(font_unicode_to_cp437(0x015E) == FONT_MISSING_CHARACTER);
    CHECK(font_unicode_to_cp437(0x015F) == FONT_MISSING_CHARACTER);
    CHECK(font_unicode_to_cp437(0x01FA) == FONT_MISSING_CHARACTER);  // A with ring and acute
    CHECK(font_unicode_to_cp437(0x20AC) == FONT_MISSING_CHARACTER);  // Euro sign
    CHECK(font_unicode_to_cp437(0x0421) == FONT_MISSING_CHARACTER);  // Cyrillic Es
    CHECK(font_unicode_to_cp437(0xFFFD) == FONT_MISSING_CHARACTER);
    CHECK(font_unicode_to_cp437(0x10FFFF) == FONT_MISSING_CHARACTER);
}

static void test_unicode_glyphs(void)
{
    for (uint8_t height = 8; height <= 16; height += 8)
    {
        const uint8_t * missing = font_unicode_glyph(FONT_MISSING_CHARACTER, height);

        // Turkish letters, the Euro sign and Cyrillic have glyphs
        CHECK(font_unicode_glyph(0x015F, height) != missing);
        CHECK(font_unicode_glyph(0x0131, height) != missing);
        CHECK(font_unicode_glyph(0x20AC, height) != missing);
        CHECK(font_unicode_glyph(0x0421, height) != missing);
        CHECK(font_unicode_glyph(0x2500, height) != missing);

        // The first and the last code points of the font
        const uint32_t * codepoints = (height == 8) ? font_unicode_8_codepoints : font_unicode_16_codepoints;
        uint32_t count = (height == 8) ? font_unicode_8_count : font_unicode_16_count;

        CHECK(font_unicode_glyph(codepoints[0], height) != missing || codepoints[0] == FONT_MISSING_CHARACTER);
        CHECK(font_unicode_glyph(codepoints[count - 1], height) != missing);

        // Sorted, so that the binary search works
        for (uint32_t i = 1; i < count; i++)
        {
            CHECK(codepoints[i - 1] < codepoints[i]);
        }

        CHECK(font_unicode_glyph(0x10FFFF, height) == missing);
    }

    // The characters of code page 437 from 01h to 1Fh, 7Fh and from 80h
    CHECK(font_cp437_count == 31 + 1 + 128);

    for (uint32_t i = 1; i < font_cp437_count; i++)
    {
        CHECK(font_cp437_codepoints[i - 1] < font_cp437_codepoints[i]);
    }
}

int main(int argc, char * argv[])
{
    if (argc != 2)
    {
        printf("Usage: %s path/to/src/data/fonts\n", argv[0]);
        return 2;
    }

    check_unicode_font(argv[1], "unscii-16.hex", 16);
    check_unicode_font(argv[1], "unscii-8.hex", 8);
    check_text_font(argv[1], "moderndos-8x16.hex", font_text_16, 16);
    check_text_font(argv[1], "moderndos-8x8.hex", font_text_8, 8);
    test_cp437_table();
    test_unicode_glyphs();

    printf("%d checks, %d failures\n", checks, failures);

    return failures == 0 ? 0 : 1;
}
