# E93

[![Sponsor](https://img.shields.io/github/sponsors/eersoy93?label=Sponsor&logo=GitHub)](https://github.com/sponsors/eersoy93)
[![CI](https://github.com/eersoy93/E93/actions/workflows/ci.yml/badge.svg)](https://github.com/eersoy93/E93/actions/workflows/ci.yml)
[![Latest Release](https://img.shields.io/github/v/release/eersoy93/E93?include_prereleases&sort=semver)](https://github.com/eersoy93/E93/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Erdem Ersoy's (eersoy93's) hobby operating system for old PCs.

## System Requirements

- **CPU:** Intel 80386 or a compatible CPU. A floating point unit is not needed.
- **Memory:** 2 MB of RAM. With 1 MB, GRUB cannot load E93.
- **Video:** A VGA compatible video card. E93 stops at startup with other video cards (MDA, CGA, EGA).
- **Booting:** A BIOS that can boot from a CD (El Torito). Many 386 and 486 BIOSes cannot do this; then a boot loader on a floppy or a hard disk is needed to start the CD.
- **CD-ROM drive:** An ATAPI (IDE) CD-ROM drive.
- **Keyboard:** A PS/2 or AT keyboard.

E93 is tested in QEMU (`qemu-system-i386`).

## Building and Running

In [Pardus 25](https://www.pardus.org.tr/) or Debian 13, clone this repository. After that, install GCC x86 cross compiler, NASM and QEMU:

`sudo apt install build-essential nasm qemu-system-x86 gcc-i686-linux-gnu xorriso python3`

The tests also use dosfstools, mtools, fdisk (sfdisk) and exfatprogs to make and check disk images:

`sudo apt install dosfstools mtools fdisk exfatprogs genisoimage`

The build uses Python 3 to make the font data from `src/data/fonts`.

After that, move to the `src/` directory:

`cd src`

After moving the `src/` directory, you can run:

`make run`

## Testing

From the src directory, run the unit tests of the C library and the fonts, the file system tests and a QEMU boot test:

`make test`

GitHub Actions runs the same build and tests for every push and pull request (see `.github/workflows/ci.yml`).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for the coding rules and the checks to do before sending a change.

## Studying TODOs

- [X] Finish studying [os-tutorial](https://github.com/cfenollosa/os-tutorial). (0.0.x)
- [X] Finish studying [The Little Book About OS Development](https://littleosbook.github.io/). (0.1.x)
- [ ] ~~Finish studying [İşletim Sistemleri - BTK Akademi](https://www.btkakademi.gov.tr/portal/course/isletim-sistemleri-69118).~~ (0.?.x)

## References

See [REFERENCES.md](REFERENCES.md).

**NOTE:** Also I have being used AI. See [CLAUDE.md](CLAUDE.md) for details.

## Copyright and License

Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).

Licensed with MIT License. See [LICENSE](LICENSE) file for details. The license is also copied to the CD as /docs/license.txt.

**NOTE:** bin/stage2_eltorito, shell/mb_header.h and shell/mb_info.h is GNU GPLv2 licensed because GNU GRUB 0.97 is licensed with GNU GPLv2. Because these files are part of the build, the resulting E93.elf and E93.iso are also licensed with GNU GPLv2. See [LICENSE.GPLv2](LICENSE.GPLv2) for GPLv2 license, which is also copied to the CD as /docs/gplv2.txt.

**NOTE 2:** src/data/pci.ids is the PCI ID database from [The PCI ID Repository](https://pci-ids.ucw.cz/). It is copied to the CD as /etc/pci.ids, and E93 reads the PCI vendor, device, subsystem and class names from it. Its header allows it to be distributed under either the GNU GPL (version 2 or higher) or the 3-clause BSD License; E93 distributes it under the 3-clause BSD License. The copyright of the database is held by Martin Mares and Albert Pool. See [LICENSE.BSD-3-Clause](LICENSE.BSD-3-Clause) for the license, which is also copied to the CD as /docs/bsd3.txt.

**NOTE 3:** The fonts in src/data/fonts are not MIT licensed: moderndos-8x16.hex and moderndos-8x8.hex are converted from the [Modern DOS](https://www.dafont.com/modern-dos.font) fonts by Jayvee Enaguas (HarvettFox96), released under Creative Commons Zero (CC0) 1.0 Universal; unscii-16.hex and unscii-8.hex are the [Unscii](https://github.com/viznut/unscii) fonts by Viznut, which are in the public domain (or CC0). The GPL licensed unscii-16-full font is not used. The fonts are built into E93.elf. See [LICENSE.CC0-1.0](LICENSE.CC0-1.0) for the license, which is also copied to the CD as /docs/cc0.txt.

**NOTE 4:** The copyright of GNU GRUB 0.97 (from https://www.gnu.org/software/grub/):

    Copyright © 2010-2018 Free Software Foundation, Inc.

    Copyright © 1999,2000,2001,2002,2003,2004,2005,2006 Yoshinori K. Okuji
