/* DESCRIPTION: E93 CD-ROM Sector Cache Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CD_CACHE_H
#define CD_CACHE_H

#include <stdint.h>

// The read-ahead cache of CD-ROM sectors that the ISO 9660 and UDF code share

// Returns the data of one sector, or NULL on a read error. On a miss the
// following sectors are read too, but none at or after end_lba, so a read
// does not run past the end of the file or of the volume. The pointer is
// valid until the next call.
const uint8_t * cd_cache_get(uint8_t drive, uint32_t lba, uint32_t end_lba);

// Forgets the cached sectors
void cd_cache_reset(void);

#endif
