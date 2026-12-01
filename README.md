# E93

[![Sponsor](https://img.shields.io/github/sponsors/eersoy93?label=Sponsor&logo=GitHub)](https://github.com/sponsors/eersoy93)
[![CI](https://github.com/eersoy93/E93/actions/workflows/ci.yml/badge.svg)](https://github.com/eersoy93/E93/actions/workflows/ci.yml)
[![Latest Release](https://img.shields.io/github/v/release/eersoy93/E93?include_prereleases&sort=semver)](https://github.com/eersoy93/E93/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Erdem Ersoy's (eersoy93's) hobby operating system for old PCs.

## System Requirements

- **CPU:** Intel 80386 or compatible; no FPU needed. GRUB 2 runs on a 386 too: it is built with `-march=i386` and checks for CPUID before it uses newer instructions.
- **Memory:** 4 MB of RAM (GRUB 2 cannot load E93 with less).
- **Video:** VGA (color or monochrome). Super VGA through VBE, IBM 8514/A, IBM XGA and XGA-2 (Micro Channel) and the INMOS XGA and XGA-2 (ISA) are also used (8514/A and XGA are untested on real hardware; XGA is tested in 86Box). MDA, CGA and EGA are not supported.
- **Booting:** A BIOS that boots from a CD for `E93.iso`, or from a hard disk or USB disk for `E93.img`. Many 386 and 486 BIOSes cannot boot from a CD; use `E93.img` on them.
- **Drives:** An ATAPI (IDE) CD-ROM drive or an IDE hard disk. There is no USB driver.
- **Keyboard:** PS/2 or AT.
- **Sound (optional):** PC speaker and the Creative Sound Blaster cards at 220h-280h: the Sound Blaster 1.x, 1.5 and 2.0, Pro and Pro 2 (8-bit samples; the IRQ and the DMA channel of the jumpers are found by a test) and the Sound Blaster 16, AWE32, AWE64 and ViBRA16 (8-bit and 16-bit samples), with their Micro Channel and Plug and Play versions. A Plug and Play card that the BIOS left inactive is activated by E93.

E93 is tested in QEMU (`qemu-system-i386`).

## Building and Running

On [Pardus 25](https://www.pardus.org.tr/) or Debian 13, install the tools:

`sudo apt install build-essential nasm qemu-system-x86 gcc-i686-linux-gnu xorriso python3 grub-pc-bin grub-common dosfstools mtools`

The tests also need:

`sudo apt install fdisk exfatprogs genisoimage`

Then, in the `src/` directory:

- `make iso`: build the CD image, `E93.iso`
- `make img`: build the hard disk image, `E93.img`
- `make run` (or `make run-iso`): build `E93.iso` and boot it in QEMU
- `make run-img`: build `E93.img` and boot it in QEMU as the hard disk
- `make test`: build both images and run the unit tests and the QEMU boot test
- `make clean`: remove `build/`

Everything is built in `build/` at the top of the repository. GitHub Actions runs the build and the tests on every push (`.github/workflows/ci.yml`).

## Images

Both images boot with GRUB 2 and use the same menu (`src/grub.cfg`).

- **E93.iso** is a CD image. It is also a hybrid image: written as it is to a USB stick or a hard disk (`dd`, or Rufus's DD mode), it boots from there too.
- **E93.img** is a 1 GB hard disk image with one FAT32 partition, which E93 sees as `C:`. Write it to a USB stick or a hard disk as it is, or give it to an emulator as a hard disk.
- **Ventoy:** copy `E93.iso` or `E93.img` to the Ventoy disk (not tested).

`A:` and `B:` are the floppy drives, hard disk volumes start at `C:`, and the CD-ROM gets the next letter (at least `D:`). The CD-ROM is the current drive at startup.

## Features

- Reads ISO 9660 (Rock Ridge, Joliet), UDF, FAT12/16/32, exFAT and FATX/XTAF; writes FAT, exFAT and FATX/XTAF (MKDIR, RMDIR, NEWFILE, COPY, MOVE, DEL).
- VIDMODE lists and sets the VGA, Super VGA, 8514/A and XGA video modes. The GRUB parameters `video_mode=N` and `mono=1` choose the starting mode and a monochrome display.
- PCIDEVS shows PCI device names from `/etc/pci.ids`.
- AUDIODEVS and AUDIOTEST list and test the audio devices.
- The shell and the applications run in user mode (ring 3), each in segments of its own memory, and call the kernel with system calls (`INT 80h`). `RUN <file>` runs an application: `RUN \APPS\E93HELLO.elf` prints "Hello, World!". The applications are in `src/apps` and in `/apps` on both images.

`HELP` lists all commands.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). The sources used are in [REFERENCES.md](REFERENCES.md).

**NOTE:** AI is also used in this project. See [CLAUDE.md](CLAUDE.md) for details.

## Copyright and License

Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).

E93 is licensed under the MIT License; see [LICENSE](LICENSE) (on the images as `/docs/license.txt`). The images also contain files under other licenses:

- **GNU GRUB 2** (GPLv3 or later): its boot images, core image and, on the CD, its modules are taken from the host (`grub-pc-bin`) by the build. It is a separate program; E93's own code stays MIT licensed. Its source code is available from https://www.gnu.org/software/grub/ and from the host's distribution (`apt source grub2`). See [LICENSE.GPLv3](LICENSE.GPLv3) (`/docs/gplv3.txt`).
- **The PCI ID database** (`src/data/pci.ids`, `/etc/pci.ids`) from [The PCI ID Repository](https://pci-ids.ucw.cz/), copyright Martin Mares and Albert Pool, distributed under the 3-clause BSD License (its header also allows the GPL v2 or later). See [LICENSE.BSD-3-Clause](LICENSE.BSD-3-Clause) (`/docs/bsd3.txt`).
- **Fonts** (`src/data/fonts`, built into `E93.elf`): `moderndos-8x*.hex` are converted from the [Modern DOS](https://www.dafont.com/modern-dos.font) fonts by Jayvee Enaguas (HarvettFox96), CC0 1.0; `unscii-*.hex` are the [Unscii](https://github.com/viznut/unscii) fonts by Viznut, public domain (or CC0). The GPL licensed unscii-16-full is not used. See [LICENSE.CC0-1.0](LICENSE.CC0-1.0) (`/docs/cc0.txt`).
