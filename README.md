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
- **CD-ROM drive:** An ATAPI (IDE) CD-ROM drive.
- **Keyboard:** A PS/2 or AT keyboard.

E93 is tested in QEMU (`qemu-system-i386`).

## Building and Running

In [Pardus 25](https://www.pardus.org.tr/) or Debian 13, clone this repository. After that, install GCC x86 cross compiler, NASM and QEMU:

`sudo apt install build-essential nasm qemu-system-x86 gcc-i686-linux-gnu xorriso python3`

The tests also use dosfstools, mtools, fdisk (sfdisk) and exfatprogs to make and check disk images:

`sudo apt install dosfstools mtools fdisk exfatprogs`

The build uses Python 3 to make the font data from `src/data/fonts`.

After that, move to the src directory:

`cd src`

After that, build the OS:

`make iso`

After building, you can run:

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
- [ ] Finish studying [İşletim Sistemleri - BTK Akademi](https://www.btkakademi.gov.tr/portal/course/isletim-sistemleri-69118). (0.?.x)

## References

- [Accelerated Graphics Port (Wikipedia)](https://en.wikipedia.org/wiki/Accelerated_Graphics_Port)
- [ACPI Specification, System Address Map Interfaces](https://uefi.org/specs/ACPI/6.5/15_System_Address_Map_Interfaces.html)
- [ATA/ATAPI Command Set - 3 (ACS-3), T13/2161-D (INCITS 522-2014)](https://www.t13.org/)
- [ATA/ATAPI-6 Standard, T13/1410D (INCITS 361-2002)](https://www.t13.org/)
- [Brent's Cycle Detection Algorithm (Wikipedia)](https://en.wikipedia.org/wiki/Cycle_detection#Brent's_algorithm)
- [cfenollosa's OS Tutorial](https://github.com/cfenollosa/os-tutorial)
- [Code Page 437 (Wikipedia)](https://en.wikipedia.org/wiki/Code_page_437)
- [CompactFlash Specification (CompactFlash Association)](https://www.compactflash.org/)
- [CPUID (Wikipedia)](https://en.wikipedia.org/wiki/CPUID)
- [Cyrix CPU Detection Guide](https://bitsavers.mirrorservice.org/components/cyrix/appnotes/Cyrix_CPU_Detection_Guide_1997.pdf)
- [Device Hunt](https://devicehunt.com/)
- [ECMA-119 (ISO 9660) Standard](https://ecma-international.org/publications-and-standards/standards/ecma-119/)
- [exFAT File System Specification (Microsoft)](https://learn.microsoft.com/en-us/windows/win32/fileio/exfat-specification)
- [FreeVGA Project](http://www.osdever.net/FreeVGA/home.htm)
- [FATX (Xbox Dev Wiki)](https://xboxdevwiki.net/FATX)
- [GNU Unifont .hex File Format](https://unifoundry.com/unifont/index.html)
- [GRUB 0.97 stage2_eltorito Binary File](https://github.com/pasandevin/carbonOS/blob/setup_booting_os/stage2_eltorito)
- [GUID Partition Table (Wikipedia)](https://en.wikipedia.org/wiki/GUID_Partition_Table)
- [Intel 64 and IA-32 Architectures Software Developer's Manuals](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)
- [Intel 82077AA CHMOS Single-Chip Floppy Disk Controller Datasheet (bitsavers)](http://www.bitsavers.org/components/intel/)
- [Intel AP-485: Intel Processor Identification and the CPUID Instruction](https://datasheets.chipdb.org/Intel/x86/CPUID/24161811.PDF)
- [Jeffrey S. Lee's Programming the AdLib/Sound Blaster FM Music Chips](http://www.shipbrook.net/jeff/sb.html)
- [Master Boot Record (Wikipedia)](https://en.wikipedia.org/wiki/Master_boot_record)
- [Michael Abrash's Graphics Programming Black Book, Chapters 47-49](https://www.jagregory.com/abrash-black-book/)
- [Microsoft Extensible Firmware Initiative FAT32 File System Specification, Version 1.03](https://download.microsoft.com/download/1/6/1/161ba512-40e2-4cc9-843a-923143f3456c/fatgen103.doc)
- [Modern DOS Font](https://www.dafont.com/modern-dos.font)
- [Multiboot Specification Version 0.6.96](https://www.gnu.org/software/grub/manual/multiboot/multiboot.html)
- [NEC µPD765 Single/Double Density Floppy Disk Controller Datasheet (bitsavers)](http://www.bitsavers.org/components/nec/)
- [New OSDev Wiki IS09660 File System](https://osdev.wiki/wiki/ISO_9660)
- [OSDev Forum of Keydown and Keyup Events](https://forum.osdev.org/viewtopic.php?t=9761)
- [OSDev Wiki ATA PIO Mode Page](https://wiki.osdev.org/ATA_PIO_Mode)
- [OSDev Wiki ATAPI Page](https://wiki.osdev.org/ATAPI)
- [OSDev Wiki CMOS Page](https://wiki.osdev.org/CMOS)
- [OSDev Wiki Color/Monochrome Monitors Page](https://wiki.osdev.org/Detecting_Colour_and_Monochrome_Monitors)
- [OSDev Wiki CPUID Page](https://wiki.osdev.org/CPUID)
- [OSDev Wiki Detecting CPU Speed Page](https://wiki.osdev.org/Detecting_CPU_Speed)
- [OSDev Wiki Detecting Memory (x86) Page](https://wiki.osdev.org/Detecting_Memory_(x86))
- [OSDev Wiki Extended Partition Page](https://wiki.osdev.org/Extended_Partition)
- [OSDev Wiki FAT Page](https://wiki.osdev.org/FAT)
- [OSDev Wiki Floppy Disk Controller Page](https://wiki.osdev.org/Floppy_Disk_Controller)
- [OSDev Wiki FPU Page](https://wiki.osdev.org/FPU)
- [OSDev Wiki GPT Page](https://wiki.osdev.org/GPT)
- [OSDev Wiki Inline Assembly/Examples](https://wiki.osdev.org/Inline_Assembly/Examples)
- [OSDev Wiki ISA DMA Page](https://wiki.osdev.org/ISA_DMA)
- [OSDev Wiki MBR (x86) Page](https://wiki.osdev.org/MBR_(x86))
- [OSDev Wiki Memory Map (x86) Page](https://wiki.osdev.org/Memory_Map_(x86))
- [OSDev Wiki Ne2000 Page](https://wiki.osdev.org/Ne2000)
- [OSDev Wiki Parallel Port Page](https://wiki.osdev.org/Parallel_port)
- [OSDev Wiki PC Speaker Page](https://wiki.osdev.org/PC_Speaker)
- [OSDev Wiki PCI IDE Controller Page](https://wiki.osdev.org/PCI_IDE_Controller)
- [OSDev Wiki PCI Page](https://wiki.osdev.org/PCI)
- [OSDev Wiki Programmable Interval Timer Page](https://wiki.osdev.org/Programmable_Interval_Timer)
- [OSDev Wiki Serial Ports Page](https://wiki.osdev.org/Serial_Ports)
- [OSDev Wiki Sound Blaster 16 Page](https://wiki.osdev.org/Sound_Blaster_16)
- [OSDev Wiki Text Mode Cursor Page](https://wiki.osdev.org/Text_Mode_Cursor)
- [OSDev Wiki VGA Hardware Page](https://wiki.osdev.org/VGA_Hardware)
- [Pardus's Calculator :)](https://apps.pardus.org.tr/app/gnome-calculator)
- [PCI Bus Power Management Interface Specification, Revision 1.2 (PCI-SIG)](https://pcisig.com/specifications)
- [PCI Code and ID Assignment Specification (PCI-SIG)](https://pcisig.com/specifications)
- [PCI Express Base Specification (PCI-SIG)](https://pcisig.com/specifications)
- [PCI IDE Controller Specification, Revision 1.0](https://pcisig.com/specifications)
- [PCI Local Bus Specification, Revision 3.0 (PCI-SIG)](https://pcisig.com/specifications)
- [PCI-to-PCI Bridge Architecture Specification, Revision 1.2 (PCI-SIG)](https://pcisig.com/specifications)
- [Plug and Play ISA Specification Version 1.0a](http://www.osdever.net/documents/PNP-ISA-v1.0a.pdf)
- [RapidTables ASCII Table](https://www.rapidtables.com/code/text/ascii-table.html)
- [SCSI Primary Commands - 3 (SPC-3), Peripheral Device Types, T10/1416-D](https://www.t10.org/)
- [The Little Book About OS Development](https://littleosbook.github.io/)
- [The PCI ID Repository](https://pci-ids.ucw.cz/)
- [Unicode Code Page 437 to Unicode Mapping Table](https://www.unicode.org/Public/MAPPINGS/VENDORS/MICSFT/PC/CP437.TXT)
- [UEFI Specification, GUID Partition Table Disk Layout](https://uefi.org/specs/UEFI/2.10/05_GUID_Partition_Table_Format.html)
- [Unscii Font](https://github.com/viznut/unscii)
- [UTF-8 (Wikipedia)](https://en.wikipedia.org/wiki/UTF-8)
- [VFAT Long File Names (Wikipedia, Design of the FAT File System)](https://en.wikipedia.org/wiki/Design_of_the_FAT_file_system)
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

**NOTE 2:** src/data/pci.ids is the PCI ID database from [The PCI ID Repository](https://pci-ids.ucw.cz/). It is copied to the CD as /etc/pci.ids, and E93 reads the PCI vendor, device, subsystem and class names from it. Its header allows it to be distributed under either the GNU GPL (version 2 or higher) or the 3-clause BSD License; E93 distributes it under the 3-clause BSD License. The copyright of the database is held by Martin Mares and Albert Pool. See [LICENSE.BSD-3-Clause](LICENSE.BSD-3-Clause) for the license, which is also copied to the CD as /docs/bsd3.txt.

**NOTE 3:** The fonts in src/data/fonts are not MIT licensed: moderndos-8x16.hex and moderndos-8x8.hex are converted from the [Modern DOS](https://www.dafont.com/modern-dos.font) fonts by Jayvee Enaguas (HarvettFox96), released under Creative Commons Zero (CC0) 1.0 Universal; unscii-16.hex and unscii-8.hex are the [Unscii](https://github.com/viznut/unscii) fonts by Viznut, which are in the public domain (or CC0). The GPL licensed unscii-16-full font is not used. The fonts are built into E93.elf. See [LICENSE.CC0-1.0](LICENSE.CC0-1.0) for the license, which is also copied to the CD as /docs/cc0.txt.

**NOTE 4:** The copyright of GNU GRUB 0.97 (from https://www.gnu.org/software/grub/):

    Copyright © 2010-2018 Free Software Foundation, Inc.

    Copyright © 1999,2000,2001,2002,2003,2004,2005,2006 Yoshinori K. Okuji
