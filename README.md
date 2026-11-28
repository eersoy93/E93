# E93

[![Sponsor](https://img.shields.io/github/sponsors/eersoy93?label=Sponsor&logo=GitHub)](https://github.com/sponsors/eersoy93)
[![CI](https://github.com/eersoy93/E93/actions/workflows/ci.yml/badge.svg)](https://github.com/eersoy93/E93/actions/workflows/ci.yml)
[![Latest Release](https://img.shields.io/github/v/release/eersoy93/E93?include_prereleases&sort=semver)](https://github.com/eersoy93/E93/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Erdem Ersoy's (eersoy93's) hobby operating system for old PCs.

## System Requirements

- **CPU:** Intel 80386 or a compatible CPU. A floating point unit is not needed.
- **Memory:** 2 MB of RAM. With 1 MB, GRUB cannot load E93 ("Error 28: Selected item cannot fit into memory").
- **Video:** A VGA compatible video card. E93 stops at startup with other video cards (MDA, CGA, EGA).
- **Booting:** A BIOS that can boot from a CD (El Torito). Many 386 and 486 BIOSes cannot do this; then a boot loader on a floppy or a hard disk is needed to start the CD.
- **CD-ROM drive:** An ATAPI (IDE) CD-ROM drive. E93 reads its file system from the CD (the `DIR`, `TYPE` and `CD` commands and the PCI names of `PCIDEVS`).
- **Keyboard:** A PS/2 or AT keyboard. E93 uses the US QWERTY layout.
- **Optional:** A PCI bus for `PCIDEVS` and a PC speaker for `BEEP`.

E93 is tested in QEMU (`qemu-system-i386`).

## Building and Running

In [Pardus 25](https://www.pardus.org.tr/) or Debian 13, clone this repository. After that, install GCC x86 cross compiler, NASM and QEMU:

`sudo apt install build-essential nasm qemu-system-x86 gcc-i686-linux-gnu xorriso python3`

The build uses Python 3 to make the font data from `src/data/fonts`.

After that, move to the src directory:

`cd src`

After that, build the OS:

`make iso`

After building, you can run:

`make run`

## Testing

From the src directory, run the unit tests of the C library and the fonts and a QEMU boot test:

`make test`

The ISO 9660 unit tests read the files of `E93.iso`, so the ISO image is built before them.

GitHub Actions runs the same build and tests for every push and pull request (see `.github/workflows/ci.yml`).

## Video Modes

The GRUB menu has two shell entries: **E93 (80x25 Text)** and **E93 (640x480x4 Graphics)**. GRUB gives the mode to E93 with the `vga_mode=<number>` kernel parameter, and E93 sets it by programming the VGA registers.

In the shell, `VGAMODE` lists the VGA modes and `VGAMODE <number>` changes the mode. The text on the screen is kept when the mode changes.

| Number | Mode | Text Console |
|--------|------|--------------|
| 0 | 40x25 text (mode 01h) | 40x25 |
| 1 | 80x25 text (mode 03h) | 80x25 |
| 2 | 80x50 text | 80x50 |
| 3 | 90x30 text | 90x30 |
| 4 | 90x60 text | 90x60 |
| 5 | 640x480x4 (mode 12h) | 80x30 |
| 6 | 320x200x8 (mode 13h) | 40x25 |
| 7 | 320x240x8 (Mode X) | 40x30 |
| 8 | 320x200x8 (Mode Y) | 40x25 |

## Fonts

E93 does not use the font of the VGA BIOS; it has its own fonts, with 16 and 8 line versions for the modes above:

- **Text modes:** [Modern DOS](https://www.dafont.com/modern-dos.font) by Jayvee Enaguas (HarvettFox96), released under CC0 1.0. E93 loads its 256 code page 437 characters into the VGA.
- **Graphics modes:** [Unscii](https://github.com/viznut/unscii) by Viznut, which is in the public domain. It has about 3000 Unicode characters, such as Latin (Turkish too), Greek, Cyrillic, box drawing and block characters.

The text printed by the shell is UTF-8. In graphics modes it is drawn with Unscii; characters that Unscii does not have are shown as `?`. Text modes show the characters of code page 437; the others, such as `ğ`, `ı`, `İ` and `ş`, are shown as `?`. Try `TYPE /boot/unicode.txt` in both kinds of modes.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for the coding rules and the checks to do before sending a change.

## Studying TODOs

- [X] Finish studying [os-tutorial](https://github.com/cfenollosa/os-tutorial). (0.0.x)
- [X] Finish studying [The Little Book About OS Development](https://littleosbook.github.io/). (0.1.x)
- [ ] Finish studying [İşletim Sistemleri - BTK Akademi](https://www.btkakademi.gov.tr/portal/course/isletim-sistemleri-69118). (0.?.x)

## References

- [cfenollosa's OS Tutorial](https://github.com/cfenollosa/os-tutorial)
- [Code Page 437 (Wikipedia)](https://en.wikipedia.org/wiki/Code_page_437)
- [Device Hunt](https://devicehunt.com/)
- [ECMA-119 (ISO 9660) Standard](https://ecma-international.org/publications-and-standards/standards/ecma-119/)
- [FreeVGA Project](http://www.osdever.net/FreeVGA/home.htm)
- [GNU Unifont .hex File Format](https://unifoundry.com/unifont/index.html)
- [GRUB 0.97 stage2_eltorito Binary File](https://github.com/pasandevin/carbonOS/blob/setup_booting_os/stage2_eltorito)
- [Michael Abrash's Graphics Programming Black Book, Chapters 47-49](https://www.jagregory.com/abrash-black-book/)
- [Modern DOS Font](https://www.dafont.com/modern-dos.font)
- [New OSDev Wiki IS09660 File System](https://osdev.wiki/wiki/ISO_9660)
- [OSDev Forum of Keydown and Keyup Events](https://forum.osdev.org/viewtopic.php?t=9761)
- [OSDev Wiki ATAPI Page](https://wiki.osdev.org/ATAPI)
- [OSDev Wiki Color/Monochrome Monitors Page](https://wiki.osdev.org/Detecting_Colour_and_Monochrome_Monitors)
- [OSDev Wiki Inline Assembly/Examples](https://wiki.osdev.org/Inline_Assembly/Examples)
- [OSDev Wiki PC Speaker Page](https://wiki.osdev.org/PC_Speaker)
- [OSDev Wiki PCI IDE Controller Page](https://wiki.osdev.org/PCI_IDE_Controller)
- [OSDev Wiki PCI Page](https://wiki.osdev.org/PCI)
- [OSDev Wiki Text Mode Cursor Page](https://wiki.osdev.org/Text_Mode_Cursor)
- [OSDev Wiki VGA Hardware Page](https://wiki.osdev.org/VGA_Hardware)
- [Pardus's Calculator :)](https://apps.pardus.org.tr/app/gnome-calculator)
- [RapidTables ASCII Table](https://www.rapidtables.com/code/text/ascii-table.html)
- [The Little Book About OS Development](https://littleosbook.github.io/)
- [The PCI ID Repository](https://pci-ids.ucw.cz/)
- [Unicode Code Page 437 to Unicode Mapping Table](https://www.unicode.org/Public/MAPPINGS/VENDORS/MICSFT/PC/CP437.TXT)
- [Unscii Font](https://github.com/viznut/unscii)
- [UTF-8 (Wikipedia)](https://en.wikipedia.org/wiki/UTF-8)
- [VGA Color Palettes](https://www.fountainware.com/EXPL/vga_color_palettes.htm)
- [VGA Text Mode (Wikipedia)](https://en.wikipedia.org/wiki/VGA_text_mode)
- [x86 and amd64 Instruction Reference](https://www.felixcloutier.com/x86/index.html)

### Win32 References

- [Win32 Data Types](https://learn.microsoft.com/en-us/windows/win32/winprog/windows-data-types)
- [Win32 Data Types for Strings](https://learn.microsoft.com/en-us/windows/win32/intl/windows-data-types-for-strings)

**NOTE:** Also I have being used AI. See [CLAUDE.md](CLAUDE.md) for details.

## Copyright and License

Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).

Licensed with MIT License. See [LICENSE](LICENSE) file for details. The license is also copied to the CD as /docs/license.txt.

**NOTE:** bin/stage2_eltorito, shell/mb_header.h and shell/mb_info.h is GNU GPLv2 licensed because GNU GRUB 0.97 is licensed with GNU GPLv2. Because these files are part of the build, the resulting E93.elf and E93.iso are also licensed with GNU GPLv2. See [LICENSE.GPLv2](LICENSE.GPLv2) for GPLv2 license, which is also copied to the CD as /docs/gplv2.txt.

**NOTE 2:** src/data/pci.ids is the PCI ID database from [The PCI ID Repository](https://pci-ids.ucw.cz/). It is copied to the CD as /etc/pci.ids, and E93 reads the PCI vendor and device names from it. Its header allows it to be distributed under either the GNU GPL (version 2 or higher) or the 3-clause BSD License; E93 distributes it under the 3-clause BSD License. The copyright of the database is held by Martin Mares and Albert Pool. See [LICENSE.BSD-3-Clause](LICENSE.BSD-3-Clause) for the license, which is also copied to the CD as /docs/bsd3.txt.

**NOTE 3:** The fonts in src/data/fonts are not MIT licensed: moderndos-8x16.hex and moderndos-8x8.hex are converted from the [Modern DOS](https://www.dafont.com/modern-dos.font) fonts by Jayvee Enaguas (HarvettFox96), released under Creative Commons Zero (CC0) 1.0 Universal; unscii-16.hex and unscii-8.hex are the [Unscii](https://github.com/viznut/unscii) fonts by Viznut, which are in the public domain (or CC0). The GPL licensed unscii-16-full font is not used. The fonts are built into E93.elf. See [LICENSE.CC0-1.0](LICENSE.CC0-1.0) for the license, which is also copied to the CD as /docs/cc0.txt.

**NOTE 4:** The copyright of GNU GRUB 0.97 (from https://www.gnu.org/software/grub/):

    Copyright © 2010-2018 Free Software Foundation, Inc.

    Copyright © 1999,2000,2001,2002,2003,2004,2005,2006 Yoshinori K. Okuji
