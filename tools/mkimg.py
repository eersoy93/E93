#!/usr/bin/env python3
# DESCRIPTION: E93 Hard Disk Image Maker
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.
#
# Makes E93.img, an image of a whole hard disk that boots with GRUB 2. It
# can be written to a USB stick or a hard disk as it is (such as with
# Rufus's DD mode or dd), or used by an emulator as a hard disk.
#
# The image has:
# - sector 0: the master boot record, with the code of GRUB 2's boot.img
#   (its first 440 bytes), a disk signature and a partition table with one
#   active FAT partition,
# - sectors 1 to start - 1: GRUB 2's core.img (diskboot.img, the kernel of
#   GRUB and its modules), which boot.img loads from sector 1,
# - sector start to the end of the disk: the FAT32 partition, which is
#   left empty here: mkfs.fat and mtools make the file system in the image
#   afterwards, with E93, the GRUB 2 menu and the other files.
#
# The empty sectors are not written: the image is a sparse file where the
# file system of the host allows it, so a large disk costs little space.
#
# Usage: mkimg.py boot.img core.img start sectors output.img

import struct
import sys

SECTOR_SIZE = 512
CODE_SIZE = 440                 # The disk signature and the partition table follow
DISK_SIGNATURE = 0xE93E93E9
PARTITION_TABLE = 0x1BE
PARTITION_TYPE_FAT32 = 0x0C     # FAT32 with LBA addresses
ACTIVE = 0x80

# The geometry that the cylinder, head and sector fields use; BIOSes use it
# for USB sticks and large disks
HEADS = 255
SECTORS_PER_TRACK = 63

# The last 12 bytes of the first sector of core.img (diskboot.img) are the
# block list of the rest of core.img: the first sector (8 bytes), the
# sector count (2 bytes) and the segment to load it to (2 bytes)
BLOCK_LIST = SECTOR_SIZE - 12


def chs(lba):
    """The 3 bytes of a cylinder, head and sector address in a partition
    entry; the largest address for sectors that it cannot reach."""
    cylinder = lba // (HEADS * SECTORS_PER_TRACK)
    if cylinder > 1023:
        return bytes([0xFE, 0xFF, 0xFF])
    head = (lba // SECTORS_PER_TRACK) % HEADS
    sector = lba % SECTORS_PER_TRACK + 1
    return bytes([head, sector | ((cylinder >> 2) & 0xC0), cylinder & 0xFF])


def make_mbr(boot, start, count):
    if len(boot) != SECTOR_SIZE or boot[510:512] != b"\x55\xaa":
        sys.exit("mkimg.py: boot.img is not a boot sector")
    mbr = bytearray(SECTOR_SIZE)
    mbr[:CODE_SIZE] = boot[:CODE_SIZE]
    struct.pack_into("<I", mbr, CODE_SIZE, DISK_SIGNATURE)
    entry = bytes([ACTIVE]) + chs(start) + bytes([PARTITION_TYPE_FAT32]) + chs(start + count - 1) \
        + struct.pack("<II", start, count)
    mbr[PARTITION_TABLE:PARTITION_TABLE + 16] = entry
    mbr[510:512] = b"\x55\xaa"
    return mbr


def fit_core(core, start):
    """Returns core.img padded to whole sectors, with the block list of the
    rest of it set: it is in sectors 2 onward of the disk."""
    core = bytearray(core)
    if len(core) % SECTOR_SIZE:
        core += bytes(SECTOR_SIZE - len(core) % SECTOR_SIZE)
    sectors = len(core) // SECTOR_SIZE
    if sectors < 2 or 1 + sectors > start:
        sys.exit("mkimg.py: core.img (%d sectors) does not fit before sector %d" % (sectors, start))
    struct.pack_into("<QH", core, BLOCK_LIST, 2, sectors - 1)
    return core


def main():
    if len(sys.argv) != 6:
        sys.exit("Usage: mkimg.py boot.img core.img start sectors output.img")
    boot_path, core_path, start, sectors, output_path = sys.argv[1:]
    start = int(start)
    sectors = int(sectors)
    with open(boot_path, "rb") as file:
        boot = file.read()
    with open(core_path, "rb") as file:
        core = fit_core(file.read(), start)
    if sectors <= start:
        sys.exit("mkimg.py: the disk (%d sectors) has no room after sector %d" % (sectors, start))
    with open(output_path, "wb") as image:
        image.write(make_mbr(boot, start, sectors - start))
        image.write(core)
        # The rest stays empty, without being written
        image.truncate(sectors * SECTOR_SIZE)


if __name__ == "__main__":
    main()
