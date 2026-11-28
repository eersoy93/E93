/* DESCRIPTION: E93 Font Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FONT_H
#define FONT_H

#include <stdint.h>

// The glyphs are 8 pixels wide: a byte for each row, the high bit is the
// leftmost pixel.

// Text mode fonts (Modern DOS), 256 glyphs in code page 437 order, loaded
// into the character generator of the VGA
extern const uint8_t font_text_16[256 * 16];
extern const uint8_t font_text_8[256 * 8];

// Graphics mode fonts (Unscii): the glyphs of the code points in the
// sorted codepoints arrays. These are made by tools/fontgen.py.
extern const uint32_t font_unicode_16_count;
extern const uint32_t font_unicode_16_codepoints[];
extern const uint8_t font_unicode_16_glyphs[];
extern const uint32_t font_unicode_8_count;
extern const uint32_t font_unicode_8_codepoints[];
extern const uint8_t font_unicode_8_glyphs[];

// Code page 437 bytes of the Unicode characters outside ASCII
extern const uint32_t font_cp437_count;
extern const uint32_t font_cp437_codepoints[];
extern const uint8_t font_cp437_bytes[];

// Shown for characters that the fonts do not have
#define FONT_MISSING_CHARACTER '?'

// Returns the graphics mode glyph of a Unicode character, 8 or 16 rows
// high, or the glyph of FONT_MISSING_CHARACTER if the font does not have it.
const uint8_t * font_unicode_glyph(uint32_t codepoint, uint8_t height);

// Returns the code page 437 byte that shows a Unicode character in text
// modes, or FONT_MISSING_CHARACTER
uint8_t font_unicode_to_cp437(uint32_t codepoint);

#endif
