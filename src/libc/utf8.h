/* DESCRIPTION: E93 C Library UTF-8 Decoder Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef UTF8_H
#define UTF8_H

#include <stdint.h>

// Put in place of bytes that are not valid UTF-8
#define UTF8_REPLACEMENT_CHARACTER 0xFFFD

// Decodes UTF-8 one byte at a time, so a character may be split between
// calls. Start with all fields 0 (or call utf8_decoder_reset()).
struct utf8_decoder {
    uint32_t codepoint;  // The bits of the character read so far
    uint32_t minimum;    // The smallest code point of the sequence length
    uint8_t remaining;   // Continuation bytes still to come
};

void utf8_decoder_reset(struct utf8_decoder * decoder);

// Gives the decoder the next byte and writes the finished characters to
// output. Returns how many: 0 in the middle of a character, 1, or 2 when a
// byte ends an unfinished character (shown as UTF8_REPLACEMENT_CHARACTER)
// and is also a character itself.
uint8_t utf8_decode_byte(struct utf8_decoder * decoder, uint8_t byte, uint32_t output[2]);

#endif
