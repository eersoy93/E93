#!/usr/bin/env python3
# DESCRIPTION: E93 TrueType Pixel Font to Hex Font Converter
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.
#
# Draws the 256 code page 437 characters of a TrueType pixel font, such as
# Modern DOS, and writes them in the .hex format of fontgen.py: one
# "codepoint:bitmap" line per character, keyed by the Unicode code point of
# the character. The font must have 8 pixels wide glyphs at the given size.
#
# It was used once to make src/data/fonts/moderndos-8x*.hex, so the build
# does not need it. It needs Pillow with FreeType support.
#
# Usage: ttf2hex.py font.ttf point_size glyph_height output.hex
# Modern DOS: ModernDOS8x16.ttf 16 16, ModernDOS8x8.ttf 16 8

import os
import sys

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fontgen import CP437  # noqa: E402

GLYPH_WIDTH = 8


def glyph_rows(font, character, height):
    picture = Image.new("1", (GLYPH_WIDTH, height), 0)
    # The top of the picture is the ascender line of the font
    ImageDraw.Draw(picture).text((0, 0), character, font=font, fill=1)
    rows = []
    for y in range(height):
        value = 0
        for x in range(GLYPH_WIDTH):
            if picture.getpixel((x, y)):
                value |= 0x80 >> x
        rows.append(value)
    return rows


def main():
    if len(sys.argv) != 5:
        print("Usage: %s font.ttf point_size glyph_height output.hex" % sys.argv[0])
        return 2

    font = ImageFont.truetype(sys.argv[1], int(sys.argv[2]))
    height = int(sys.argv[3])

    with open(sys.argv[4], "w") as output:
        for codepoint in CP437:
            # Code page 437 has no glyph for 00h; it is shown as a space
            rows = [0] * height if codepoint == 0 else glyph_rows(font, chr(codepoint), height)
            output.write("%04X:%s\n" % (codepoint, "".join("%02X" % row for row in rows)))

    return 0


if __name__ == "__main__":
    sys.exit(main())
