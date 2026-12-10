# E93

[![Sponsor](https://img.shields.io/github/sponsors/eersoy93?label=Sponsor&logo=GitHub)](https://github.com/sponsors/eersoy93)
[![CI](https://github.com/eersoy93/E93/actions/workflows/ci.yml/badge.svg)](https://github.com/eersoy93/E93/actions/workflows/ci.yml)
[![Latest Release](https://img.shields.io/github/v/release/eersoy93/E93?include_prereleases&sort=semver)](https://github.com/eersoy93/E93/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

An operating system kernel and userland for x86-32 PCs.

## System Requirements

- **CPU:** Intel 80386 or compatible; no FPU needed (applications that use floating point with the standard C library need a 387 or later).
- **Memory:** 4 MB of RAM
- **Video:** A video card (VGA, EGA, CGA, PGC, Plantronics Colorplus, MDA, Hercules) 
- **Booting:** A CD-ROM or a hard disk.
- **Drives:** An ATAPI (IDE) CD-ROM drive or an IDE hard disk.
- **Keyboard:** PS/2 or AT.
- **Mouse (optional):** PS/2, serial (Microsoft, Logitech, Mouse Systems) or bus (Logitech, Microsoft, Microsoft InPort, Mouse Systems).
- **Sound (optional):** PC speaker and the Creative Sound Blaster card.

E93 is tested in QEMU (`qemu-system-i386`).

## Building and Running

On [Pardus 25](https://www.pardus.org.tr/) or Debian 13, install the tools:

`sudo apt install build-essential nasm qemu-system-x86 gcc-i686-linux-gnu xorriso python3 grub-pc-bin grub-common dosfstools mtools`

Then, in the `src/` directory:

- `make iso`: build the CD image, `E93.iso`
- `make img`: build the hard disk image, `E93.img`
- `make run` (or `make run-iso`): build `E93.iso` and boot it in QEMU
- `make run-img`: build `E93.img` and boot it in QEMU as the hard disk
- `make clean`: remove `build/`

Everything is built in `build/` at the top of the repository.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). The sources used are in [REFERENCES.md](REFERENCES.md).

**NOTE:** AI is also used in this project. See [CLAUDE.md](CLAUDE.md) for details.

## Copyright and License

Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).

E93 is licensed under the MIT License; see [LICENSE](LICENSE) (on the images as `/docs/license.txt`). The images also contain files under other licenses:

- **GNU GRUB 2** (GPLv3 or later): its boot images, core image and, on the CD, its modules are taken from the host (`grub-pc-bin`) by the build. It is a separate program; E93's own code stays MIT licensed. Its source code is available from https://www.gnu.org/software/grub/ and from the host's distribution (`apt source grub2`). See [LICENSE.GPLv3](LICENSE.GPLv3) (`/docs/gplv3.txt`).
- **The PCI ID database** (`src/data/pci.ids`, `/etc/pci.ids`) from [The PCI ID Repository](https://pci-ids.ucw.cz/), copyright Martin Mares and Albert Pool, distributed under the 3-clause BSD License (its header also allows the GPL v2 or later). See [LICENSE.BSD-3-Clause](LICENSE.BSD-3-Clause) (`/docs/bsd3.txt`).
- **Fonts** (`src/data/fonts`, built into `E93.elf`): `moderndos-8x*.hex` are converted from the [Modern DOS](https://www.dafont.com/modern-dos.font) fonts by Jayvee Enaguas (HarvettFox96), CC0 1.0; `unscii-*.hex` are the [Unscii](https://github.com/viznut/unscii) fonts by Viznut, public domain (or CC0). The GPL licensed unscii-16-full is not used. See [LICENSE.CC0-1.0](LICENSE.CC0-1.0) (`/docs/cc0.txt`).
