# E93

[![Sponsor](https://img.shields.io/github/sponsors/eersoy93?label=Sponsor&logo=GitHub)](https://github.com/sponsors/eersoy93)
[![CI](https://github.com/eersoy93/E93/actions/workflows/ci.yml/badge.svg)](https://github.com/eersoy93/E93/actions/workflows/ci.yml)
[![Latest Release](https://img.shields.io/github/v/release/eersoy93/E93?include_prereleases&sort=semver)](https://github.com/eersoy93/E93/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Erdem Ersoy's (eersoy93's) hobby operating system for old PCs.

## System Requirements

- **CPU:** Intel 80386 or a compatible CPU. A floating point unit is not needed.
- **Memory:** 4 MB of RAM. With less, GRUB 2 cannot load E93.
- **Video:** A VGA compatible video card, with a color or a monochrome display. E93 stops at startup with other video cards (MDA, CGA, EGA). It also uses Super VGA cards through the VESA BIOS Extensions (VBE), and the IBM 8514/A and XGA (8514/A and XGA support is untested on real hardware).
- **Booting:** A BIOS that can boot from a CD (El Torito) for `E93.iso`, or from a hard disk or a USB disk for `E93.img` (or for `E93.iso` written to it). Many 386 and 486 BIOSes cannot boot from a CD; then use `E93.img`.
- **Drives:** An ATAPI (IDE) CD-ROM drive for the CD, or an IDE hard disk for `E93.img`. E93 has no USB driver: started from a USB stick, it cannot read the stick.
- **Keyboard:** A PS/2 or AT keyboard.
- **Sound (optional):** The PC speaker (BEEP, AUDIOTEST). A Sound Blaster 16 (DSP 4.xx) at 220h, 240h, 260h or 280h, whose IRQ and DMA channels are read from its mixer; AUDIODEVS lists the audio devices and AUDIOTEST plays a test sound on them.

E93 is tested in QEMU (`qemu-system-i386`).

## Building and Running

In [Pardus 25](https://www.pardus.org.tr/) or Debian 13, clone this repository. After that, install GCC x86 cross compiler, NASM and QEMU:

`sudo apt install build-essential nasm qemu-system-x86 gcc-i686-linux-gnu xorriso python3 grub-pc-bin grub-common dosfstools mtools`

GRUB 2 for BIOS PCs (`grub-pc-bin`) is taken from the host to make the images; `dosfstools` and `mtools` make the FAT partition of the hard disk image.

The tests also use dosfstools, mtools, fdisk (sfdisk) and exfatprogs to make and check disk images:

`sudo apt install dosfstools mtools fdisk exfatprogs genisoimage`

The build uses Python 3 to make the font data from `src/data/fonts`.

After that, move to the `src/` directory:

`cd src`

After moving the `src/` directory, you can run the commands below. They put everything that they make, the images too, in the `build/` directory at the top of the repository; `make clean` removes it. QEMU is opened in an SDL window (`-display sdl`).

- `make iso`: makes the CD image, `E93.iso`
- `make img`: makes the hard disk image, `E93.img`, without starting QEMU
- `make run`: makes both images and starts QEMU with both: the CD in the CD-ROM drive (`D:`, which is booted) and `E93.img` as the hard disk (`C:`). What E93 writes to `C:` stays in `E93.img` until it is made again.
- `make run-iso`: makes `E93.iso` and boots it in QEMU
- `make run-img`: makes `E93.img` and boots it in QEMU as the hard disk

## Images

Both images boot with GRUB 2 and show the same menu (`src/grub.cfg`, which is `/boot/grub/grub.cfg` on both).

- **E93.iso** is a CD image. Its first sector is GRUB 2's `boot_hybrid.img` with a partition table, so it also boots when it is written as it is to a USB stick or a hard disk (Rufus's DD mode, or `dd`). The GRUB 2 modules are in `/boot/grub/i386-pc` as on CDs made with `grub-mkrescue`.
- **E93.img** is a 1 GB hard disk image: GRUB 2's boot code in the MBR, GRUB 2 after it, and one active FAT32 partition from 1 MB to the end of the disk with E93, the GRUB 2 menu, `/etc/pci.ids` and the license files in `/docs`. E93 sees it as `C:`. Write it to a USB stick or a hard disk as it is (Rufus finds it as a disk image and writes it in DD mode), or give it to an emulator as a hard disk.
- **Ventoy:** copy `E93.iso` or `E93.img` to the Ventoy disk. In BIOS mode Ventoy boots the ISO through its El Torito boot image; if that does not work, Ventoy's GRUB 2 mode uses `/boot/grub/grub.cfg`, whose paths have no device so that they work from Ventoy's GRUB too. These are not tested by the tests.
- **Drive letters:** `A:` and `B:` are the floppy drives, the hard disk volumes are `C:` onward, and the CD-ROM is the next letter but at least `D:`, so `C:` is always a hard disk letter. The CD-ROM is the current drive at startup; without one, `C:` is.

## Features

- E93 can write FAT12/16/32, exFAT and FATX/XTAF volumes: MKDIR/MD and RMDIR/RD make and remove directories, NEWFILE makes a file, COPY copies files (also from the CD-ROM and with `*` and `?`), MOVE moves or renames files and directories, and DEL/DELETE deletes files. The CD-ROM is read-only.
- **Video modes:** VIDMODE lists the video modes of the VGA, Super VGA, 8514/A and XGA, grouped by device (`VIDMODE VGA`, `SVGA`, `8514` or `XGA` lists one device), and `VIDMODE <number>` sets one. VGA modes 0-8 keep their numbers; 9-11 are the monochrome modes 07h, 0Fh and 11h. The Super VGA modes (linear framebuffer, 1-32 bits per pixel, up to 1280x1024) follow, then the 8514/A and XGA modes (the 1-bit XGA modes are monochrome). The GRUB parameter `vga_mode=N` (or `video_mode=N`) chooses the starting mode, and `mono=1` treats the display as monochrome. On a monochrome display E93 starts in 80x25 monochrome text and shows color modes in grays.
- PCIDEVS reads the device names from `/etc/pci.ids` on the CD, or on a hard disk volume (`C:`, `D:`, ...) when E93 was started from `E93.img` without the CD.

## Testing

From the src directory, run the unit tests of the C library and the fonts, the file system tests and a QEMU boot test:

`make test`

GitHub Actions runs the same build and tests for every push and pull request (see `.github/workflows/ci.yml`).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for the coding rules and the checks to do before sending a change.

## References

See [REFERENCES.md](REFERENCES.md).

**NOTE:** Also I have being used AI. See [CLAUDE.md](CLAUDE.md) for details.

## Copyright and License

Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).

Licensed with MIT License. See [LICENSE](LICENSE) file for details. The license is also copied to the CD as /docs/license.txt.

**NOTE:** E93.iso and E93.img contain GNU GRUB 2 (its boot images, its core image and, on the CD, its modules), which is licensed with the GNU GPLv3 (version 3 or later). The build takes GRUB 2 from the host (`/usr/lib/grub/i386-pc`, the `grub-pc-bin` package); its source code is available from https://www.gnu.org/software/grub/ and from the source package of the host's distribution (such as `apt source grub2`). See [LICENSE.GPLv3](LICENSE.GPLv3) for the license, which is also copied to the CD and to E93.img as /docs/gplv3.txt. GRUB 2 is a separate program on the images; E93's own code stays MIT licensed.

**NOTE 2:** src/data/pci.ids is the PCI ID database from [The PCI ID Repository](https://pci-ids.ucw.cz/). It is copied to the CD as /etc/pci.ids, and E93 reads the PCI vendor, device, subsystem and class names from it. Its header allows it to be distributed under either the GNU GPL (version 2 or higher) or the 3-clause BSD License; E93 distributes it under the 3-clause BSD License. The copyright of the database is held by Martin Mares and Albert Pool. See [LICENSE.BSD-3-Clause](LICENSE.BSD-3-Clause) for the license, which is also copied to the CD as /docs/bsd3.txt.

**NOTE 3:** The fonts in src/data/fonts are not MIT licensed: moderndos-8x16.hex and moderndos-8x8.hex are converted from the [Modern DOS](https://www.dafont.com/modern-dos.font) fonts by Jayvee Enaguas (HarvettFox96), released under Creative Commons Zero (CC0) 1.0 Universal; unscii-16.hex and unscii-8.hex are the [Unscii](https://github.com/viznut/unscii) fonts by Viznut, which are in the public domain (or CC0). The GPL licensed unscii-16-full font is not used. The fonts are built into E93.elf. See [LICENSE.CC0-1.0](LICENSE.CC0-1.0) for the license, which is also copied to the CD as /docs/cc0.txt.
