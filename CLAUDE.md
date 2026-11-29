# CLAUDE.md

This file tells Claude Code how to work in the E93 repository.

## Project

E93 is a hobby operating system for old PCs (i386 and later), written in C and
NASM assembly and booted by GRUB 0.97 from an ISO image.

- `src/` holds the kernel: `cpu/`, `drivers/`, `fs/`, `libc/`, `shell/`, `win32/`.
- `src/boot/hybrid_mbr.asm` is the first sector of `E93.iso` (assembled to
  `src/gen/hybrid_mbr.bin`, put in by xorriso with a partition table), so
  that the image also boots when it is written as it is to a USB stick or a
  hard disk (Rufus's DD mode). It loads `stage2_eltorito` as an El Torito
  BIOS would and gives it the disk as a CD drive (`E0h`) through INT 13h.
  Its code must fit in 440 bytes; nasm stops the build otherwise.
- `src/data/pci.ids` is the PCI ID database from https://pci-ids.ucw.cz/,
  used under the 3-clause BSD license (`LICENSE.BSD-3-Clause`). It is copied
  to the CD as `/etc/pci.ids`; do not add the project header to it.
- `src/data/fonts/` holds the fonts in the `.hex` format: Modern DOS
  (`moderndos-8x*.hex`, CC0 1.0, converted from TrueType with
  `tools/ttf2hex.py`) for text modes and Unscii (`unscii-*.hex`, public
  domain) for graphics modes. `tools/fontgen.py` makes `src/gen/font_data.c`
  from them during the build. Do not add the project header to them.
- The license files are copied to the CD with 8.3 names, so that the shell's
  `DIR` and `TYPE` commands show the same names: `LICENSE` as
  `/docs/license.txt`, `LICENSE.GPLv2` as `/docs/gplv2.txt`,
  `LICENSE.BSD-3-Clause` as `/docs/bsd3.txt` and `LICENSE.CC0-1.0` as
  `/docs/cc0.txt`.
- `src/gen/` holds the files made during the build: `font_data.c` and
  `git_hash.h` (written by `src/Makefile` itself when make reads it, shown by
  the `VER` command). The version number is in `src/shell/version.h`.
- A shell command is one entry in the `commands[]` table of
  `src/shell/command.c`, in alphabetical order, with its description, usage
  and argument help for `HELP`. Output that can be longer than a screen goes
  through the pager (`src/libc/pager.h`); switches such as `/V` are parsed
  with `src/libc/switches.h`.
- Storage drivers register their devices through the block device layer
  (`src/drivers/block.h`) and return error codes; they do not print. The
  file systems (ISO 9660 with Rock Ridge and Joliet, UDF, FAT12/16/32,
  exFAT, FATX and XTAF) are behind the VFS (`src/fs/vfs.h`). `fs/cd_volume.c`
  chooses between UDF and ISO 9660 for the CD-ROM.
- Drive letters: `A:` and `B:` are the floppy drives, the hard disk volumes
  get `C:` onward (disks by IDE slot, volumes in partition table order), and
  the CD-ROM gets the next letter and is the current drive at startup.
- The decoding code that has no hardware access (`cpu_decode.c`,
  `memory_map.c`, `isa_decode.c`, `isapnp.c`, `pci_decode.c`,
  `ata_identify.c`, `floppy_decode.c`, `line_edit.c`, `src/fs/`) is tested on
  the host; keep hardware access out of it.
- The floppy driver's ISA DMA buffer is a static area of the kernel image,
  which must stay below 16 MB. E93 must still boot with 2 MB of RAM.
- Some source files have CRLF line endings; keep the line endings of the
  file being edited.
- `tests/` holds the host-side unit tests (`test_libc.c` for the C library
  and the decoding code, `test_font.c` for the font data, `test_iso9660.c`
  for the ISO 9660 and pci.ids code, which reads `src/E93.iso`, and
  `test_fs.py` with `fs_tool.c` for the partition and file system code on
  disk images; `exfat_image.py` and `fatx_image.py` make and check exFAT,
  FATX and XTAF images; `test_cd.py` for the CD-ROM file systems, with
  `udf_image.py` making UDF images) and the QEMU boot test (`boot_test.py`), which also boots
  with other CPUs, memory sizes, ISA devices, hard disks and floppy disks.
  `make -C tests sanitize` runs the host tests with ASan and UBSan.
- The tests need `dosfstools`, `mtools`, `fdisk` (for `sfdisk`),
  `exfatprogs` and `genisoimage` on the host; the tests of a missing tool are
  skipped. `make test` takes about 4 minutes.
- `.github/workflows/ci.yml` runs the same build and tests on every push.

The kernel is built with `-march=i386 -Werror`: the code must compile without
warnings and must not need instructions newer than the 386.

Every source file starts with the project header (DESCRIPTION, AUTHOR,
COPYRIGHT, LICENSE). Keep it in new files.

## Commands

Run these from the `src/` directory:

- `make iso`: build `E93.iso`
- `make test`: build the ISO, run the C library unit tests and the QEMU boot test
- `make run`: boot the ISO in QEMU (opens a window)
- `make clean`: remove the build outputs

## Required checks after every code change

When a response adds, removes or changes any code (C, assembly, headers,
Makefiles, linker script, GRUB menu or tests), do all three steps below before
the response ends. Do them again after each round of changes, even small ones.
Skip them only when the response changed nothing but documentation.

### 1. Run the tests

```bash
make -C src test
```

All unit tests and the boot test must pass. If a test fails, fix the cause and
run the tests again. Do not end the response with failing tests without saying
so clearly, together with the failing output.

### 2. Try the OS with `make run`

`make run` starts QEMU and keeps running until its window is closed, so run it
with a time limit:

```bash
timeout 30 make -C src run
```

Exit code 124 means QEMU booted and ran until the time limit, which is the
expected result. Any other exit code, or an error from the build or from QEMU,
means the run failed: investigate and fix it. Report what happened in the
response.

### 3. Plagiarism check

Review every line added or changed in the response (`git diff` and any new
files) for copied code:

- The code must be original. It must not be copied, or copied with only
  renamed identifiers, from os-tutorial, The Little Book About OS Development,
  the OSDev forum, Linux, other hobby OS projects, Stack Overflow or any other
  source, except the public domain and CC0 sources described below.
- os-tutorial is a tutorial that E93 was started from, so the code already in
  the repository that follows it is accepted and is not a finding. From now
  on, no new code may be copied or adapted from os-tutorial.
- Code from the OSDev Wiki, or from any other source released into the public
  domain or under CC0, may be used and adapted. It is not a plagiarism
  finding, but the source must be listed in
  `REFERENCES.md`.
- Using a reference for facts (port numbers, register layouts, PCI IDs,
  hardware sequences, ISO 9660 structures) is fine; the code that uses those
  facts must be written for E93.
- If a non-trivial idea or algorithm was taken from a source, make sure the
  source is listed in `REFERENCES.md`.
- No code may be added under a license incompatible with E93's MIT license.
  The one exception is the GNU GPLv2 code taken from GNU GRUB 0.97
  (`bin/stage2_eltorito`, `src/shell/mb_header.h`, `src/shell/mb_info.h`).
  Because these files are part of the build, `E93.elf` and `E93.iso` are
  GPLv2 licensed, as the README says. Do not add other GPLv2 code without the
  user's approval; if it is approved, list the file in the GPLv2 note of
  `README.md`.

At the end of the response, state the result of the check: either that no
copied code was found, or which parts look copied and how they were rewritten.
