# Contributing to E93

Thank you for your interest in E93! E93 is a hobby operating system for old
PCs (i386 and later), written in C and NASM assembly and booted by GRUB 2
from a CD image (`E93.iso`) or a hard disk image (`E93.img`). This document explains how to set up the project, what the
code must look like and what to check before you send a change.

## Getting Started

In [Pardus 25](https://www.pardus.org.tr/) or Debian 13, install the GCC x86
cross compiler, NASM, xorriso, QEMU, Python 3, GRUB 2 for BIOS PCs and the
FAT tools that make the hard disk image:

```bash
sudo apt install build-essential nasm qemu-system-x86 gcc-i686-linux-gnu xorriso python3 grub-pc-bin grub-common dosfstools mtools
```

Run these commands from the `src/` directory:

- `make iso`: build `E93.iso`
- `make img`: build `E93.img` (does not start QEMU)
- `make test`: build both images, run the unit tests and the QEMU boot test
- `make run`: boot QEMU with both images: the CD (booted) and `E93.img` as
  the hard disk (opens a window)
- `make run-iso`, `make run-img`: boot only one of the images
- `make clean`: remove the build outputs (`build/`)

The build puts everything that it makes in `build/` at the top of the
repository: the objects, `E93.elf`, `E93.iso`, `E93.img` and the host tests.
QEMU is opened with `-display sdl`.

## Repository Layout

- `src/` holds the kernel: `cpu/`, `drivers/`, `fs/`, `libc/`, `shell/` and
  `win32/`.
- GRUB 2 is taken from the host (`/usr/lib/grub/i386-pc`) when the images
  are made. Both use the menu `src/grub.cfg`. `E93.iso` starts with GRUB 2's
  `boot_hybrid.img`, so it also boots from a USB stick or a hard disk that it
  is written to as it is (such as with Rufus in DD mode). `tools/mkimg.py`
  puts `E93.img` together: a 1 GB disk with GRUB 2 in the first 1 MB and a
  FAT32 partition after it, which mkfs.fat and mtools make in the image.
- E93 needs 4 MB of RAM (GRUB 2 cannot load it with less).
- `src/data/pci.ids` is the PCI ID database from
  [The PCI ID Repository](https://pci-ids.ucw.cz/), used under the 3-clause
  BSD license (`LICENSE.BSD-3-Clause`). It is copied to the CD as
  `/etc/pci.ids`. Do not add the project header to it.
- `src/data/fonts/` holds the fonts in the `.hex` format (one
  `codepoint:bitmap` line per glyph): Modern DOS (`moderndos-8x16.hex`,
  `moderndos-8x8.hex`, CC0 1.0, converted from its TrueType files with
  `tools/ttf2hex.py`) for text modes and Unscii (`unscii-16.hex`,
  `unscii-8.hex`, public domain) for graphics modes. `tools/fontgen.py` makes
  `build/gen/font_data.c` from them when the kernel is built. Do not add the
  project header to them.
- The license files are copied to the CD and to `E93.img` with 8.3 names,
  so that the shell's `DIR` and `TYPE` commands show the same names:
  `LICENSE` as `/docs/license.txt`, `LICENSE.GPLv3` (for GRUB 2) as
  `/docs/gplv3.txt`,
  `LICENSE.BSD-3-Clause` as `/docs/bsd3.txt` and `LICENSE.CC0-1.0` as
  `/docs/cc0.txt`.
- `tests/` holds the host-side unit tests (`test_libc.c` for the C library,
  `test_font.c` for the font data, `test_iso9660.c` for the ISO 9660 and
  pci.ids code, which reads `src/E93.iso`, `test_fs.py` for the partition and
  disk file system code, `test_cd.py` for the CD-ROM file systems) and the
  QEMU boot test (`boot_test.py`). The file system tests need `dosfstools`,
  `mtools`, `fdisk`, `exfatprogs` and `genisoimage`.
- `.github/workflows/ci.yml` runs the same build and tests on every push and
  pull request.

## Coding Rules

### The 386 target

The kernel is built with `-march=i386 -Werror`. Your code must compile without
warnings and must not need instructions newer than the 386.

### The project header

Every source file starts with the project header. Keep it in new files, and
put your own name in the AUTHOR and COPYRIGHT lines if you wrote the file.

C and header files:

```c
/* DESCRIPTION: E93 Example Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */
```

Assembly files:

```nasm
; DESCRIPTION: E93 Example Assembly File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.
```

Python files use the same lines with `#` comments.

### Style

Follow the style of the code around your change: 4-space indentation, braces
on their own lines and short comments that explain what the code does.

## Checks Before Sending a Change

When you add, remove or change any code (C, assembly, headers, Makefiles, the
linker script, the GRUB menu or tests), do all three steps below. Do them
again after each round of changes, even small ones. You can skip them only
when you changed nothing but documentation.

### 1. Run the tests

```bash
make -C src test
```

All unit tests and the boot test must pass. If a test fails, fix the cause and
run the tests again. If you cannot make a test pass, say so clearly in your
pull request and include the failing output.

### 2. Try the OS in QEMU

```bash
make -C src run
```

Check that E93 boots and that your change works in the shell, then close the
QEMU window. To run it for a fixed time without a window to close, use:

```bash
timeout 30 make -C src run
```

Exit code 124 means QEMU booted and ran until the time limit, which is the
expected result. Any other exit code, or an error from the build or from QEMU,
means the run failed and must be fixed.

### 3. Check for copied code

Review every line you added or changed (`git diff` and any new files):

- The code must be original. It must not be copied, or copied with only
  renamed identifiers, from os-tutorial, The Little Book About OS Development,
  the OSDev forum, Linux, other hobby OS projects, Stack Overflow or any other
  source, except the public domain and CC0 sources described below.
- E93 was started from [os-tutorial](https://github.com/cfenollosa/os-tutorial),
  so the code already in the repository that follows it is accepted. No new
  code may be copied or adapted from os-tutorial.
- Code from the [OSDev Wiki](https://wiki.osdev.org/), or from any other source
  released into the public domain or under CC0, may be used and adapted, but
  the source must be listed in `REFERENCES.md`.
- Using a reference for facts (port numbers, register layouts, PCI IDs,
  hardware sequences, ISO 9660 structures) is fine; the code that uses those
  facts must be written for E93.
- If you took a non-trivial idea or algorithm from a source, list the source
  in `REFERENCES.md`.

## Licensing

E93 is licensed under the MIT License (see `LICENSE`). By contributing, you
agree that your contribution is licensed under the MIT License.

No code may be added under a license incompatible with the MIT License.
`E93.elf` has no GPL code. GRUB 2 (GPLv3) is put on the images from the host
as a separate program, as the README says; do not copy GRUB 2 code or
binaries into the repository. Do not add GPL code without the maintainer's
approval; if it is approved, add a license note for it to `README.md`.

## Using AI Tools

You may use AI tools (for example Claude Code, GitHub Copilot or ChatGPT)
when you work on E93. The same rules apply to code written with their help:

- You are responsible for every line you send. Read and understand the code
  before you send it.
- The code must follow the coding rules above, and all three checks must pass.
- AI tools can reproduce code from their training data, so do the copied-code
  check carefully for AI-written code too.
- `CLAUDE.md` gives Claude Code the same instructions as this document, so it
  runs the checks on its own.
- Say in the pull request which AI tools you used.

## Commits and Pull Requests

- Write short commit messages in English, in the imperative mood, for example
  "Add the CD and PWD shell commands".
- Keep each pull request about one change.
- In the pull request, say what you changed, how you tested it (the tests and
  the QEMU run) and the result of the copied-code check.
- GitHub Actions runs the build and tests on every pull request; they must
  pass before the change is merged.
