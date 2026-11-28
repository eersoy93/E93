/* DESCRIPTION: E93 C Library UTF-8 Decoder Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "utf8.h"

#include <stdint.h>

void utf8_decoder_reset(struct utf8_decoder * decoder)
{
    decoder->codepoint = 0;
    decoder->minimum = 0;
    decoder->remaining = 0;
}

// Handles a byte that is not in the middle of a character
static uint8_t start_character(struct utf8_decoder * decoder, uint8_t byte, uint32_t * output)
{
    if (byte < 0x80)
    {
        *output = byte;
        return 1;
    }

    // The first byte gives the length: 110xxxxx, 1110xxxx or 11110xxx
    if (byte >= 0xC2 && byte <= 0xDF)
    {
        decoder->codepoint = byte & 0x1F;
        decoder->minimum = 0x80;
        decoder->remaining = 1;
    }
    else if (byte >= 0xE0 && byte <= 0xEF)
    {
        decoder->codepoint = byte & 0x0F;
        decoder->minimum = 0x800;
        decoder->remaining = 2;
    }
    else if (byte >= 0xF0 && byte <= 0xF4)
    {
        decoder->codepoint = byte & 0x07;
        decoder->minimum = 0x10000;
        decoder->remaining = 3;
    }
    else
    {
        // A continuation byte without a first byte, or C0h, C1h, F5h-FFh,
        // which are never in UTF-8
        *output = UTF8_REPLACEMENT_CHARACTER;
        return 1;
    }

    return 0;
}

uint8_t utf8_decode_byte(struct utf8_decoder * decoder, uint8_t byte, uint32_t output[2])
{
    if (decoder->remaining == 0)
    {
        return start_character(decoder, byte, &output[0]);
    }

    if ((byte & 0xC0) != 0x80)
    {
        // The character ended too early; the byte starts a new one
        decoder->remaining = 0;
        output[0] = UTF8_REPLACEMENT_CHARACTER;
        return (uint8_t) (1 + start_character(decoder, byte, &output[1]));
    }

    decoder->codepoint = (decoder->codepoint << 6) | (byte & 0x3F);
    decoder->remaining--;

    if (decoder->remaining > 0)
    {
        return 0;
    }

    uint32_t codepoint = decoder->codepoint;

    // Too long encodings, UTF-16 surrogates and values above U+10FFFF are
    // not valid
    if (codepoint < decoder->minimum || (codepoint >= 0xD800 && codepoint <= 0xDFFF) || codepoint > 0x10FFFF)
    {
        codepoint = UTF8_REPLACEMENT_CHARACTER;
    }

    output[0] = codepoint;
    return 1;
}
