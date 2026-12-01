/* DESCRIPTION: E93 File Name Character Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FS_NAME_H
#define FS_NAME_H

#include <stdint.h>

// The characters of file names: E93 keeps names in UTF-8; FAT long names
// and exFAT names are UTF-16 (UCS-2 and surrogate pairs), FAT short names
// are in code page 437.

#define FS_INVALID_UNITS 0xFFFFFFFF

// Converts length bytes of UTF-8 to UTF-16 units. Returns the number of
// units, or FS_INVALID_UNITS if the text is not valid UTF-8, has a NUL, or
// needs more than max_units units.
uint32_t fs_utf8_to_utf16(const char * text, uint32_t length, uint16_t * units, uint32_t max_units);

// Converts UTF-16 units to NUL-terminated UTF-8. A surrogate that is not
// part of a pair becomes U+FFFD. Stops at the end of the buffer.
void fs_utf16_to_utf8(const uint16_t * units, uint32_t count, char * text, uint32_t size);

// Appends a code point as UTF-8 at text[*length], keeping room for the NUL.
// Returns 0 if it does not fit.
uint8_t fs_utf8_append(char * text, uint32_t size, uint32_t * length, uint32_t codepoint);

// The upper case of a character, for comparing names without regard to
// case: ASCII, Latin-1, Latin Extended-A, Greek and Cyrillic letters
uint16_t fs_upcase(uint16_t character);

// The lower case of a character, in the same blocks as fs_upcase()
uint16_t fs_downcase(uint16_t character);

// Compares UTF-8 names without regard to case (with fs_upcase)
uint8_t fs_names_equal(const char * name_1, uint32_t length_1, const char * name_2, uint32_t length_2);

// Whether the name matches the pattern, without regard to case: '*' in the
// pattern stands for any characters (none too), '?' for one character. As
// in DOS, ".*" at the end of the pattern also matches a name without a
// dot, so "*.*" matches all names. Both are NUL-terminated UTF-8.
uint8_t fs_name_matches(const char * pattern, const char * name);

// Whether the text has '*' or '?'
uint8_t fs_has_wildcards(const char * text);

// Makes a name read from a disc usable in a path: '/' and '\\' become '_',
// control characters '?', and "", "." and ".." become "_"
void fs_clean_name(char * name);

// The Unicode character of a code page 437 byte, and the byte of a
// character (0 if code page 437 does not have it)
uint16_t fs_cp437_to_unicode(uint8_t byte);
uint8_t fs_unicode_to_cp437(uint16_t character);

#endif
