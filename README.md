# E93

[![Sponsor](https://img.shields.io/github/sponsors/eersoy93?label=Sponsor&logo=GitHub)](https://github.com/sponsors/eersoy93)
[![CI](https://github.com/eersoy93/E93/actions/workflows/ci.yml/badge.svg)](https://github.com/eersoy93/E93/actions/workflows/ci.yml)
[![Latest Release](https://img.shields.io/github/v/release/eersoy93/E93?include_prereleases&sort=semver)](https://github.com/eersoy93/E93/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Erdem Ersoy's (eersoy93's) hobby operating system for old PCs.

## System Requirements

- **CPU:** Intel 80386 or compatible; no FPU needed. GRUB 2 runs on a 386 too: it is built with `-march=i386` and checks for CPUID before it uses newer instructions.
- **Memory:** 4 MB of RAM (GRUB 2 cannot load E93 with less).
- **Video:** VGA (color or monochrome). Super VGA through VBE, IBM 8514/A, IBM XGA and XGA-2 (Micro Channel) and the INMOS XGA and XGA-2 (ISA) are also used (8514/A and XGA are untested on real hardware; XGA is tested in 86Box). Without a VGA, the IBM MCGA (its CGA modes, 640x480 with 2 colors and 320x200 with 256), the MDA, CGA (also the Plantronics ColorPlus with its 320x200 16 color and 640x200 4 color modes) and EGA are used, their modes set by the video BIOS, and the IBM Professional Graphics Controller (PGC) beside its CGA emulation, at 640x480 through its commands. The Hercules Graphics Card, Graphics Card Plus and InColor Card add a 720x348 graphics mode (monochrome, or 16 colors on the InColor), and the Olivetti M24 and AT&T 6300 video and the Olivetti Graphics Card (OGC) add 640x400 with 2 colors (mode 40h) and text with 8x16 characters; an Olivetti card is found only with a color display (MCGA, MDA, CGA, ColorPlus, EGA, PGC, Hercules and Olivetti are untested on real hardware and in emulators; QEMU has none of them).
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
- **RAM disk:** the menu entry "E93 (80x25 Text, RAM Disk)" of both images also loads a writable 64 MB RAM disk (`/boot/ramdisk.img`, an empty FAT16 volume), which E93 sees as `Z:`. This entry needs more than 64 MB of RAM; GRUB 2 cannot load the RAM disk with less. What is written to it is lost when the computer is turned off or restarted; the file on the image is not changed.
- **Serial console:** the menu entry "E93 (80x25 Text, Serial Console COM1)" also shows the text of the screen on COM1 at 9600 baud, 8N1 (`console=com1,9600`; `console=comN[,baud]` takes COM1-COM4 and the rates that divide 115200), with ANSI colors and cursor moves, and takes the keys of a VT100, VT220 or xterm compatible terminal there as if they were typed on the keyboard (Enter, Backspace, the arrow keys, Home, End, Insert, Delete, Page Up, Page Down, F1-F4, Esc and Ctrl+C). The terminal should have at least as many columns and rows as the screen (80x25). At 9600 baud about 1000 characters go out a second, and E93 waits for them, so a full screen takes about 2 seconds. Graphics are not sent. `SERDEVS` lists the serial ports (COM1-COM4: those of the BIOS data area, then the standard ones at 3F8h, 2F8h, 3E8h and 2E8h), their UARTs (8250, 16450, 16550 or 16550A), their settings and which one is the console.

The applications are in `/apps` on both images: `RUN \APPS\E93HELLO` prints Hello, World!, `RUN \APPS\E93DEMO` shows the graphics library in the current video mode (or in the default graphics mode from a text mode), and `RUN \APPS\E93FILES` tries the file calls in the current directory (it makes, reads, lists, renames and deletes `FTEST.TXT` and `FTESTDIR` there, and prints a PASS line for each part; on a CD it checks that nothing can be written).

`RUN \APPS\E93EDIT [file]` (or `\APPS\E93EDIT [file]`) is a full-screen text editor. The arrow keys, Home, End, Page Up and Page Down move the cursor, Insert switches between inserting and typing over, F4 deletes a line, F1 shows the keys, F2 saves the file and Esc quits (it asks whether to save the changes). A file can have up to 180224 bytes (176 KB); a larger one is not opened. The line endings of the file (CRLF or LF, shown in the status row) are kept, and so are tabs and the bytes 80h-FFh (shown as Latin-1). A save writes the text to `NAME.$$$` first and then replaces the file with it. The text after the application's path on the `RUN` line (in double quotes if the path has blanks) is the application's arguments.

`RUN \APPS\E93PAINT [file]` is a paint program for the mouse in the default graphics mode (640x480 on a VGA). The tool bar has Pen, Line, Rect, Circle, Fill, Clear, Save and Quit, and the palette at the bottom the 16 colors. The pen draws while the left button is held; a line, a rectangle and a circle take two clicks (the circle's center and then a point of its edge), and the right button forgets the first one; Fill fills the area of one color under the pointer. The keys P, L, R, c, f choose the tools, X clears the picture, S saves it, Esc or Q quits, and the hexadecimal digits 0-9 and A-F choose the colors (C and F with Shift, as c and f are tools). Without a mouse the arrow keys move the pointer, Space clicks and Enter holds the button down or lets it go. Save writes the picture (without the tool bar and the palette) to the file as a 4-bit BMP file, `PAINT.BMP` in the current directory without a file; a drive that cannot be written is shown in the status text. The picture is at most 640x480: in a larger mode, the top left part is used.

**Mouse:** E93 has a PS/2 mouse driver (`src/drivers/mouse.c`), which it starts when the BIOS reports a PS/2 mouse (bit 2 of the equipment word). Applications in the foreground read it in a graphics mode through the system call `E93_SYS_MOUSE` (`e93_mouse()` of `src/user/e93.h`), which can also wait for the mouse or a key. Serial mice are not supported: the serial ports belong to the serial console, and only the decoder of the Microsoft serial mouse's packets is written (`src/drivers/mouse_decode.c`, tested on the host).

Applications can open, read, write, list, rename and delete files and directories through system calls (`src/user/e93.h`). A file can be read by several handles at the same time, or written by one; writing always adds at the end of the file. A file that is open cannot be deleted, renamed or overwritten, so `DEL`, `MOVE` and `COPY` say "The file is in use" for it until the application closes it or ends.

The shells and the applications run in user mode as processes, at the same time (preemptive multitasking: the timer switches between them), each in an address space of its own (paging). `RUN /B <file>` runs an application in the background: the shell goes on at once, and the application gets no keys and cannot draw graphics. `TASKLIST` lists the processes, and `TASKKILL` or `KILL` ends one with the ones that it started.

Batch files (`.BAT`) are text files of command lines, which the shell runs one at a time: type the name of one (`TEST` runs `TEST.ELF`, or else `TEST.BAT`) or `RUN TEST.BAT`, with arguments that it gets as `%1` to `%9` (`%0` is its path). They use `ECHO` (`ON`, `OFF`, a text, or `ECHO.` for an empty line; `@` before a line does not show it), `REM`, `:LABEL` and `GOTO`, `IF [NOT] EXIST`, `IF [NOT] ERRORLEVEL n` (the exit code of the last application), `IF [NOT] a==b`, `CALL` (another batch file, which comes back; at most 4 at once), `SHIFT`, `PAUSE` and the variables of `SET` (`%NAME%`; `%%` is one `%`). Ctrl+C asks whether to stop the batch files. Each shell has its own variables: a shell that `SHELL` starts begins without any. At startup, the first shell runs `\AUTOEXEC.BAT` of the drive that E93 started from, if it is there (neither image has one).

`A:` and `B:` are the floppy drives, hard disk volumes start at `C:`, and the CD-ROM gets the next letter (at least `D:`). The CD-ROM is the current drive at startup.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). The sources used are in [REFERENCES.md](REFERENCES.md).

**NOTE:** AI is also used in this project. See [CLAUDE.md](CLAUDE.md) for details.

## Copyright and License

Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).

E93 is licensed under the MIT License; see [LICENSE](LICENSE) (on the images as `/docs/license.txt`). The images also contain files under other licenses:

- **GNU GRUB 2** (GPLv3 or later): its boot images, core image and, on the CD, its modules are taken from the host (`grub-pc-bin`) by the build. It is a separate program; E93's own code stays MIT licensed. Its source code is available from https://www.gnu.org/software/grub/ and from the host's distribution (`apt source grub2`). See [LICENSE.GPLv3](LICENSE.GPLv3) (`/docs/gplv3.txt`).
- **The PCI ID database** (`src/data/pci.ids`, `/etc/pci.ids`) from [The PCI ID Repository](https://pci-ids.ucw.cz/), copyright Martin Mares and Albert Pool, distributed under the 3-clause BSD License (its header also allows the GPL v2 or later). See [LICENSE.BSD-3-Clause](LICENSE.BSD-3-Clause) (`/docs/bsd3.txt`).
- **Fonts** (`src/data/fonts`, built into `E93.elf`): `moderndos-8x*.hex` are converted from the [Modern DOS](https://www.dafont.com/modern-dos.font) fonts by Jayvee Enaguas (HarvettFox96), CC0 1.0; `unscii-*.hex` are the [Unscii](https://github.com/viznut/unscii) fonts by Viznut, public domain (or CC0). The GPL licensed unscii-16-full is not used. See [LICENSE.CC0-1.0](LICENSE.CC0-1.0) (`/docs/cc0.txt`).
