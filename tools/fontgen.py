#!/usr/bin/env python3
# DESCRIPTION: E93 Font Data Generator
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.
#
# Makes the C source file of the E93 fonts from the .hex font files in
# src/data/fonts. A .hex file has one "codepoint:bitmap" line per glyph;
# the code point is a hexadecimal number and the bitmap has two hex digits
# for each 8 pixels wide row of the glyph, the first pixel being the high
# bit. Glyphs that are not 8 pixels wide are left out.
#
# The output has:
# - the text mode fonts (Modern DOS), 256 glyphs in code page 437 order,
# - the graphics mode fonts (Unscii), sorted by Unicode code point,
# - the table that shows Unicode characters with code page 437 in text
#   modes. A character that is not in code page 437 is shown as its base
#   letter when it has one, such as "s" for "ş".
#
# Usage: fontgen.py fonts_directory output.c

import os
import sys
import unicodedata

# Unicode code points of the 256 code page 437 characters. Python's cp437
# codec gives control characters for 00h-1Fh and 7Fh; the VGA shows them as
# the symbols below.
CP437_SYMBOLS = [
    0x0000, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022,
    0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640, 0x266A, 0x266B, 0x263C,
    0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8,
    0x2191, 0x2193, 0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC,
]
CP437 = (CP437_SYMBOLS
         + [ord(c) for c in bytes(range(0x20, 0x7F)).decode("cp437")]
         + [0x2302]
         + [ord(c) for c in bytes(range(0x80, 0x100)).decode("cp437")])

# Letters with no canonical decomposition and their code page 437 look-alike
EXTRA_FALLBACKS = {
    0x0131: "i",  # Dotless i
    0x0110: "D", 0x0111: "d",
    0x0126: "H", 0x0127: "h",
    0x0141: "L", 0x0142: "l",
    0x0166: "T", 0x0167: "t",
    0x2018: "'", 0x2019: "'", 0x201A: "'",
    0x201C: '"', 0x201D: '"', 0x201E: '"',
    0x2010: "-", 0x2011: "-", 0x2012: "-", 0x2013: "-", 0x2014: "-",
    0x2026: ".",
}

TEXT_FONTS = (("font_text_16", "moderndos-8x16.hex", 16),
              ("font_text_8", "moderndos-8x8.hex", 8))
UNICODE_FONTS = (("font_unicode_16", "unscii-16.hex", 16),
                 ("font_unicode_8", "unscii-8.hex", 8))

HEADER = """/* DESCRIPTION: E93 Font Data Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 *
 * Made by tools/fontgen.py from src/data/fonts, do not edit. The fonts are
 * Modern DOS by Jayvee Enaguas (CC0 1.0) and Unscii by Viznut (public
 * domain); see README.md.
 */

#include "../drivers/font.h"

#include <stdint.h>
"""


def read_hex_font(path, height):
    """Returns {code point: list of rows} of the glyphs that are 8 pixels
    wide and the given number of rows high."""
    glyphs = {}
    with open(path, encoding="ascii") as hex_file:
        for line_number, line in enumerate(hex_file, 1):
            line = line.strip()
            if not line:
                continue
            codepoint, separator, bitmap = line.partition(":")
            if not separator:
                raise ValueError("%s:%d: no ':' in the line" % (path, line_number))
            if len(bitmap) != height * 2:
                continue
            glyphs[int(codepoint, 16)] = list(bytes.fromhex(bitmap))
    return glyphs


def c_bytes(values, indent="    "):
    lines = []
    for i in range(0, len(values), 16):
        lines.append(indent + ", ".join("0x%02X" % v for v in values[i:i + 16]) + ",")
    return "\n".join(lines)


def c_words(values, indent="    "):
    lines = []
    for i in range(0, len(values), 8):
        lines.append(indent + ", ".join("0x%05X" % v for v in values[i:i + 8]) + ",")
    return "\n".join(lines)


def cp437_table(candidates):
    """Returns sorted (code point, code page 437 byte) pairs for the
    characters outside ASCII that text modes can show."""
    byte_of = {}
    for byte, codepoint in enumerate(CP437):
        if codepoint >= 0x80:
            byte_of[codepoint] = byte

    table = dict(byte_of)
    for codepoint in candidates:
        if codepoint < 0x80 or codepoint in table or 0xD800 <= codepoint <= 0xDFFF:
            continue
        if codepoint in EXTRA_FALLBACKS:
            bases = [EXTRA_FALLBACKS[codepoint]]
        else:
            # Leave out the marks from the end one at a time, so that
            # "A with ring and acute" becomes "A with ring" before "A"
            decomposed = unicodedata.normalize("NFD", chr(codepoint))
            bases = [unicodedata.normalize("NFC", decomposed[:length])
                     for length in range(len(decomposed) - 1, 0, -1)]
        for base in bases:
            if len(base) != 1:
                continue
            base = ord(base)
            if 0x20 <= base < 0x7F:
                table[codepoint] = base
                break
            if base in byte_of:
                table[codepoint] = byte_of[base]
                break
    return sorted(table.items())


def main():
    if len(sys.argv) != 3:
        print("Usage: %s fonts_directory output.c" % sys.argv[0])
        return 2

    directory, output_path = sys.argv[1], sys.argv[2]
    parts = [HEADER]
    candidates = set(EXTRA_FALLBACKS) | set(range(0xA0, 0x250)) | set(range(0x1E00, 0x1F00))

    for name, file_name, height in TEXT_FONTS:
        glyphs = read_hex_font(os.path.join(directory, file_name), height)
        rows = []
        for codepoint in CP437:
            if codepoint not in glyphs:
                raise ValueError("%s has no glyph for U+%04X" % (file_name, codepoint))
            rows.extend(glyphs[codepoint])
        parts.append("\n// %s, code page 437 order\nconst uint8_t %s[256 * %d] = {\n%s\n};\n"
                     % (file_name, name, height, c_bytes(rows)))

    for name, file_name, height in UNICODE_FONTS:
        glyphs = read_hex_font(os.path.join(directory, file_name), height)
        codepoints = sorted(glyphs)
        candidates |= set(codepoints)
        rows = []
        for codepoint in codepoints:
            rows.extend(glyphs[codepoint])
        parts.append("\n// %s, %d glyphs\nconst uint32_t %s_count = %d;\n"
                     % (file_name, len(codepoints), name, len(codepoints)))
        parts.append("\nconst uint32_t %s_codepoints[%d] = {\n%s\n};\n"
                     % (name, len(codepoints), c_words(codepoints)))
        parts.append("\nconst uint8_t %s_glyphs[%d * %d] = {\n%s\n};\n"
                     % (name, len(codepoints), height, c_bytes(rows)))

    table = cp437_table(candidates)
    parts.append("\n// Unicode characters outside ASCII that text modes can show\n"
                 "const uint32_t font_cp437_count = %d;\n" % len(table))
    parts.append("\nconst uint32_t font_cp437_codepoints[%d] = {\n%s\n};\n"
                 % (len(table), c_words([codepoint for codepoint, _ in table])))
    parts.append("\nconst uint8_t font_cp437_bytes[%d] = {\n%s\n};\n"
                 % (len(table), c_bytes([byte for _, byte in table])))

    with open(output_path, "w", encoding="ascii") as output:
        output.write("".join(parts))

    return 0


if __name__ == "__main__":
    sys.exit(main())
