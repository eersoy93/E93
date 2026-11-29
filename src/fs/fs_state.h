/* DESCRIPTION: E93 File System Volume State Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef FS_STATE_H
#define FS_STATE_H

#include <stdint.h>

// What each file system driver keeps about a mounted volume, in the volume
// table (fs/vfs.h). Sector numbers are of 512-byte device sectors and
// relative to the start of the volume; shifts are log2 of a number of
// device sectors.

// A count that has not been made yet
#define FS_UNKNOWN_COUNT 0xFFFFFFFF

// FAT12, FAT16 and FAT32 (fs/fat.c)
struct fat_state
{
    uint8_t bits;              // 12, 16 or 32
    uint8_t fat_count;         // Copies of the FAT
    uint8_t active_fat;        // FAT32 with mirroring off: the one FAT in use; 0xFF: all copies
    uint8_t sector_shift;      // Device sectors per file system sector
    uint8_t cluster_shift;     // Device sectors per cluster
    uint8_t clean_bits;        // FAT16/32: the clean and no-error bits of FAT[1] were set at mount
    uint32_t fat_start;        // The first FAT
    uint32_t fat_sectors;      // One FAT
    uint32_t root_start;       // FAT12/16: the fixed root directory
    uint32_t root_sectors;
    uint32_t data_start;       // Cluster 2
    uint32_t cluster_count;    // Clusters 2 to cluster_count + 1
    uint32_t root_cluster;     // FAT32
    uint32_t fsinfo_sector;    // FAT32: the FSInfo sector, or 0
    uint32_t free_count;       // Free clusters, or FS_UNKNOWN_COUNT
    uint32_t next_free;        // Where the search for a free cluster starts
};

// exFAT (fs/exfat.c)
struct exfat_state
{
    uint8_t cluster_shift;     // Device sectors per cluster
    uint8_t fat_shift;         // log2 of the bytes per exFAT sector, for the FAT length
    uint8_t fat_count;         // 1, or 2 for TexFAT
    uint8_t upcase_valid;      // The volume's up-case table is used for names
    uint16_t volume_flags;     // As at mount
    uint32_t fat_start;
    uint32_t fat_sectors;
    uint32_t heap_start;       // Cluster 2
    uint32_t cluster_count;
    uint32_t root_cluster;
    uint32_t bitmap_cluster;   // The first cluster of the allocation bitmap
    uint32_t bitmap_bytes;
    uint32_t upcase_first;     // The volume's mappings in the up-case pool of exfat.c
    uint32_t upcase_count;
    uint32_t free_count;
    uint32_t next_free;
};

// FATX and XTAF, the file systems of the Xbox and the Xbox 360 (fs/fatx.c)
struct fatx_state
{
    uint8_t entry_bytes;       // 2 or 4: the size of a FAT entry
    uint8_t cluster_shift;     // Device sectors per cluster
    uint8_t big_endian;        // 1: XTAF
    uint32_t root_cluster;
    uint32_t volume_id;
    uint32_t fat_start;
    uint32_t fat_sectors;
    uint32_t data_start;       // Cluster 1
    uint32_t cluster_count;    // Clusters 1 to cluster_count
    uint32_t free_count;
    uint32_t next_free;
};

#endif
