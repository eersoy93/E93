#!/usr/bin/env python3
# DESCRIPTION: E93 QEMU Boot Test
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.
#
# Boots the E93 ISO in QEMU without a display, types shell commands through
# the QEMU monitor and checks the text in VGA memory (0xB8000). Graphics
# modes and the fonts are checked with screenshots of the QEMU display.
#
# Usage: boot_test.py path/to/E93.iso [path/to/E93.img]

import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import time

import udf_image

VGA_TEXT_ADDRESS = 0xB8000
MONO_TEXT_ADDRESS = 0xB0000   # VGA mode 07h (VIDMODE 9)

REPOSITORY_DIRECTORY = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
FONTS_DIRECTORY = os.path.join(REPOSITORY_DIRECTORY, "src", "data", "fonts")

# The UTF-8 text of /boot/unicode.txt, and how text modes show it with
# code page 437: characters that it does not have become '?'
UNICODE_TEXT = "Unicode: \u00e7\u011f\u0131\u00f6\u015f\u00fc \u00c7\u011e\u0130\u00d6\u015e\u00dc \u20ac"
UNICODE_TEXT_CP437 = "Unicode: \u00e7??\u00f6?\u00fc \u00c7??\u00d6?\u00dc ?"

# The pager (src/libc/pager.h) shows this on the last row when the screen is
# full of new output, and waits for a key: Q stops, other keys go on
PAGER_PROMPT = "-- Press a key for more, Q to stop --"

# What HELP prints for each command, in its order
HELP_LINES = [
    "AUDIODEVS: Lists the audio devices and their drivers.",
    "AUDIOTEST: Plays a test sound on the audio devices.",
    "BEEP: Beeps from the PC speaker.",
    "CD: Changes the current directory.",
    "CLS: Clears the screen.",
    "COPY: Copies files.",
    "DEL: Deletes files.",
    "DELETE: Deletes files (same as DEL).",
    "DIR: Lists a directory.",
    "DRIVES: Lists the drives, their file systems and free space.",
    "END: Leaves this shell and goes back to the shell that started it.",
    "EXIT: Leaves this shell (same as END).",
    "HELP: Lists the commands or shows how a command is used.",
    "IDEDEVS: Lists IDE devices.",
    "ISADEVS: Lists ISA devices and their ports.",
    "KILL: Ends a process (same as TASKKILL).",
    "MD: Makes a directory (short for MKDIR).",
    "MEM: Shows the total, used and free memory.",
    "MEMMAP: Shows the BIOS memory map and where E93 is in it.",
    "MKDIR: Makes a directory.",
    "MOVE: Moves or renames files and directories.",
    "NEWFILE: Makes a new file.",
    "PAGE: Requests a kernel allocation.",
    "PCIDEVS: Lists PCI devices.",
    "PWD: Prints the current directory.",
    "RD: Removes an empty directory (short for RMDIR).",
    "REBOOT: Restarts the computer (same as SHUTDOWN /R).",
    "RMDIR: Removes an empty directory.",
    "RUN: Runs an application in user mode.",
    "SHELL: Starts a new shell; END or EXIT goes back to this one.",
    "SHOWCPU: Shows the brand, model, speed and FPU of the CPU.",
    "SHUTDOWN: Turns off or restarts the computer.",
    "TASKKILL: Ends a process and the processes that it started.",
    "TASKLIST: Lists the processes.",
    "TYPE: Prints a text file.",
    "VER: Shows the version of E93.",
    "VIDMODE: Lists or sets the video modes.",
]

# What VER /V shows after the version and the git hash
VER_LICENSE_LINES = [
    "Licenses:",
    "  E93's own code: MIT License (/docs/license.txt)",
    "  GRUB 2 on the CD and on E93.img: GNU GPLv3 (/docs/gplv3.txt)",
    "  /etc/pci.ids: 3-clause BSD License (/docs/bsd3.txt)",
    "  Modern DOS fonts (text modes): CC0 1.0 (/docs/cc0.txt)",
    "  Unscii fonts (graphics modes): Public domain",
]

# What SHOWCPU shows for the CPU models of QEMU (TCG): the -cpu option
# (None for QEMU's default, qemu32), the brand, the model, whether the speed
# is an estimate (without a TSC), lines that SHOWCPU /V shows, and feature
# flags that it must and must not list. The extra boots with older CPU
# models run the paths for CPUs without a TSC and of other vendors.
SHOWCPU_DEFAULT = (None, "Intel", "QEMU Virtual CPU version 2.5+", False,
                   ["Vendor string: GenuineIntel",
                    "Family 6, model 6, stepping 3 (signature 0x663)",
                    "Brand string: QEMU Virtual CPU version 2.5+",
                    "FPU type: 387 or later",
                    "Speed measurement: TSC against the PIT"],
                   ["FPU", "TSC", "CMOV", "SSE2"], ["3DNOW"])
SHOWCPU_OLDER_MODELS = [
    ("486", "Intel", "486DX4", True,
     ["CPUID: Yes, highest leaf 0x1",
      "Vendor string: GenuineIntel",
      "Family 4, model 8, stepping 0 (signature 0x480)",
      "FPU type: 387 or later",
      "Speed measurement: Timing loop against the PIT (no TSC)"],
     ["FPU"], ["TSC", "CMOV", "MMX"]),
    ("pentium", "Intel", "Pentium MMX (P55C)", False,
     ["CPUID: Yes, highest leaf 0x1",
      "Family 5, model 4, stepping 3 (signature 0x543)",
      "Speed measurement: TSC against the PIT"],
     ["FPU", "TSC", "CX8", "MMX"], ["CMOV", "SSE"]),
    ("athlon", "AMD", "QEMU Virtual CPU version 2.5+", False,
     ["Vendor string: AuthenticAMD",
      "Family 6, model 2, stepping 3 (signature 0x623)",
      "Speed measurement: TSC against the PIT"],
     ["FPU", "TSC", "MMX", "MMXEXT", "3DNOW"], []),
]

# The speed in MHz must be in this range: the host's speed is not known
SHOWCPU_SPEED_RANGE = (1, 100000)

# The types of MEMMAP, from src/libc/memory_map.c
MEMMAP_TYPES = ["Available", "Reserved", "ACPI reclaimable", "ACPI NVS", "Bad memory", "Disabled",
                "Persistent memory"]

# The extra boots with other RAM sizes (-m, in MB): the 4 MB that the README
# gives as the least E93 needs (GRUB 2 cannot load E93 with less), and more
# than 4 GB, which a 32-bit kernel without PAE cannot use all of. QEMU's
# default is 128 MB.
MEMORY_DEFAULT_MB = 128
MEMORY_SMALL_MB = 4
MEMORY_LARGE_MB = 4608

# ISADEVS: the rows of the device table that every boot has, by their ports:
# the IRQ, the DMA channel and the device's text. Only the cards in the ISA
# slots are listed, so the default machine has none. The extra boot has no
# PCI bus (-machine isapc) and the ISA cards of ISADEVS_EXTRA_DEVICES.
ISADEVS_COMMON_ROWS = {}
ISADEVS_EMPTY_LINE = "No ISA devices were found."

# The startup line of the floppy driver, which does not show what it found
FLOPPY_STARTUP_LINE = "Detecting the floppy drives..."
# The line after it, before the CD-ROM and the hard disks are mounted
MOUNT_STARTUP_LINE = "Mounting the file systems..."
# The line of the kernel before it starts the first shell
SHELL_STARTUP_LINE = "Starting the shell..."

ISADEVS_HEADER = "I/O Ports      IRQ DMA  Device"
ISADEVS_PNP_LINE = "ISA Plug and Play: No cards answered the isolation (read port 20B)"

# What ISADEVS must not show: the parts of the motherboard, VGA, the
# interfaces that need not be cards (the IDE channels, the floppy disk
# controller, the serial and parallel ports, which every boot has) and the
# notes and columns that it showed before
ISADEVS_NOT_SHOWN = ["DMA controller", "DMA page registers", "Interrupt controller", "Timer", "PC speaker",
                     "Keyboard controller", "Real-time clock", "VGA", "BIOS equipment:", "Not found:",
                     "Not probed:", "Found", "detected", "standard", "PS/2 mouse", "IDE channel",
                     "Floppy controller", "Serial port", "Parallel port", "COM", "LPT"]

# The ISA cards of the extra boot: the QEMU device, its options and its row.
# -serial and -parallel twice give COM1 and COM2, LPT1 and LPT2, which have
# no row (None): they must not be listed. A boot without the card must not
# show its name.
ISADEVS_NE2000_MAC = "52:54:00:E9:30:01"
ISADEVS_EXTRA_DEVICES = [
    ("sb16", ["-device", "sb16,audiodev=snd"],
     "220-22F", ("5", "1", "Sound Blaster 16, DSP 4.05, 16-bit DMA 5, IRQ/DMA from its mixer")),
    ("adlib", ["-device", "adlib,audiodev=snd"],
     "388-38B", ("-", "-", "FM synthesizer (AdLib compatible), OPL2 or OPL3")),
    ("ne2k_isa", ["-device", "ne2k_isa,iobase=0x300,irq=9,mac=" + ISADEVS_NE2000_MAC.lower()],
     "300-31F", ("-", "-", "Ethernet (NE2000 compatible), MAC " + ISADEVS_NE2000_MAC)),
    ("isa-serial", ["-serial", "null", "-serial", "null"],
     "2F8-2FF", None),
    ("isa-parallel", ["-parallel", "null", "-parallel", "null"],
     "278-27F", None),
]

# Devices that no boot has: ISADEVS must never show them
ISADEVS_ABSENT_NAMES = ["Game port", "MIDI interface"]

# PCIDEVS /V on QEMU's default machine: lines that each device's block must
# have. The addresses, sizes and IRQs are checked against "info pci" of the
# QEMU monitor instead, since the BIOS chooses them.
PCIDEVS_DEFAULT_LINES = {
    "00:00.0": ["00:00.0 8086:1237 Intel Corporation 440FX - 82441FX PMC [Natoma]",
                "  Class: 06 Bridge; subclass 00 Host bridge; interface 00",
                "  Revision: 02; header type 00: device",
                "  Subsystem: 1AF4:1100 Red Hat, Inc. Qemu virtual machine",
                "  Command: 0x0103 (I/O, memory, SERR#)",
                "  Status: 0x0000 (DEVSEL fast)",
                "  BAR sizes: not read (host bridge)",
                "  Capabilities: none"],
    "00:01.0": ["00:01.0 8086:7000 Intel Corporation 82371SB PIIX3 ISA [Natoma/Triton II]",
                "  Class: 06 Bridge; subclass 01 ISA bridge; interface 00",
                "  Revision: 00; header type 80: device, multi-function",
                "  BARs: none"],
    "00:01.1": ["00:01.1 8086:7010 Intel Corporation 82371SB PIIX3 IDE [Natoma/Triton II]",
                "  Class: 01 Mass storage controller; subclass 01 IDE interface; interface 80 "
                "ISA Compatibility mode-only controller, supports bus mastering",
                "  Status: 0x0280 (fast back-to-back, DEVSEL medium)"],
    "00:01.3": ["00:01.3 8086:7113 Intel Corporation 82371AB/EB/MB PIIX4 ACPI",
                "  Class: 06 Bridge; subclass 80 Bridge; interface 00"],
    "00:02.0": ["00:02.0 1234:1111 Unknown Vendor and Device",
                "  Class: 03 Display controller; subclass 00 VGA compatible controller; interface 00 VGA controller",
                "  Subsystem: 1AF4:1100 Red Hat, Inc."],
    "00:03.0": ["00:03.0 8086:100E Intel Corporation 82540EM Gigabit Ethernet Controller",
                "  Class: 02 Network controller; subclass 00 Ethernet controller; interface 00",
                "  Subsystem: 1AF4:1100 Red Hat, Inc. QEMU Virtual Machine"],
}

# The devices that the boot with more RAM adds: a PCI-to-PCI bridge with an
# e1000e card behind it, and a virtio device with a 64-bit BAR, which have
# capabilities. They are left out when QEMU does not have them.
PCIDEVS_EXTRA_DEVICES = [
    ("pci-bridge", ["-device", "pci-bridge,id=bridge1,chassis_nr=1"],
     "00:04.0", ["00:04.0 1B36:0001 Red Hat, Inc. QEMU PCI-PCI bridge",
                 "  Class: 06 Bridge; subclass 04 PCI bridge; interface 00 Normal decode",
                 "  Revision: 00; header type 01: PCI-to-PCI bridge",
                 "  Buses: primary 00, secondary 01, subordinate 01"],
     ["MSI", "PCI Hot-Plug"]),
    ("e1000e", ["-device", "e1000e,bus=bridge1,addr=1"],
     "01:01.0", ["01:01.0 8086:10D3 Intel Corporation 82574L Gigabit Network Connection",
                 "  Class: 02 Network controller; subclass 00 Ethernet controller; interface 00"],
     ["Power Management", "MSI", "PCI Express", "MSI-X"]),
    ("virtio-rng-pci", ["-device", "virtio-rng-pci,addr=5"],
     "00:05.0", ["00:05.0 1AF4:1005 Red Hat, Inc. Virtio RNG"],
     ["MSI-X", "Vendor Specific"]),
]

# IDEDEVS: the devices of a boot, by their slot (channel * 2 + drive), with
# the rest of their first line, the lines that IDEDEVS shows for them, and
# lines that IDEDEVS /V must show (with the rows that go on from a line
# joined to it). "{bus_master}" is replaced by the ports of the bus master
# registers of the channel, which the BIOS puts in BAR4 of the PIIX IDE
# function. The firmware revision of QEMU's devices is its version.
IDEDEVS_CDROM = (2, "Secondary master, ATAPI CD-ROM drive", ["  Model: QEMU DVD-ROM"], [
    "  Channel: secondary, compatibility mode (fixed), ports 0x170-0x177 and 0x376, IRQ 15, "
    "bus master ports {bus_master}",
    "  Controller: PCI 00:01.1, 8086:7010 Intel Corporation 82371SB PIIX3 IDE [Natoma/Triton II]",
    "  Model: QEMU DVD-ROM",
    "  Serial number: QM00003",
    "  Packet device: CD-ROM drive, 12-byte packets, removable media",
])

# The disks of the boot with 4.5 GB: the name of the raw (sparse) image
# file, its size, the QEMU device and the IDEDEVS entry. The second disk is
# larger than 28-bit LBA can address (128 GiB), with 4 KB physical sectors.
IDEDEVS_DISKS = [
    ("disk0", 64 << 20, "ide-hd,bus=ide.0,unit=0,model=E93 Test Disk,serial=E93SERIAL0,ver=1.2,rotation_rate=1",
     (0, "Primary master, ATA disk", ["  Model: E93 Test Disk", "  Size: 131072 sectors, 64 MB"], [
         "  Channel: primary, compatibility mode (fixed), ports 0x1F0-0x1F7 and 0x3F6, IRQ 14, "
         "bus master ports {bus_master}",
         "  Model: E93 Test Disk",
         "  Serial number: E93SERIAL0",
         "  Firmware revision: 1.2",
         "  Capacity: 131072 sectors, 64 MB",
         "  LBA: 48-bit, 131072 sectors; 28-bit, 131072 sectors",
         "  CHS: 130/16/63 (default), 130/16/63 (current, 131040 sectors)",
         "  Sector size: 512 bytes logical, 512 bytes physical",
         "  Rotation: none (solid state)",
     ])),
    ("disk1", 200 << 30, "ide-hd,bus=ide.0,unit=1,serial=E93BIG1,physical_block_size=4096,rotation_rate=7200",
     (1, "Primary slave, ATA disk", ["  Model: QEMU HARDDISK", "  Size: 419430400 sectors, 200 GB"], [
         "  Model: QEMU HARDDISK",
         "  Serial number: E93BIG1",
         "  Capacity: 419430400 sectors, 200 GB",
         "  LBA: 48-bit, 419430400 sectors; 28-bit, 268435455 sectors",
         "  Sector size: 512 bytes logical, 4096 bytes physical",
         "  Rotation: 7200 rpm",
     ])),
    ("card", 32 << 20, "ide-cf,bus=ide.1,unit=1",
     (3, "Secondary slave, CompactFlash card", ["  Model: QEMU MICRODRIVE", "  Size: 65536 sectors, 32 MB"], [
         "  Channel: secondary, compatibility mode (fixed), ports 0x170-0x177 and 0x376, IRQ 15, "
         "bus master ports {bus_master}",
         "  Model: QEMU MICRODRIVE",
         "  Capacity: 65536 sectors, 32 MB (removable media)",
         "  LBA: 28-bit, 65536 sectors",
     ])),
]

BOOT_TIMEOUT = 90       # GRUB waits 10 seconds in its menu before booting
COMMAND_TIMEOUT = 15


class Monitor:
    """Minimal client for the QEMU human monitor over a UNIX socket."""

    def __init__(self, path, timeout=30):
        deadline = time.time() + timeout
        while True:
            try:
                self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.sock.connect(path)
                break
            except (FileNotFoundError, ConnectionRefusedError):
                self.sock.close()
                if time.time() > deadline:
                    raise RuntimeError("Could not connect to the QEMU monitor")
                time.sleep(0.2)
        self.sock.settimeout(timeout)
        self._read_until_prompt()

    def _read_until_prompt(self):
        data = b""
        while not data.endswith(b"(qemu) "):
            chunk = self.sock.recv(4096)
            if not chunk:
                raise RuntimeError("QEMU monitor closed the connection")
            data += chunk
        return data

    def command(self, text):
        self.sock.sendall(text.encode() + b"\n")
        return self._read_until_prompt()

    def close(self):
        self.sock.close()


def read_screen(monitor, dump_path, cols=80, rows=25, address=VGA_TEXT_ADDRESS):
    # The path is quoted: the monitor would read '/' as a division otherwise
    response = monitor.command('pmemsave 0x%x %d "%s"' % (address, cols * rows * 2, dump_path))
    if not os.path.exists(dump_path):
        raise RuntimeError("pmemsave failed: %s" % response.decode("ascii", "replace"))
    with open(dump_path, "rb") as dump:
        data = dump.read()
    characters = data[0::2]
    lines = [characters[i:i + cols].decode("cp437").rstrip() for i in range(0, len(characters), cols)]
    return "\n".join(lines)


# The text colors of E93 (src/drivers/screen_colors.h), as VGA attributes
GREEN = 0x02
CYAN = 0x03


def text_colors(monitor, dump_path, text, cols=80, rows=25):
    """Returns the attributes of the characters (not of the spaces) of the
    first place on the screen where the text is, within a row."""
    screen = read_screen(monitor, dump_path, cols, rows)
    with open(dump_path, "rb") as dump:
        attributes = dump.read()[1::2]
    for row, line in enumerate(screen.split("\n")):
        col = line.find(text)
        if col >= 0:
            return {attributes[row * cols + col + i] for i, character in enumerate(text) if character != " "}
    raise AssertionError("Text not on the screen: %r\n%s" % (text, screen))


def wait_for_text(monitor, dump_path, text, timeout, cols=80, rows=25, address=VGA_TEXT_ADDRESS):
    deadline = time.time() + timeout
    screen = ""
    while time.time() < deadline:
        screen = read_screen(monitor, dump_path, cols, rows, address)
        if text in screen:
            return screen
        time.sleep(0.5)
    raise AssertionError("Text not found on screen: %r\n--- Screen ---\n%s" % (text, screen))


def wait_for_screen(monitor, dump_path, check, description, timeout, cols=80, rows=25):
    """Waits until check(rows of the screen) is true."""
    deadline = time.time() + timeout
    screen = ""
    while time.time() < deadline:
        screen = read_screen(monitor, dump_path, cols, rows)
        if check(screen.split("\n")):
            return screen
        time.sleep(0.5)
    raise AssertionError("Screen does not show %s\n--- Screen ---\n%s" % (description, screen))


def read_paged_output(monitor, dump_path, end_text, timeout=COMMAND_TIMEOUT, address=VGA_TEXT_ADDRESS):
    """Reads the output of a command that may stop at the pager prompt:
    presses Space at each prompt, until end_text is on the screen without
    the prompt; end_text can also be a compiled regular expression.
    Returns the rows of all the screens, so that each line of
    the output is in them."""
    rows = []
    deadline = time.time() + timeout
    previous = None
    screen = ""
    while time.time() < deadline:
        screen = read_screen(monitor, dump_path, address=address)
        if screen != previous:
            if PAGER_PROMPT in screen:
                rows.extend(screen.split("\n"))
                previous = screen
                # The screen changes when the pager has taken the key
                monitor.command("sendkey spc")
                continue
            if end_text.search(screen) if hasattr(end_text, "search") else end_text in screen:
                rows.extend(screen.split("\n"))
                return rows
        time.sleep(0.5)
    raise AssertionError("Text not found on screen: %r\n--- Screen ---\n%s" % (end_text, screen))


def type_rows(text, cols=80):
    """Returns the screen rows that TYPE prints for an ASCII text: a tab is
    4 spaces, other control characters are '?', and long lines go on in the
    next row."""
    rows = [""]
    for character in text:
        if character == "\r":
            continue
        if character == "\n":
            rows.append("")
            continue
        if character == "\t":
            printed = "    "
        elif " " <= character <= "~":
            printed = character
        else:
            printed = "?"
        for cell in printed:
            rows[-1] += cell
            if len(rows[-1]) == cols:
                rows.append("")
    return [row.rstrip() for row in rows]


def check_pager(monitor, dump_path):
    """TYPE of a long file stops at each full screen: 24 new rows, and the
    pager prompt in the last row."""
    with open(os.path.join(REPOSITORY_DIRECTORY, "LICENSE.GPLv3")) as license_file:
        rows = type_rows(license_file.read())
    assert len(rows) > 3 * 24, "LICENSE.GPLv3 is too short for the pager test"

    type_text(monitor, "cls\n")
    type_text(monitor, "type /docs/gplv3.txt\n")
    # The command line scrolls away with the first screen of the file
    wait_for_screen(monitor, dump_path, lambda lines: lines[:24] == rows[0:24] and lines[24] == PAGER_PROMPT,
                    "the first page of gplv3.txt", COMMAND_TIMEOUT)
    monitor.command("sendkey spc")
    wait_for_screen(monitor, dump_path, lambda lines: lines[:24] == rows[24:48] and lines[24] == PAGER_PROMPT,
                    "the second page of gplv3.txt", COMMAND_TIMEOUT)
    # Q stops the output; the shell prompt takes the place of the pager prompt
    monitor.command("sendkey q")
    wait_for_screen(monitor, dump_path, lambda lines: lines[:24] == rows[24:48] and lines[24] == ">",
                    "the shell prompt after the second page", COMMAND_TIMEOUT)
    type_text(monitor, "pwd\n")
    wait_for_text(monitor, dump_path, ">pwd\nD:\\\n>", COMMAND_TIMEOUT)


def read_version():
    """Returns E93_VERSION from src/shell/version.h."""
    with open(os.path.join(REPOSITORY_DIRECTORY, "src", "kernel", "version.h")) as header:
        match = re.search(r'^#define E93_VERSION "([^"]+)"$', header.read(), re.MULTILINE)
    assert match, "E93_VERSION is not in src/shell/version.h"
    return match.group(1)


def read_git_hash():
    """Returns the git hash that the build should show, found with git
    here, apart from src/Makefile: the short hash of HEAD, "-dirty" for a
    changed working tree, or "unknown" without git."""
    def git(*arguments):
        try:
            return subprocess.run(["git", "-C", REPOSITORY_DIRECTORY] + list(arguments),
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                  check=True, universal_newlines=True).stdout.strip()
        except (OSError, subprocess.CalledProcessError):
            return None
    top = git("rev-parse", "--show-toplevel")
    if top is None or os.path.realpath(top) != os.path.realpath(REPOSITORY_DIRECTORY):
        return "unknown"
    commit = git("rev-parse", "--short=7", "HEAD")
    if not commit:
        return "unknown"
    assert re.fullmatch("[0-9a-f]{7,40}", commit), commit
    return commit + "-dirty" if git("status", "--porcelain") else commit


def check_version(monitor, dump_path):
    version_lines = "E93 version %s\nGit hash: %s\n" % (read_version(), read_git_hash())

    type_text(monitor, "cls\n")
    type_text(monitor, "ver\n")
    wait_for_text(monitor, dump_path, ">ver\n" + version_lines + ">", COMMAND_TIMEOUT)
    # The switch is case-insensitive
    for typed in ("VER /V", "ver /v "):
        type_text(monitor, "cls\n")
        type_text(monitor, typed + "\n")
        wait_for_text(monitor, dump_path,
                      ">" + typed.rstrip() + "\n" + version_lines + "\n".join(VER_LICENSE_LINES) + "\n>",
                      COMMAND_TIMEOUT)
    for argument in ("/x", "v", "/v/v"):
        type_text(monitor, "cls\n")
        type_text(monitor, "ver /v " + argument + "\n")
        wait_for_text(monitor, dump_path,
                      ">ver /v %s\nUnknown argument: %s\nType HELP VER for its usage.\n>" % (argument, argument),
                      COMMAND_TIMEOUT)
    type_text(monitor, "cls\n")
    type_text(monitor, "help ver\n")
    wait_for_text(monitor, dump_path,
                  ">help ver\n"
                  "VER: Shows the version of E93.\n"
                  "Usage: VER [/V]\n"
                  "  /V: Also shows the licenses of E93 and where their texts are on the CD.\n"
                  ">", COMMAND_TIMEOUT)


def check_showcpu_summary(rows, expected):
    """Checks the four lines of SHOWCPU at the start of the rows."""
    _, brand, model, estimated = expected[:4]
    assert rows[0] == "Brand: " + brand, "\n".join(rows)
    assert rows[1] == "Model: " + model, "\n".join(rows)
    match = re.fullmatch(r"Speed: (about )?([0-9]+) MHz", rows[2])
    assert match, "\n".join(rows)
    assert (match.group(1) is not None) == estimated, "\n".join(rows)
    speed = int(match.group(2))
    assert SHOWCPU_SPEED_RANGE[0] <= speed <= SHOWCPU_SPEED_RANGE[1], "\n".join(rows)
    assert rows[3] == "FPU: Yes", "\n".join(rows)
    return speed


def showcpu_flags(rows, title):
    """Returns the feature flags that SHOWCPU /V lists after the title."""
    if title not in rows:
        return []
    flags = []
    for row in rows[rows.index(title) + 1:]:
        if not row.startswith("  "):
            break
        # The lines end before the last column
        assert len(row) < 80, row
        flags.extend(row.split())
    return flags


def check_showcpu(monitor, dump_path, expected):
    """Checks SHOWCPU and SHOWCPU /V for the expected CPU (see
    SHOWCPU_DEFAULT). Returns the speed in MHz."""
    details, present, absent = expected[4:]

    type_text(monitor, "cls\n")
    type_text(monitor, "showcpu\n")
    screen = wait_for_screen(monitor, dump_path, lambda lines: lines[0] == ">showcpu" and lines[5] == ">",
                             "the output of SHOWCPU", COMMAND_TIMEOUT)
    rows = screen.split("\n")
    speed = check_showcpu_summary(rows[1:5], expected)

    type_text(monitor, "cls\n")
    type_text(monitor, "SHOWCPU /v\n")
    rows = read_paged_output(monitor, dump_path, "CR0: 0x")
    rows = rows[rows.index(">SHOWCPU /v") + 1:]
    # The speed is measured once, at startup
    assert check_showcpu_summary(rows, expected) == speed, "\n".join(rows)
    for line in details:
        assert line in rows, "%r is not in the SHOWCPU /V output:\n%s" % (line, "\n".join(rows))
    flags = showcpu_flags(rows, "Features:") + showcpu_flags(rows, "Extended features:")
    for flag in present:
        assert flag in flags, "%s is not in the flags: %r" % (flag, flags)
    for flag in absent:
        assert flag not in flags, "%s is in the flags: %r" % (flag, flags)
    for row in rows:
        if row.startswith("L") and " cache: " in row:
            assert re.fullmatch(r"L[123]( data| instruction)? cache: [0-9]+ [KM]B"
                                r"(, ([0-9]+-way|direct-mapped|fully associative))?(, [0-9]+-byte lines)?", row), row
    # With an FPU, E93 clears EM and sets MP in CR0
    cr0_rows = [row for row in rows if row.startswith("CR0: ")]
    assert cr0_rows, "\n".join(rows)
    match = re.fullmatch(r"CR0: 0x([0-9A-F]+) \(([A-Z ]+)\)", cr0_rows[-1])
    assert match, cr0_rows[-1]
    cr0, names = int(match.group(1), 16), match.group(2).split()
    assert cr0 & 0x07 == 0x03 and "PE" in names and "MP" in names and "EM" not in names, cr0_rows[-1]

    type_text(monitor, "cls\n")
    type_text(monitor, "showcpu /v /x\n")
    wait_for_text(monitor, dump_path,
                  ">showcpu /v /x\nUnknown argument: /x\nType HELP SHOWCPU for its usage.\n>", COMMAND_TIMEOUT)
    return speed


def run_cpu_boot(iso_path, temp_dir, expected):
    """Boots with another CPU model of QEMU and checks SHOWCPU."""
    cpu = expected[0]
    monitor_path = os.path.join(temp_dir, "monitor_%s.sock" % cpu)
    dump_path = os.path.join(temp_dir, "screen_%s.bin" % cpu)

    qemu = start_qemu(iso_path, monitor_path, ["-cpu", cpu])
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Checking the SHOWCPU command with -cpu %s..." % cpu)
        # Boot the first entry without waiting for the GRUB timeout
        wait_for_text(monitor, dump_path, "E93 (80x25 Text)", BOOT_TIMEOUT)
        monitor.command("sendkey ret")
        wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
        speed = check_showcpu(monitor, dump_path, expected)
        print("  %s MHz" % speed)
    finally:
        stop_qemu(qemu, monitor)


def format_size(size):
    """Returns the size as memory_format_size() in src/libc/memory_map.c
    writes it: the largest unit that gives at least 1, in tenths, rounded."""
    if size < 1024:
        return "%d byte%s" % (size, "" if size == 1 else "s")
    unit, shift = 0, 10
    while unit < 5 and size >> shift >= 1024:
        unit, shift = unit + 1, shift + 10
    tenths = (size * 10 + (1 << (shift - 1))) >> shift
    if tenths >= 10240 and unit < 5:
        unit, tenths = unit + 1, 10
    text = str(tenths // 10) if tenths % 10 == 0 else "%d.%d" % (tenths // 10, tenths % 10)
    return text + " " + ["KB", "MB", "GB", "TB", "PB", "EB"][unit]


def command_rows(monitor, dump_path, command):
    """Clears the screen, runs a command whose output fits on the screen
    and returns the rows that it printed."""
    type_text(monitor, "cls\n")
    type_text(monitor, command + "\n")
    screen = wait_for_screen(monitor, dump_path, lambda lines: lines[0] == ">" + command and ">" in lines[1:],
                             "the output of %s" % command, COMMAND_TIMEOUT)
    rows = screen.split("\n")
    return rows[1:rows.index(">", 1)]


def read_memmap(monitor, dump_path, digits):
    """Runs MEMMAP, checks its output and returns what it shows: the ranges
    (first and last address, type), the kernel image (start, end), the
    heap (start, end) and how much the heap has given (as MEMMAP shows it).
    The boot modules (the shell) are from the end of the kernel image up
    to the start of the heap."""
    rows = command_rows(monitor, dump_path, "memmap")
    text = "\n".join(rows)
    for row in rows:
        assert len(row) < 80, text
    assert re.fullmatch(r"BIOS memory map \(INT 15h, E820h\) from the boot loader, [0-9]+ entries:", rows[0]), text
    # A blank line, then the table with its heading in green
    assert rows[1] == "", text
    del rows[1]
    assert rows[1] == "  " + "Address Range".ljust(2 * (2 + digits) + 1) + "        Size  Type", text
    assert text_colors(monitor, dump_path, rows[1].strip()) == {GREEN}, text

    ranges = []
    kernel_range = None
    index = 2
    pattern = r"  0x([0-9A-F]{%d})-0x([0-9A-F]{%d}) +(.+?)  (.+)" % (digits, digits)
    while index < len(rows) and re.fullmatch(pattern, rows[index]):
        first, last, size, type_name = re.fullmatch(pattern, rows[index]).groups()
        first, last = int(first, 16), int(last, 16)
        # The sizes end below "Size", and the types start below "Type"
        assert rows[index][:len(rows[1]) - len("  Type")].endswith(" " + size), text
        assert rows[index][len(rows[1]) - len("Type"):] == type_name, text
        assert size == format_size(last - first + 1), rows[index]
        if type_name.endswith(", has E93"):
            assert kernel_range is None, text
            kernel_range = len(ranges)
            type_name = type_name[:-len(", has E93")]
        assert type_name in MEMMAP_TYPES, rows[index]
        # Sorted, without overlaps, and joined when of the same type
        if ranges:
            assert first > ranges[-1][1], text
            assert first != ranges[-1][1] + 1 or type_name != ranges[-1][2], text
        ranges.append((first, last, type_name))
        index += 1
    assert ranges, text

    def image_line(label, row):
        match = re.fullmatch(re.escape(label.ljust(18)) + r"0x([0-9A-F]{8})-0x([0-9A-F]{8}), (.+?)(, in the BSS)?",
                             row)
        assert match, text
        start, end = int(match.group(1), 16), int(match.group(2), 16) + 1
        assert match.group(3) == format_size(end - start), row
        return start, end

    # A blank line between the map and the kernel image
    assert rows[index] == "", text
    index += 1
    kernel = image_line("E93 kernel image:", rows[index])
    code = image_line("  Code:", rows[index + 1])
    read_only = image_line("  Read-only data:", rows[index + 2])
    data = image_line("  Data and BSS:", rows[index + 3])
    stack = image_line("  Stack:", rows[index + 4])
    # The kernel is loaded at 1 MB, and its parts follow each other
    assert kernel[0] == 0x100000 and kernel[1] % 4096 == 0, text
    assert code[0] == kernel[0] and code[1] == read_only[0] and read_only[1] == data[0] and data[1] == kernel[1], text
    assert data[0] <= stack[0] and stack[1] <= data[1] and stack[1] - stack[0] == 16384, text
    first, last, type_name = ranges[kernel_range]
    assert type_name == "Available" and first <= kernel[0] and kernel[1] <= last + 1, text

    # The shell's module after the kernel image, up to the next 4 KB
    modules = image_line("Boot modules:", rows[index + 5].replace(", the shell", ""))
    assert rows[index + 5].endswith(", the shell"), text
    assert modules[0] == kernel[1] and modules[1] > modules[0] and modules[1] % 4096 == 0, text
    match = re.fullmatch(r"Kernel heap:      0x([0-9A-F]{8})-0x([0-9A-F]{8}), (.+) given", rows[index + 6])
    assert match, text
    heap = (int(match.group(1), 16), int(match.group(2), 16) + 1)
    assert heap[0] == modules[1] and heap[1] == min(last + 1, 0xFFFFF000), text
    assert len(rows) == index + 7, text
    return ranges, kernel, heap, match.group(3)


def read_mem(monitor, dump_path):
    """Runs MEM and returns its rows and the KB of each of its lines, by the
    label, after checking the size in a larger unit."""
    rows = command_rows(monitor, dump_path, "mem")
    numbers = {}
    for row in rows:
        assert len(row) < 80, "\n".join(rows)
        match = re.fullmatch(r"( *[A-Za-z0-9 ]+:) +([0-9]+) KB( \(([0-9.]+ [KMGTPE]B)\))?( \(.+\))?", row)
        if match:
            kb = int(match.group(2))
            assert len(match.group(1)) <= 16 and len(row[:row.index(" KB")]) == 23, row
            # From 1 MB on, also in MB or GB
            assert (match.group(4) is not None) == (kb >= 1024), row
            assert match.group(4) is None or match.group(4) == format_size(kb * 1024), row
            numbers[match.group(1).strip().rstrip(":")] = kb
    return rows, numbers


def check_memory(monitor, dump_path, megabytes, page_kb=None):
    """Checks MEM and MEMMAP on a machine with the RAM size (-m): that MEMMAP
    shows a map that fits the RAM size, that MEM counts the same RAM as it,
    and that PAGE takes its memory from the heap. With page_kb, PAGE is run
    until the heap is full, and that it stops at the end of the RAM."""
    above_4gb = megabytes > 4096
    ranges, kernel, heap, given = read_memmap(monitor, dump_path, 16 if above_4gb else 8)
    assert given == "0 bytes", given

    def available(start, end):
        return sum(max(0, min(last + 1, end) - max(first, start))
                   for first, last, type_name in ranges if type_name == "Available")

    total = available(0, 1 << 32)
    rows, numbers = read_mem(monitor, dump_path)
    text = "\n".join(rows)
    # QEMU's BIOS keeps some of the RAM, and the memory from 640 KB to 1 MB
    # and above 3 GB (with more than 3.5 GB) is not RAM
    if above_4gb:
        assert total // 1024 == numbers["Total memory"] and total < 0xC0000000, text
        above = available(1 << 32, 1 << 64)
        assert total + above <= megabytes << 20 and total + above >= (megabytes - 1) << 20, text
        assert "Above 4 GB:     %s, not in Total: E93 cannot use it without PAE" % format_size(above) in rows, text
    else:
        assert numbers["Total memory"] == total // 1024, text
        assert (megabytes - 1) * 1024 <= numbers["Total memory"] < megabytes * 1024, text
        assert not any(row.startswith("Above 4 GB:") for row in rows), text
    assert numbers["Below 1 MB"] == available(0, 1 << 20) // 1024 == 639, text
    assert numbers["From 1 MB up"] == numbers["Total memory"] - numbers["Below 1 MB"], text
    assert numbers["Kernel image"] == (kernel[1] - kernel[0]) // 1024, text
    assert numbers["Kernel heap"] == 0, text
    assert numbers["Boot modules"] == (heap[0] - kernel[1]) // 1024, text
    assert numbers["Used memory"] == numbers["Kernel image"] + numbers["Boot modules"], text
    assert numbers["Free memory"] == numbers["Total memory"] - numbers["Used memory"], text
    assert numbers["For the heap"] == (heap[1] - heap[0]) // 1024, text
    # Only the numbers: the explanations are in README.md
    assert rows[0].startswith("Total memory:") and rows[-1].startswith("Above 4 GB:" if above_4gb else "  For the heap:"), \
        text
    # The groups of lines are between blank lines: total, used, free, above 4 GB
    groups = [rows[0:3], rows[4:8], rows[9:11]] + ([rows[12:13]] if above_4gb else [])
    assert len(rows) == (13 if above_4gb else 11), text
    assert all(rows[index] == "" for index in ((3, 8, 11) if above_4gb else (3, 8))), text
    assert [group[0].split(":")[0] for group in groups] == ["Total memory", "Used memory", "Free memory",
                                                           "Above 4 GB"][:len(groups)], text
    assert not any(row.startswith(("Total is", "Used is", "reserved, ACPI")) for row in rows), text

    # PAGE gives 1000 bytes, each at a new page
    type_text(monitor, "cls\n")
    type_text(monitor, "page\n")
    wait_for_text(monitor, dump_path, ">page\nMemory has been allocated. Page: 0x%X\n" % heap[0], COMMAND_TIMEOUT)
    pages = 1
    if page_kb is not None:
        # Up and Enter run PAGE again, until the heap is full
        expected_pages = (heap[1] - heap[0] - 1000) // 4096 + 1
        assert expected_pages * 4 <= page_kb, "The heap has %d pages" % expected_pages
        # QEMU sends the keys one after another, each held for 10 ms. Its
        # queue of keys is short, so they are sent in groups, each after
        # the PAGE of the group before has run.
        while pages < expected_pages:
            group = min(16, expected_pages - pages)
            for _ in range(group):
                monitor.command("sendkey up 10")
                monitor.command("sendkey ret 10")
            pages += group
            wait_for_text(monitor, dump_path, "Page: 0x%X\nPhysical Address: 0x%X\n>"
                          % ((heap[0] + (pages - 1) * 4096,) * 2), COMMAND_TIMEOUT)
        # The last PAGE does not fit
        monitor.command("sendkey up")
        monitor.command("sendkey ret")
        wait_for_text(monitor, dump_path, "Out of memory: the kernel heap is full.\n>", COMMAND_TIMEOUT)
    used = (pages - 1) * 4096 + 1000
    ranges, kernel, heap, given = read_memmap(monitor, dump_path, 16 if above_4gb else 8)
    assert given == format_size(used), given
    rows, numbers = read_mem(monitor, dump_path)
    assert numbers["Kernel heap"] == (used + 1023) // 1024, "\n".join(rows)
    assert numbers["Used memory"] == (numbers["Kernel image"] + numbers["Boot modules"] +
                                      numbers["Kernel heap"]), "\n".join(rows)
    assert numbers["For the heap"] == (heap[1] - heap[0] - used) // 1024, "\n".join(rows)
    if page_kb is not None:
        assert numbers["For the heap"] < 4, "\n".join(rows)
        type_text(monitor, "cls\n")
        type_text(monitor, "page\n")
        wait_for_text(monitor, dump_path, ">page\nOut of memory: the kernel heap is full.\n>", COMMAND_TIMEOUT)

    # MEM /V shows the same as MEMMAP, which takes no arguments
    assert command_rows(monitor, dump_path, "mem /v") == command_rows(monitor, dump_path, "memmap")
    type_text(monitor, "cls\n")
    type_text(monitor, "mem /x\n")
    wait_for_text(monitor, dump_path, ">mem /x\nUnknown argument: /x\nType HELP MEM for its usage.\n>", COMMAND_TIMEOUT)
    type_text(monitor, "cls\n")
    type_text(monitor, "memmap /v\n")
    wait_for_text(monitor, dump_path, ">memmap /v\nMEMMAP does not take arguments.\n>", COMMAND_TIMEOUT)
    return numbers["Total memory"], numbers["Used memory"]

def read_paged_lines(monitor, dump_path, end_text, timeout=COMMAND_TIMEOUT, poll=0.5):
    """Reads the output of a command that may stop at the pager prompt, like
    read_paged_output, but returns each line of the output once and in its
    order, up to the shell prompt: the 24 rows above each pager prompt, and
    the new rows of the last screen."""
    lines = []
    deadline = time.time() + timeout
    previous = None
    screen = ""
    while time.time() < deadline:
        screen = read_screen(monitor, dump_path)
        rows = screen.split("\n")
        if screen != previous:
            if rows[-1] == PAGER_PROMPT:
                lines.extend(rows[:-1])
                previous = screen
                monitor.command("sendkey spc")
                continue
            ends = [index for index, row in enumerate(rows) if end_text in row]
            if ends and ">" in rows[ends[-1] + 1:]:
                rows = rows[:rows.index(">", ends[-1] + 1)]
                # The rows at the top of the last screen are the last ones
                # of the page before it
                overlap = 0
                for k in range(1, min(len(rows), len(lines)) + 1):
                    if rows[:k] == lines[-k:]:
                        overlap = k
                return lines + rows[overlap:]
        time.sleep(poll)
    raise AssertionError("Text not found on screen: %r\n--- Screen ---\n%s" % (end_text, screen))


def read_info_pci(monitor):
    """Returns the PCI functions that "info pci" of the QEMU monitor shows,
    {"BB:DD.F": {...}}, with the IDs, the IRQ, the BARs (index 6 is the
    ROM) and the bridge's buses and windows."""
    text = monitor.command("info pci").decode("ascii", "replace").replace("\r", "")
    devices = {}
    device = None
    for line in text.split("\n"):
        line = line.strip()
        match = re.fullmatch(r"Bus +([0-9]+), device +([0-9]+), function ([0-9]+):", line)
        if match:
            key = "%02X:%02X.%X" % tuple(int(number) for number in match.groups())
            device = devices[key] = {"bars": {}, "windows": {}}
            continue
        if device is None:
            continue
        match = re.search(r"PCI device ([0-9a-f]{4}):([0-9a-f]{4})$", line)
        if match:
            device["id"] = (match.group(1) + ":" + match.group(2)).upper()
        match = re.fullmatch(r"PCI subsystem ([0-9a-f]{4}):([0-9a-f]{4})", line)
        if match:
            device["subsystem"] = (match.group(1) + ":" + match.group(2)).upper()
        match = re.fullmatch(r"IRQ ([0-9]+), pin ([A-D])", line)
        if match:
            device["interrupt"] = "INT%s#, IRQ %s" % (match.group(2), match.group(1))
        match = re.fullmatch(r"BAR([0-6]): (I/O|(32|64) bit (prefetchable )?memory) at 0x([0-9a-f]+) \[0x([0-9a-f]+)\]\.?",
                             line)
        if match:
            base, last = int(match.group(5), 16), int(match.group(6), 16)
            # Before QEMU says "(not mapped)", it shows such a BAR with an
            # address of all ones
            device["bars"][int(match.group(1))] = None if base == 0xFFFFFFFFFFFFFFFF else (
                match.group(2) == "I/O", match.group(3), match.group(4) is not None, base, last - base + 1)
        match = re.fullmatch(r"BAR([0-6]): .*\(not mapped\)", line)
        if match:
            device["bars"][int(match.group(1))] = None
        match = re.fullmatch(r"(BUS|secondary bus|subordinate bus) ([0-9]+)\.", line)
        if match:
            device["windows"][match.group(1)] = int(match.group(2))
        match = re.fullmatch(r"(IO|memory|prefetchable memory) range \[0x([0-9a-f]+), 0x([0-9a-f]+)\]", line)
        if match:
            device["windows"][match.group(1)] = (int(match.group(2), 16), int(match.group(3), 16))
    return devices


def read_pcidevs_verbose(monitor, dump_path):
    """Runs PCIDEVS /V and returns its blocks, {"BB:DD.F": [lines]}, with
    the rows that go on from a line joined to it, and the device count."""
    type_text(monitor, "cls\n")
    type_text(monitor, "pcidevs /v\n")
    lines = read_paged_lines(monitor, dump_path, "PCI Devices Count:")
    if lines[0] == ">pcidevs /v":
        lines = lines[1:]
    text = "\n".join(lines)
    for line in lines:
        assert len(line) < 80, text
    assert lines[-2:-1] == [""] and lines[-1].startswith("PCI Devices Count: "), text
    count = int(lines[-1][len("PCI Devices Count: "):])

    blocks = {}
    for chunk in "\n".join(lines[:-2]).split("\n\n"):
        rows = chunk.split("\n")
        match = re.match(r"([0-9A-F]{2}:[0-9A-F]{2}\.[0-7]) [0-9A-F]{4}:[0-9A-F]{4} \S", rows[0])
        assert match, text
        block = [rows[0]]
        in_list = False
        for row in rows[1:]:
            if row.startswith(" " * 18) and len(block) == 1:
                block[0] += " " + row.strip()      # The rest of the name
            elif re.match(r"  \S", row):
                block.append(row)
                in_list = row == "  Capabilities:"
            elif in_list and re.match(r"    \S", row):
                block.append(row)
            elif re.match(r"    ", row) and len(block) > 1:
                block[-1] += " " + row.strip()
            else:
                raise AssertionError("Unexpected row %r in:\n%s" % (row, text))
        assert match.group(1) not in blocks, text
        blocks[match.group(1)] = block
    # One block for each function, sorted by the bus, device and function
    assert list(blocks) == sorted(blocks) and len(blocks) == count, text
    return blocks


def check_pcidevs_block(key, block, device):
    """Checks a block of PCIDEVS /V against what "info pci" shows of it."""
    text = "\n".join(block)
    assert block[0].startswith(key + " " + device["id"] + " "), text
    if "subsystem" in device:
        assert any(line.startswith("  Subsystem: " + device["subsystem"]) for line in block), text
    interrupt = [line for line in block if line.startswith("  Interrupt: ")]
    assert interrupt == ["  Interrupt: " + device.get("interrupt", "none")], text

    bars = {}
    for line in block:
        match = re.fullmatch(r"  BAR ([0-5]): (I/O|memory) at 0x([0-9A-F]+), (.+?)(, (32|64)-bit)?(, prefetchable)?",
                             line)
        if match:
            bars[int(match.group(1))] = (match.group(2) == "I/O", match.group(6), match.group(7) is not None,
                                         int(match.group(3), 16), match.group(4))
            continue
        match = re.fullmatch(r"  ROM: at 0x([0-9A-F]{8}), (.+), (enabled|disabled)", line)
        if match:
            bars[6] = (int(match.group(1), 16), match.group(2), match.group(3))
            continue
        assert not line.startswith(("  BAR ", "  ROM:")) or line.startswith("  BAR sizes: "), text
    for index, bar in device["bars"].items():
        if index == 6:
            # QEMU shows the ROM only when it is enabled
            assert 6 in bars, text
            if bar is None:
                assert bars[6][2] == "disabled", text
            else:
                assert bars[6] == (bar[3], format_size(bar[4]), "enabled"), text
            continue
        if bar is None:
            # Not mapped: it has no address that QEMU shows
            assert index in bars, text
            continue
        io, bits, prefetchable, base, size = bar
        size_text = "%d ports" % size if io else format_size(size)
        assert bars.get(index) == (io, bits, prefetchable, base, size_text), "BAR %d: %r\n%s" % (index, bar, text)
    assert set(bars) == set(device["bars"]), text
    if not bars and "  BAR sizes: not read (host bridge)" not in block:
        assert "  BARs: none" in block, text

    windows = device["windows"]
    bridge = any(line.startswith("  Revision: ") and line.endswith("PCI-to-PCI bridge") for line in block)
    assert bool(windows) == bridge, text
    if windows:
        assert "  Buses: primary %02X, secondary %02X, subordinate %02X" % (
            windows["BUS"], windows["secondary bus"], windows["subordinate bus"]) in block, text
        for name, label, digits in (("IO", "I/O window", 4), ("memory", "Memory window", 8),
                                    ("prefetchable memory", "Prefetchable window", 8)):
            first, last = windows[name]
            lines = [line for line in block if line.startswith("  %s: " % label)]
            assert len(lines) == 1, text
            if first > last:
                assert lines[0] == "  %s: none" % label, text
            else:
                assert lines[0].startswith("  %s: 0x%0*X-0x%0*X" % (label, digits, first, digits, last)), text

    # The capabilities come last
    capabilities = [index for index, line in enumerate(block) if line.startswith("  Capabilities:")]
    assert len(capabilities) == 1, text
    assert block[capabilities[0]] == "  Capabilities:" or capabilities[0] == len(block) - 1, text
    for line in block[capabilities[0] + 1:]:
        assert re.fullmatch(r"    [0-9A-F]{2}: \S.*", line), text


def check_pcidevs_verbose(monitor, dump_path, expected, capabilities=None):
    """Checks PCIDEVS /V: the lines of expected ({"BB:DD.F": [lines]}) and the
    capability names of capabilities ({"BB:DD.F": [names]}) must be in the
    blocks, and the IDs, IRQs, BARs and bridge windows must be those that
    "info pci" shows. Sizing the BARs must not change them, and the machine
    must still work after it. Returns the number of devices."""
    info = read_info_pci(monitor)
    blocks = read_pcidevs_verbose(monitor, dump_path)
    assert sorted(blocks) == sorted(info), "%r\n%r" % (sorted(blocks), sorted(info))
    for key, block in blocks.items():
        check_pcidevs_block(key, block, info[key])
        for line in expected.get(key, []):
            assert line in block, "%r is not in the PCIDEVS /V block:\n%s" % (line, "\n".join(block))
        names = [re.sub(r"^    [0-9A-F]{2}: ([^,]+).*", r"\1", line) for line in block if line.startswith("    ")]
        for name in (capabilities or {}).get(key, []):
            assert name in names, "%s is not in the capabilities:\n%s" % (name, "\n".join(block))
    # The BARs and the command registers are as before
    assert read_info_pci(monitor) == info, "The BARs changed after PCIDEVS /V"
    # The screen, the keyboard and the CD-ROM drive still work
    type_text(monitor, "cls\n")
    type_text(monitor, "type /boot/test.txt\n")
    wait_for_text(monitor, dump_path, ">type /boot/test.txt\nHello from the E93 CD-ROM!\n>", COMMAND_TIMEOUT)
    return len(blocks)


def read_idedevs(monitor, dump_path, command):
    """Runs IDEDEVS or IDEDEVS /V and returns its blocks, {slot: [lines]},
    with the rows that go on from a line joined to it."""
    type_text(monitor, "cls\n")
    type_text(monitor, command + "\n")
    lines = read_paged_lines(monitor, dump_path, "IDE Devices Count:")
    if lines[0] == ">" + command:
        lines = lines[1:]
    text = "\n".join(lines)
    for line in lines:
        assert len(line) < 80, text
    assert lines[-2:-1] == [""] and lines[-1].startswith("IDE Devices Count: "), text
    count = int(lines[-1][len("IDE Devices Count: "):])

    blocks = {}
    for chunk in "\n".join(lines[:-2]).split("\n\n"):
        rows = chunk.split("\n")
        match = re.fullmatch(r"Device ([0-3]): (.+)", rows[0])
        assert match, text
        block = [match.group(2)]
        for row in rows[1:]:
            if re.match(r"  \S", row):
                block.append(row)
            elif re.match(r"    \S", row) and len(block) > 1:
                block[-1] += " " + row.strip()
            else:
                raise AssertionError("Unexpected row %r in:\n%s" % (row, text))
        slot = int(match.group(1))
        assert slot not in blocks, text
        blocks[slot] = block
    # One block for each device, by its slot
    assert list(blocks) == sorted(blocks) and len(blocks) == count, text
    return blocks


def check_idedevs(monitor, dump_path, devices):
    """Checks IDEDEVS and IDEDEVS /V: devices are the entries of IDEDEVS_*
    that the machine has. Then the CD-ROM drive must still be read."""
    info = read_info_pci(monitor)
    bus_master = info["00:01.1"]["bars"][4][3]
    blocks = read_idedevs(monitor, dump_path, "idedevs")
    assert sorted(blocks) == sorted(device[0] for device in devices), blocks
    for slot, header, summary, _ in devices:
        assert blocks[slot] == [header] + summary, "%r\n%r" % (blocks[slot], [header] + summary)

    blocks = read_idedevs(monitor, dump_path, "idedevs /V")
    for slot, header, _, verbose in devices:
        block = blocks[slot]
        assert block[0] == header, block
        base = bus_master + 8 * (slot // 2)
        ports = "0x%04X-0x%04X" % (base, base + 7)
        for line in verbose:
            line = line.replace("{bus_master}", ports)
            assert line in block, "%r is not in the IDEDEVS /V block:\n%s" % (line, "\n".join(block))
        for label in ("Channel", "Controller", "Model", "Serial number", "Firmware revision", "Standards", "PIO",
                      "Multiword DMA", "Ultra DMA", "Features", "IDENTIFY data"):
            assert any(line.startswith("  %s: " % label) for line in block), "%s:\n%s" % (label, "\n".join(block))
        if "ATA disk" in header:
            features = [line for line in block if line.startswith("  Features: ")]
            assert "48-bit LBA" in features[0], block

    type_text(monitor, "cls\n")
    type_text(monitor, "idedevs /x\n")
    wait_for_text(monitor, dump_path, ">idedevs /x\nUnknown argument: /x\nType HELP IDEDEVS for its usage.\n>",
                  COMMAND_TIMEOUT)
    # The CD-ROM drive still works
    type_text(monitor, "cls\n")
    type_text(monitor, "type /boot/test.txt\n")
    wait_for_text(monitor, dump_path, ">type /boot/test.txt\nHello from the E93 CD-ROM!\n>", COMMAND_TIMEOUT)
    return len(blocks)


def check_startup_screen(screen):
    """Checks that the startup screen does not list the IDE devices, the
    floppy drives or the drives: IDEDEVS and DRIVES show them."""
    rows = screen.split("\n")
    assert FLOPPY_STARTUP_LINE in rows, screen
    assert MOUNT_STARTUP_LINE in rows and rows.index(MOUNT_STARTUP_LINE) > rows.index(FLOPPY_STARTUP_LINE), screen
    assert SHELL_STARTUP_LINE in rows and rows.index(SHELL_STARTUP_LINE) > rows.index(MOUNT_STARTUP_LINE), screen
    for text in ("IDE Devices:", "Drives:", "mounted from IDE device", "Mounting the CD-ROM",
                 "CD-ROM file system is not mounted", "Floppy controller", "floppy drives are not used",
                 "82077AA", " MB 3.5"):
        assert text not in screen, "%r is on the startup screen:\n%s" % (text, screen)
    assert not any(row.startswith("- ") for row in rows), screen


def run_memory_boot(iso_path, temp_dir, megabytes):
    """Boots with another RAM size and checks MEM and MEMMAP."""
    monitor_path = os.path.join(temp_dir, "monitor_memory_%d.sock" % megabytes)
    dump_path = os.path.join(temp_dir, "screen_memory_%d.bin" % megabytes)

    # The large machine also has more PCI devices, for PCIDEVS /V
    arguments = ["-m", str(megabytes)]
    expected = dict(PCIDEVS_DEFAULT_LINES)
    capabilities = {}
    if megabytes == MEMORY_LARGE_MB:
        available = qemu_devices()
        for device, options, key, lines, names in PCIDEVS_EXTRA_DEVICES:
            # The e1000e card goes behind the bridge
            if device not in available or (device == "e1000e" and "pci-bridge" not in available):
                print("  QEMU has no %s device; it is not checked" % device)
                continue
            arguments += options
            expected[key] = lines
            capabilities[key] = names

    # And IDE disks, for IDEDEVS: raw images that take no room (sparse)
    disks = []
    if megabytes == MEMORY_LARGE_MB:
        for name, size, device, entry in IDEDEVS_DISKS:
            if device.split(",")[0] not in available:
                print("  QEMU has no %s device; it is not checked" % device.split(",")[0])
                continue
            path = os.path.join(temp_dir, name + ".img")
            with open(path, "wb") as image:
                image.truncate(size)
            arguments += ["-drive", "file=%s,format=raw,if=none,id=%s" % (path, name),
                          "-device", "%s,drive=%s" % (device, name)]
            disks.append(entry)

    qemu = start_qemu(iso_path, monitor_path, arguments)
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Checking the MEM and MEMMAP commands with -m %d..." % megabytes)
        wait_for_text(monitor, dump_path, "E93 (80x25 Text)", BOOT_TIMEOUT)
        monitor.command("sendkey ret")
        screen = wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
        # IDEDEVS shows the devices that the IDE driver found, not startup
        check_startup_screen(screen)
        # Fill the heap of the small machine, which takes little time
        page_kb = megabytes * 1024 if megabytes <= 4 else None
        total, used = check_memory(monitor, dump_path, megabytes, page_kb)
        print("  %d KB total, %d KB used" % (total, used))
        if megabytes == MEMORY_LARGE_MB:
            print("Checking PCIDEVS /V with a PCI-to-PCI bridge and devices with capabilities...")
            count = check_pcidevs_verbose(monitor, dump_path, expected, capabilities)
            print("  %d devices" % count)
            print("Checking IDEDEVS with hard disks and a CompactFlash card...")
            count = check_idedevs(monitor, dump_path, sorted(disks + [IDEDEVS_CDROM]))
            print("  %d devices" % count)
            # The IDE channels with drives are not cards in ISA slots
            rows, table = read_isadevs(monitor, dump_path)
            assert table == ISADEVS_COMMON_ROWS, "\n".join(rows)
            assert not any("IDE channel" in row for row in rows), "\n".join(rows)
    finally:
        stop_qemu(qemu, monitor)


# A row of the ISADEVS table: the ports, the IRQ, the DMA channel and the
# start of the device's text, which goes on in the rows after it from
# column 24
ISADEVS_ROW = re.compile(r"([0-9A-F]{3}(?:-[0-9A-F]{3})?(?:,[0-9A-F]{3}(?:-[0-9A-F]{3})?)?) +([0-9]+|-) +([0-9]+|-)"
                         r"  (\S.*)")
ISADEVS_TEXT_COLUMN = 24


def read_isadevs(monitor, dump_path):
    """Runs ISADEVS and returns its rows and its table, {ports: (IRQ, DMA,
    text)}. The rows of a device's text may be cut by the pager prompt; the
    screen after it shows them again, so the longest text is kept."""
    type_text(monitor, "cls\n")
    type_text(monitor, "isadevs\n")
    rows = read_paged_output(monitor, dump_path, "ISA Plug and Play:")
    # The command line scrolls away with the first screen
    rows = rows[min(index for index, row in enumerate(rows) if row.startswith("ISA bus:")):]
    table = {}
    key = None
    for row in rows:
        assert len(row) < 80, "\n".join(rows)
        match = ISADEVS_ROW.fullmatch(row)
        if match:
            key = match.group(1)
            entry = [match.group(2), match.group(3), match.group(4)]
        elif (key is not None and row.startswith(" " * ISADEVS_TEXT_COLUMN)
              and row[ISADEVS_TEXT_COLUMN:ISADEVS_TEXT_COLUMN + 1] != " "):
            entry[2] += " " + row[ISADEVS_TEXT_COLUMN:]
        else:
            key = None
            continue
        if key not in table or len(entry[2]) > len(table[key][2]):
            table[key] = tuple(entry)
    return rows, table


def check_isadevs(monitor, dump_path, bus_line, extra_rows, absent_names):
    """Checks ISADEVS: the bus line, the table (no other rows than the
    expected ones, so that absent devices and the parts of the motherboard
    are not reported) and the ISA Plug and Play line. absent_names are the
    names of devices that the machine does not have."""
    rows, table = read_isadevs(monitor, dump_path)
    text = "\n".join(rows)
    expected = dict(ISADEVS_COMMON_ROWS)
    expected.update(extra_rows)
    # The table is between blank lines, with its heading in green
    if expected:
        assert rows[0] == bus_line and rows[1] == "" and rows[2] == ISADEVS_HEADER, text
    else:
        assert rows[0] == bus_line and rows[1] == ISADEVS_EMPTY_LINE, text
    assert table == expected, "%r\n%s" % (sorted(set(table.items()) ^ set(expected.items())), text)
    # The rows are sorted by their ports
    order = [row.split()[0] for row in rows if ISADEVS_ROW.fullmatch(row)]
    assert sorted(set(order), key=lambda ports: int(ports[:3], 16)) == list(dict.fromkeys(order)), text
    # Every row is a device row or goes on from one: no notes, no lists
    last = rows.index(ISADEVS_PNP_LINE)
    if expected:
        assert rows[last - 1] == "", text
        for row in rows[3:last - 1]:
            assert ISADEVS_ROW.fullmatch(row) or row.startswith(" " * ISADEVS_TEXT_COLUMN), text
    else:
        assert last == 2, text
    assert rows[last + 1] == ">", text
    for name in ISADEVS_NOT_SHOWN + absent_names:
        assert name not in text, "%r is in the ISADEVS output:\n%s" % (name, text)

    # The probes run once: the second ISADEVS shows the same
    assert read_isadevs(monitor, dump_path)[1] == table
    if expected:
        assert text_colors(monitor, dump_path, ISADEVS_HEADER) == {GREEN}, text

    type_text(monitor, "cls\n")
    type_text(monitor, "isadevs /v\n")
    wait_for_text(monitor, dump_path, ">isadevs /v\nISADEVS does not take arguments.\n>", COMMAND_TIMEOUT)
    return table


def qemu_devices():
    """Returns the names of the devices that qemu-system-i386 has."""
    output = subprocess.run(["qemu-system-i386", "-device", "help"], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, universal_newlines=True).stdout
    return set(re.findall(r'^name "([^"]+)"', output, re.MULTILINE))


def run_isa_boot(iso_path, temp_dir):
    """Boots a machine without PCI (-machine isapc) with ISA cards, and
    checks that ISADEVS finds them."""
    monitor_path = os.path.join(temp_dir, "monitor_isa.sock")
    dump_path = os.path.join(temp_dir, "screen_isa.bin")
    available = qemu_devices()
    arguments = ["-machine", "isapc", "-nic", "none", "-audiodev", "none,id=snd"]
    extra_rows = {}
    absent_names = list(ISADEVS_ABSENT_NAMES)
    for device, options, ports, row in ISADEVS_EXTRA_DEVICES:
        if device not in available:
            print("  QEMU has no %s device; it is not checked" % device)
            continue
        arguments += options
        if row is not None:
            extra_rows[ports] = row
    # A 720 KB disk in A: shows the floppy driver without PCI
    floppy = None
    if all(find_host_tool(name) is not None for name in ("mkfs.fat", "mcopy")):
        floppy = make_floppy_image(temp_dir, "isa_floppy.img", 720, "ISAFLOPPY", [("ISA.TXT", "Hello from isapc!\n")])
        arguments += ["-drive", "if=floppy,index=0,format=raw,file=%s" % floppy]

    qemu = start_qemu(iso_path, monitor_path, arguments)
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Checking the ISADEVS command with -machine isapc and ISA cards...")
        wait_for_text(monitor, dump_path, "E93 (80x25 Text)", BOOT_TIMEOUT)
        monitor.command("sendkey ret")
        check_startup_screen(wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT))
        table = check_isadevs(monitor, dump_path, "ISA bus: Yes (no PCI bus)", extra_rows, absent_names)
        print("  %d devices" % len(table))
        if floppy is not None:
            run_and_expect(monitor, dump_path, "type a:\\isa.txt", ["Hello from isapc!"])
            print("  The 720 KB floppy disk in A: can be read")
    finally:
        stop_qemu(qemu, monitor)


def read_picture(monitor, picture_path):
    """Returns the size and the RGB pixels of the QEMU display."""
    if os.path.exists(picture_path):
        os.remove(picture_path)
    response = monitor.command('screendump "%s"' % picture_path)
    if not os.path.exists(picture_path):
        raise RuntimeError("screendump failed: %s" % response.decode("ascii", "replace"))
    with open(picture_path, "rb") as picture:
        data = picture.read()
    # Binary PPM: "P6", width, height and the maximum value, then the pixels
    fields = data.split(maxsplit=4)
    if fields[0] != b"P6":
        raise RuntimeError("screendump did not write a PPM file")
    return (int(fields[1]), int(fields[2])), fields[4]


def wait_for_picture(monitor, picture_path, size, timeout, stable_count=1):
    """Waits until the display has the size and shows something other than
    black. With stable_count > 1, the picture must also stay the same in
    that many screenshots in a row."""
    deadline = time.time() + timeout
    picture_size = None
    previous = None
    same = 0
    while time.time() < deadline:
        picture_size, pixels = read_picture(monitor, picture_path)
        if picture_size == size and pixels.strip(b"\0"):
            same = same + 1 if pixels == previous else 1
            previous = pixels
            if same >= stable_count:
                return
        else:
            same = 0
            previous = None
        time.sleep(0.5)
    raise AssertionError("Display is %r, not %r with a picture" % (picture_size, size))


def read_hex_font(name):
    """Returns {character: rows} of the 8 pixels wide glyphs of a .hex font."""
    glyphs = {}
    with open(os.path.join(FONTS_DIRECTORY, name)) as hex_file:
        for line in hex_file:
            codepoint, _, bitmap = line.strip().partition(":")
            if len(bitmap) in (16, 32):
                glyphs[chr(int(codepoint, 16))] = list(bytes.fromhex(bitmap))
    return glyphs


def check_glyphs(monitor, picture_path, size, cell_size, row, text, font):
    """Checks that the characters of the text are drawn with the font from
    the start of a row of the screen. Pixels that are not black belong to
    the characters."""
    cell_width, cell_height = cell_size
    picture_size, pixels = read_picture(monitor, picture_path)
    assert picture_size == size, "Display is %r, not %r" % (picture_size, size)
    for col, character in enumerate(text):
        expected = font[character][:cell_height]
        drawn = []
        for y in range(cell_height):
            bits = 0
            for x in range(8):
                offset = (((row * cell_height + y) * size[0]) + col * cell_width + x) * 3
                if pixels[offset:offset + 3] != b"\0\0\0":
                    bits |= 0x80 >> x
            drawn.append(bits)
        assert drawn == expected, "Glyph of %r at column %d is %r, not %r" % (character, col, drawn, expected)


def cell_lines(pixels, size, cell_size, col, row):
    """Returns the scan lines of a character cell of a screenshot, a bit
    for each pixel that is not black."""
    cell_width, cell_height = cell_size
    drawn = []
    for y in range(cell_height):
        bits = 0
        for x in range(8):
            offset = (((row * cell_height + y) * size[0]) + col * cell_width + x) * 3
            if pixels[offset:offset + 3] != b"\0\0\0":
                bits |= 0x80 >> x
        drawn.append(bits)
    return drawn


def type_text(monitor, text):
    keys = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", ":": "shift-semicolon", "\\": "backslash",
            '"': "shift-apostrophe", "|": "shift-backslash", "-": "minus", "_": "shift-minus", "~": "shift-grave_accent", "*": "shift-8",
            "+": "shift-equal", "?": "shift-slash", "=": "equal"}
    for character in text:
        key = keys.get(character, character)
        if character.isupper():
            key = "shift-" + character.lower()
        monitor.command("sendkey " + key)
        time.sleep(0.05)


def start_qemu(iso_path, monitor_path, extra_arguments=(), reboot=False):
    """Starts QEMU; a restart of the machine ends QEMU unless reboot is
    TRUE."""
    return subprocess.Popen(
        ["qemu-system-i386", "-cdrom", iso_path, "-boot", "d",
         "-display", "none"] + ([] if reboot else ["-no-reboot"]) +
        ["-monitor", "unix:%s,server,nowait" % monitor_path] + list(extra_arguments),
        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)


def stop_qemu(qemu, monitor):
    if monitor is not None:
        try:
            monitor.sock.sendall(b"quit\n")
        except OSError:
            pass
        monitor.close()
    try:
        qemu.wait(timeout=10)
    except subprocess.TimeoutExpired:
        qemu.kill()
        qemu.wait()


def wait_for_restart(monitor, dump_path, command):
    """Types the command, which restarts the machine, and waits for the
    shell of the new boot. The screen that CLS cleared has no "Type HELP"
    until then; the restart is too quick to see its message."""
    type_text(monitor, "cls\n")
    type_text(monitor, command + "\n")
    wait_for_screen(monitor, dump_path,
                    lambda rows: "Type HELP for help." in "\n".join(rows) and command not in "\n".join(rows),
                    "the shell after %s" % command, BOOT_TIMEOUT)


# A line of TASKLIST: PID, PPID, file, state, memory and run time
TASKLIST_LINE = re.compile(r"^ {0,4}(\d+) {1,5}(\d+)  (\S+) +(Running|Waiting) +(\d+) KB +(\d+):([0-5]\d):([0-5]\d)$")


def check_tasklist(monitor, dump_path, expected):
    """Runs TASKLIST and checks its processes: a (PID, PPID, file) for each,
    in their order; the last one runs, the others wait."""
    type_text(monitor, "cls\n")
    type_text(monitor, "tasklist\n")
    count = len(expected)
    summary = "%d process%s" % (count, "" if count == 1 else "es")
    screen = wait_for_text(monitor, dump_path, summary + "\n>", COMMAND_TIMEOUT)
    rows = [row.rstrip() for row in screen.split("\n")]
    start = rows.index(">tasklist")
    assert rows[start + 1] == "  PID  PPID  Image name    State      Memory  Run time", screen
    assert rows[start + 2] == "  ---  ----  ------------  -------  --------  --------", screen
    for index, (pid, ppid, image) in enumerate(expected):
        match = TASKLIST_LINE.match(rows[start + 3 + index])
        assert match, screen
        state = "Running" if index == count - 1 else "Waiting"
        assert match.group(1, 2, 3, 4) == (str(pid), str(ppid), image, state), screen
        assert 0 < int(match.group(5)) <= 64, screen
    assert rows[start + 3 + count] == summary, screen


def run_power_boot(iso_path, temp_dir):
    """Checks END, EXIT and SHELL, then REBOOT, SHUTDOWN /R and SHUTDOWN,
    which turns the machine off through ACPI and ends QEMU."""
    monitor_path = os.path.join(temp_dir, "monitor_power.sock")
    dump_path = os.path.join(temp_dir, "screen_power.bin")

    qemu = start_qemu(iso_path, monitor_path, reboot=True)
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)

        print("Checking HELP SHUTDOWN and the wrong arguments...")
        type_text(monitor, "cls\n")
        type_text(monitor, "help shutdown\n")
        wait_for_text(monitor, dump_path,
                      ">help shutdown\n"
                      "SHUTDOWN: Turns off or restarts the computer.\n"
                      "Usage: SHUTDOWN [/R]\n"
                      "  /R: Restarts the computer. Without it, SHUTDOWN turns it off through ACPI\n"
                      "  or APM, or says when it is safe to turn it off.\n"
                      ">", COMMAND_TIMEOUT)
        type_text(monitor, "cls\n")
        type_text(monitor, "shutdown /x\n")
        wait_for_text(monitor, dump_path,
                      ">shutdown /x\nUnknown argument: /x\nType HELP SHUTDOWN for its usage.\n>", COMMAND_TIMEOUT)
        type_text(monitor, "cls\n")
        type_text(monitor, "reboot now\n")
        wait_for_text(monitor, dump_path, ">reboot now\nREBOOT does not take arguments.\n>", COMMAND_TIMEOUT)

        print("Checking END and EXIT in the first shell...")
        for command in ("end", "EXIT"):
            type_text(monitor, "cls\n")
            type_text(monitor, command + "\n")
            wait_for_text(monitor, dump_path,
                          ">%s\n"
                          "This is the first shell; there is no other shell to go back to.\n"
                          "Type SHUTDOWN to turn off the computer.\n>" % command, COMMAND_TIMEOUT)
        type_text(monitor, "cls\n")
        type_text(monitor, "end now\n")
        wait_for_text(monitor, dump_path, ">end now\nEND and EXIT do not take arguments.\n>", COMMAND_TIMEOUT)

        print("Checking SHELL, END and EXIT with more shells...")
        type_text(monitor, "cls\n")
        type_text(monitor, "shell\n")
        wait_for_text(monitor, dump_path,
                      ">shell\n\nThis is shell 2. Type END or EXIT to go back to shell 1.\n>", COMMAND_TIMEOUT)
        # The shells share the current directory, as in DOS
        type_text(monitor, "cd /docs\n")
        for level in (3, 4):
            type_text(monitor, "cls\n")
            type_text(monitor, "shell\n")
            wait_for_text(monitor, dump_path,
                          ">shell\n\nThis is shell %d. Type END or EXIT to go back to shell %d.\n>"
                          % (level, level - 1), COMMAND_TIMEOUT)
        type_text(monitor, "cls\n")
        type_text(monitor, "shell\n")
        wait_for_text(monitor, dump_path, ">shell\nNo more shells can be started: at most 4 can run.\n>",
                      COMMAND_TIMEOUT)
        type_text(monitor, "cls\n")
        type_text(monitor, "shell x\n")
        wait_for_text(monitor, dump_path, ">shell x\nSHELL does not take arguments.\n>", COMMAND_TIMEOUT)
        # Each shell is a process, started by the one before it
        print("Checking TASKLIST...")
        check_tasklist(monitor, dump_path, [(1, 0, "E93SHELL.elf"), (2, 1, "E93SHELL.elf"), (3, 2, "E93SHELL.elf"),
                                            (4, 3, "E93SHELL.elf")])
        type_text(monitor, "cls\n")
        type_text(monitor, "tasklist /v\n")
        wait_for_text(monitor, dump_path, ">tasklist /v\nTASKLIST does not take arguments.\n>", COMMAND_TIMEOUT)
        print("Checking TASKKILL and KILL with the wrong arguments...")
        for command, lines in (("taskkill", ["Usage: TASKKILL <PID>"]),
                               ("kill", ["Usage: KILL <PID>"]),
                               ("kill x", ["Unknown argument: x", "Type HELP KILL for its usage."]),
                               ("taskkill 2 3", ["Unknown argument: 2 3", "Type HELP TASKKILL for its usage."]),
                               ("taskkill 99999999999", ["Unknown argument: 99999999999",
                                                         "Type HELP TASKKILL for its usage."]),
                               ("taskkill 9", ["No process has the PID 9."]),
                               ("kill 1", ["Process 1 (E93SHELL.elf) is the first shell and cannot be ended."])):
            run_and_expect(monitor, dump_path, command, lines)
        type_text(monitor, "cls\n")
        type_text(monitor, "help kill\n")
        wait_for_text(monitor, dump_path,
                      ">help kill\n"
                      "KILL: Ends a process (same as TASKKILL).\n"
                      "Usage: KILL <PID>\n"
                      "  PID: The number of the process, as TASKLIST shows it. The processes that it\n"
                      "  started end too, and the shell before them goes on. The first shell (PID 1\n"
                      "  after startup) cannot be ended.\n"
                      ">", COMMAND_TIMEOUT)
        # The last shell runs applications too
        type_text(monitor, "cls\n")
        type_text(monitor, "run /apps/e93hello\n")
        wait_for_text(monitor, dump_path, ">run /apps/e93hello\nHello, World!\n>", COMMAND_TIMEOUT)
        # Back to the first shell: each END or EXIT ends one shell
        type_text(monitor, "cls\n")
        type_text(monitor, "exit\nend\nEXIT\n")
        wait_for_text(monitor, dump_path, ">exit\n>end\n>EXIT\n>", COMMAND_TIMEOUT)
        # The numbers are not used again: E93HELLO.elf was process 5
        type_text(monitor, "cls\n")
        type_text(monitor, "shell\n")
        wait_for_text(monitor, dump_path,
                      ">shell\n\nThis is shell 2. Type END or EXIT to go back to shell 1.\n>", COMMAND_TIMEOUT)
        for level in (3, 4):
            type_text(monitor, "cls\n")
            type_text(monitor, "shell\n")
            wait_for_text(monitor, dump_path,
                          ">shell\n\nThis is shell %d. Type END or EXIT to go back to shell %d.\n>"
                          % (level, level - 1), COMMAND_TIMEOUT)
        check_tasklist(monitor, dump_path, [(1, 0, "E93SHELL.elf"), (6, 1, "E93SHELL.elf"), (7, 6, "E93SHELL.elf"),
                                            (8, 7, "E93SHELL.elf")])
        # TASKKILL ends a waiting shell and the one that it started; KILL
        # ends the shell that runs it
        print("Checking TASKKILL and KILL...")
        run_and_expect(monitor, dump_path, "taskkill 7",
                       ["Ending process 8 (E93SHELL.elf).", "Ending process 7 (E93SHELL.elf)."])
        check_tasklist(monitor, dump_path, [(1, 0, "E93SHELL.elf"), (6, 1, "E93SHELL.elf")])
        run_and_expect(monitor, dump_path, "KILL 6", ["Ending process 6 (E93SHELL.elf)."])
        check_tasklist(monitor, dump_path, [(1, 0, "E93SHELL.elf")])
        type_text(monitor, "cls\n")
        type_text(monitor, "pwd\nend\n")
        wait_for_text(monitor, dump_path,
                      ">pwd\nD:\\docs\n>end\n"
                      "This is the first shell; there is no other shell to go back to.\n"
                      "Type SHUTDOWN to turn off the computer.\n>", COMMAND_TIMEOUT)

        print("Checking the REBOOT command...")
        wait_for_restart(monitor, dump_path, "reboot")
        print("Checking the SHUTDOWN /R command...")
        wait_for_restart(monitor, dump_path, "shutdown /r")

        print("Checking the SHUTDOWN command...")
        type_text(monitor, "cls\n")
        type_text(monitor, "shutdown\n")
        try:
            qemu.wait(timeout=BOOT_TIMEOUT)
        except subprocess.TimeoutExpired:
            raise AssertionError("QEMU was not turned off by SHUTDOWN:\n" + read_screen(monitor, dump_path))
        assert qemu.returncode == 0, "QEMU ended with %d after SHUTDOWN" % qemu.returncode
    finally:
        stop_qemu(qemu, monitor)


# What VIDMODE lists for the VGA, in its order. Modes 0-8 keep the numbers
# of the old VGAMODE command, which GRUB menus use (vga_mode=N).
VIDMODE_VGA_LINES = [
    "VGA: color display",
    "   0: 40x25 text, 16 colors (mode 01h)",
    "   1: 80x25 text, 16 colors (mode 03h) (current)",
    "   2: 80x50 text, 16 colors",
    "   3: 90x30 text, 16 colors",
    "   4: 90x60 text, 16 colors",
    "   5: 640x480, 16 colors (mode 12h)",
    "   6: 320x200, 256 colors (mode 13h)",
    "   7: 320x240, 256 colors (Mode X)",
    "   8: 320x200, 256 colors (Mode Y)",
    "   9: 80x25 text, monochrome (mode 07h)",
    "  10: 640x350, monochrome (mode 0Fh)",
    "  11: 640x480, monochrome (mode 11h)",
]
VGA_MODE_COUNT = 12

# The end of the VIDMODE list: a mode, then the prompt
VIDMODE_LIST_END = re.compile(r"\n +\d+: [^\n]*\n>")

# A Super VGA mode line: resolution, colors and the VBE mode number
SVGA_MODE_LINE = re.compile(r"\d+x\d+(?: text)?, (?:2|16|256|32K|64K|16M) (?:colors|grays) "
                            r"\(VBE [0-9A-F]{3,4}h(?:, (?:24|32)-bit)?\)")


def read_vidmode_list(monitor, dump_path, address=VGA_TEXT_ADDRESS):
    """Runs VIDMODE and returns the rows of its output and {number: text}
    of the modes. The devices that are not found are not listed, so a mode
    of Super VGA is the last line before the prompt."""
    type_text(monitor, "cls\n")
    type_text(monitor, "vidmode\n")
    rows = read_paged_output(monitor, dump_path, VIDMODE_LIST_END, address=address)
    modes = {}
    for row in rows:
        match = re.match(r" +(\d+): (.+)$", row)
        if match:
            modes[int(match.group(1))] = match.group(2)
    return rows, modes


def find_video_mode(modes, start, end=""):
    """Returns the number of the first Super VGA mode whose text starts with
    start and ends with end."""
    for number in sorted(modes):
        if number >= VGA_MODE_COUNT and modes[number].startswith(start) and modes[number].endswith(end):
            return number
    raise AssertionError("No Super VGA mode %r...%r in %r" % (start, end, modes))


def check_svga_list(rows, modes):
    """Checks the Super VGA part of the VIDMODE output of QEMU's video BIOS
    (SeaVGABIOS): its VBE version and OEM string, and the modes after the
    VGA modes, sorted by resolution."""
    lines = "\n".join(rows)
    assert re.search(r"^Super VGA: VBE [23]\.0, \d+ MB$", lines, re.M), lines
    assert re.search(r"^  OEM: \S.*$", lines, re.M), lines
    svga = sorted(number for number in modes if number >= VGA_MODE_COUNT)
    assert len(svga) >= 8 and svga == list(range(VGA_MODE_COUNT, VGA_MODE_COUNT + len(svga))), lines
    sizes = []
    for number in svga:
        assert SVGA_MODE_LINE.fullmatch(modes[number].replace(" (current)", "")), modes[number]
        width, height = modes[number].split(",")[0].split("x")
        sizes.append((int(width), int(height)))
        assert int(width) <= 1280 and int(height) <= 1024, modes[number]
    assert sizes == sorted(sizes), lines
    # QEMU has no 8514/A and no XGA, which are not listed
    assert not any(row.startswith(("8514/A", "XGA")) for row in rows), lines


def picture_colors(monitor, picture_path):
    """Returns the set of the RGB colors of the QEMU display."""
    _, pixels = read_picture(monitor, picture_path)
    return {pixels[i:i + 3] for i in range(0, len(pixels), 3)}


def has_colors(colors, wanted):
    """Whether each 0xRRGGBB color of wanted is in the RGB colors, give or
    take the low bits that 6-bit DACs and 5 and 6 bit fields lose."""
    for rgb in wanted:
        if not any(all(abs(color[i] - ((rgb >> (16 - 8 * i)) & 0xFF)) <= 8 for i in range(3)) for color in colors):
            raise AssertionError("Color %06X not in %r" % (rgb, colors))
    return True


def check_video_modes(monitor, dump_path, picture_path):
    """Checks VIDMODE and the VGA modes; returns {number: text} of all modes."""
    rows, modes = read_vidmode_list(monitor, dump_path)
    for line in VIDMODE_VGA_LINES:
        assert line in rows, "%r is not in the VIDMODE output:\n%s" % (line, "\n".join(rows))
    assert sum(row.count("(current)") for row in rows) == 1, "\n".join(rows)
    check_svga_list(rows, modes)

    # One device; the mark is green after the cyan mode
    type_text(monitor, "cls\n")
    type_text(monitor, "vidmode vga\n")
    screen = wait_for_text(monitor, dump_path, VIDMODE_VGA_LINES[-1] + "\n>", COMMAND_TIMEOUT)
    assert ">vidmode vga\n" + "\n".join(VIDMODE_VGA_LINES) + "\n>" in screen, screen
    assert text_colors(monitor, dump_path, "1: 80x25 text, 16 colors (mode 03h)") == {CYAN}, screen
    assert text_colors(monitor, dump_path, "(current)") == {GREEN}, screen
    for argument, line in (("8514", "8514/A: not found"), ("8514/a", "8514/A: not found"), ("Xga", "XGA: not found")):
        type_text(monitor, "cls\n")
        type_text(monitor, "vidmode %s\n" % argument)
        wait_for_text(monitor, dump_path, ">vidmode %s\n%s\n>" % (argument, line), COMMAND_TIMEOUT)
    type_text(monitor, "cls\n")
    type_text(monitor, "vidmode svga\n")
    last = max(modes)
    rows = read_paged_output(monitor, dump_path, "%4d: %s\n>" % (last, modes[last]))
    assert "VGA: color display" not in rows and "XGA: not found" not in rows, "\n".join(rows)
    for argument in ("%d" % (last + 1), "x", "12a", "vga2"):
        type_text(monitor, "cls\n")
        type_text(monitor, "vidmode %s\n" % argument)
        wait_for_text(monitor, dump_path, ">vidmode %s\nUnknown video mode: %s\n"
                      "Usage: VIDMODE [number | device], VIDMODE lists the modes.\n>" % (argument, argument),
                      COMMAND_TIMEOUT)

    # QEMU shows the 320 pixel wide modes with doubled pixels
    type_text(monitor, "cls\n")
    for mode, size in ((5, (640, 480)), (6, (640, 400)), (7, (640, 480)), (8, (640, 400)), (10, (640, 350)),
                       (11, (640, 480))):
        type_text(monitor, "vidmode %d\n" % mode)
        wait_for_picture(monitor, picture_path, size, COMMAND_TIMEOUT, stable_count=2)
    # The monochrome modes are black and white
    assert picture_colors(monitor, picture_path) == {b"\0\0\0", b"\xff\xff\xff"}

    # Text modes; the text on the screen is kept when the mode changes
    for mode, text, cols, rows, size in ((2, "VGA 80x50 text, 16 colors", 80, 50, (720, 400)),
                                         (3, "VGA 90x30 text, 16 colors", 90, 30, (720, 480)),
                                         (4, "VGA 90x60 text, 16 colors", 90, 60, (720, 480)),
                                         (0, "VGA 40x25 text, 16 colors (mode 01h)", 40, 25, (640, 400))):
        type_text(monitor, "vidmode %d\n" % mode)
        # The message is cut at the end of a 40 column line
        message = ("Video mode set: %d: %s" % (mode, text))[:cols]
        wait_for_text(monitor, dump_path, message, COMMAND_TIMEOUT, cols, rows)
        wait_for_picture(monitor, picture_path, size, COMMAND_TIMEOUT)

    # 80x25 monochrome text is at 0xB0000, in grays
    type_text(monitor, "vidmode 9\n")
    screen = wait_for_text(monitor, dump_path, "Video mode set: 9: VGA 80x25 text, monoc", COMMAND_TIMEOUT,
                           address=MONO_TEXT_ADDRESS)
    assert ">vidmode 0\n" in screen, screen
    # Not stable_count: the cursor of text modes blinks
    wait_for_picture(monitor, picture_path, (720, 400), COMMAND_TIMEOUT)
    colors = picture_colors(monitor, picture_path)
    assert len(colors) > 2 and all(color[0] == color[1] == color[2] for color in colors), colors

    type_text(monitor, "vidmode 1\n")
    screen = wait_for_text(monitor, dump_path, "Video mode set: 1: VGA 80x25 text, 16 colors (mode 03h)",
                           COMMAND_TIMEOUT)
    for text in ("Video mode set: 7: VGA 320x240, 256 col", "Video mode set: 11: VGA 640x480, monoch",
                 ">vidmode 3\n", ">vidmode 9\n"):
        assert text in screen, screen
    wait_for_picture(monitor, picture_path, (720, 400), COMMAND_TIMEOUT)
    type_text(monitor, "cls\n")
    type_text(monitor, "vidmode vga\n")
    wait_for_text(monitor, dump_path, "   1: 80x25 text, 16 colors (mode 03h) (current)", COMMAND_TIMEOUT)
    return modes


def check_svga_modes(monitor, dump_path, picture_path, modes, font):
    """Sets Super VGA modes of 8, 16 and 32 bits per pixel and checks the
    text that the console draws, and its scrolling."""
    number = find_video_mode(modes, "640x480, 256 colors")
    type_text(monitor, "cls\n")
    type_text(monitor, "vidmode %d\n" % number)
    wait_for_picture(monitor, picture_path, (640, 480), COMMAND_TIMEOUT, stable_count=2)
    type_text(monitor, "cls\n")
    type_text(monitor, "type /boot/unicode.txt\n")
    wait_for_picture(monitor, picture_path, (640, 480), COMMAND_TIMEOUT, stable_count=3)
    check_glyphs(monitor, picture_path, (640, 480), (8, 16), 1, UNICODE_TEXT, font)
    assert has_colors(picture_colors(monitor, picture_path), [0x00AAAA])  # Cyan

    # 16 commands and their output fill 32 rows of the 30: the console
    # scrolls by drawing the cells that change
    type_text(monitor, "cls\n")
    type_text(monitor, "type /boot/test.txt\n")
    for _ in range(15):
        # Keys pressed while TYPE reads the CD would be lost
        time.sleep(0.5)
        monitor.command("sendkey up")
        monitor.command("sendkey ret")
    wait_for_picture(monitor, picture_path, (640, 480), COMMAND_TIMEOUT, stable_count=3)
    for row in (0, 2, 26, 28):
        check_glyphs(monitor, picture_path, (640, 480), (8, 16), row, "Hello from the E93 CD-ROM!", font)
    for row in (1, 27):
        check_glyphs(monitor, picture_path, (640, 480), (8, 16), row, ">type /boot/test.txt", font)
    check_glyphs(monitor, picture_path, (640, 480), (8, 16), 29, ">", font)

    # More rows: the text is kept. The command scrolled the 30 rows once
    # more, so the message is on row 29.
    number = find_video_mode(modes, "1024x768, 16M colors", "32-bit)")
    type_text(monitor, "vidmode %d\n" % number)
    wait_for_picture(monitor, picture_path, (1024, 768), COMMAND_TIMEOUT, stable_count=3)
    check_glyphs(monitor, picture_path, (1024, 768), (8, 16), 27, "Hello from the E93 CD-ROM!", font)
    check_glyphs(monitor, picture_path, (1024, 768), (8, 16), 28, ">vidmode %d" % number, font)
    check_glyphs(monitor, picture_path, (1024, 768), (8, 16), 29,
                 "Video mode set: %d: Super VGA 1024x768, 16M colors" % number, font)
    # Cyan, green and magenta text
    assert has_colors(picture_colors(monitor, picture_path), [0x00AAAA, 0x00AA00, 0xAA00AA])

    # 15, 16 and 24 bits per pixel
    for start, end, size in (("800x600, 32K colors", ")", (800, 600)),
                             ("800x600, 64K colors", ")", (800, 600)),
                             ("640x480, 16M colors", "24-bit)", (640, 480))):
        number = find_video_mode(modes, start, end)
        type_text(monitor, "cls\n")
        type_text(monitor, "vidmode %d\n" % number)
        wait_for_picture(monitor, picture_path, size, COMMAND_TIMEOUT, stable_count=2)
        type_text(monitor, "type /boot/test.txt\n")
        wait_for_picture(monitor, picture_path, size, COMMAND_TIMEOUT, stable_count=3)
        check_glyphs(monitor, picture_path, size, (8, 16), 1, "Video mode set: %d: Super VGA %s" % (number, start),
                     font)
        check_glyphs(monitor, picture_path, size, (8, 16), 3, "Hello from the E93 CD-ROM!", font)

    type_text(monitor, "type /boot/test.txt\n")
    type_text(monitor, "vidmode 1\n")
    screen = wait_for_text(monitor, dump_path, "Video mode set: 1: VGA 80x25 text, 16 colors (mode 03h)",
                           COMMAND_TIMEOUT)
    assert ">type /boot/test.txt\nHello from the E93 CD-ROM!\n>vidmode 1\n" in screen, screen
    wait_for_picture(monitor, picture_path, (720, 400), COMMAND_TIMEOUT)


def kernel_arguments(iso_path, command_line):
    """QEMU arguments that start E93.elf (next to the ISO image) with QEMU's
    own Multiboot loader and the command line, without the GRUB menu: QEMU
    loses some of the keys that would edit an entry of the GRUB 2 menu.
    The shell's ELF file (build/shell/E93SHELL.elf) is its module, as in
    the GRUB 2 menu."""
    build_path = os.path.dirname(os.path.abspath(iso_path))
    elf_path = os.path.join(build_path, "E93.elf")
    shell_path = os.path.join(build_path, "shell", "E93SHELL.elf")
    return ["-kernel", elf_path, "-append", command_line, "-initrd", shell_path]


def run_svga_boot(iso_path, temp_dir, number, font):
    """Boots with a Super VGA mode number in the vga_mode parameter."""
    monitor_path = os.path.join(temp_dir, "monitor_svga.sock")
    dump_path = os.path.join(temp_dir, "screen_svga.bin")
    picture_path = os.path.join(temp_dir, "screen_svga.ppm")

    qemu = start_qemu(iso_path, monitor_path, kernel_arguments(iso_path, "win_mode=0 vga_mode=%d" % number))
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Booting with vga_mode=%d (640x480, 256 colors)..." % number)
        wait_for_picture(monitor, picture_path, (640, 480), BOOT_TIMEOUT, stable_count=6)
        check_glyphs(monitor, picture_path, (640, 480), (8, 16), 0, "Found a VGA compatible video card.", font)
        type_text(monitor, "vidmode 1\n")
        screen = wait_for_text(monitor, dump_path, "Video mode set: 1: VGA 80x25 text, 16 colors (mode 03h)",
                               COMMAND_TIMEOUT)
        assert "Type HELP for help." in screen and "Unknown video mode" not in screen, screen
        rows, modes = read_vidmode_list(monitor, dump_path)
        assert modes[number].startswith("640x480, 256 colors"), modes[number]
    finally:
        stop_qemu(qemu, monitor)


def run_cirrus_boot(iso_path, temp_dir, font):
    """Boots with QEMU's Cirrus Logic GD5446, whose video BIOS has VBE too."""
    monitor_path = os.path.join(temp_dir, "monitor_cirrus.sock")
    dump_path = os.path.join(temp_dir, "screen_cirrus.bin")
    picture_path = os.path.join(temp_dir, "screen_cirrus.ppm")

    qemu = start_qemu(iso_path, monitor_path, ["-vga", "cirrus"])
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Checking Super VGA modes of the Cirrus Logic GD5446...")
        wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
        rows, modes = read_vidmode_list(monitor, dump_path)
        check_svga_list(rows, modes)
        for start, end, size in (("640x480, 64K colors", ")", (640, 480)),
                                 ("800x600, 16M colors", "24-bit)", (800, 600)),
                                 ("1024x768, 256 colors", ")", (1024, 768))):
            number = find_video_mode(modes, start, end)
            type_text(monitor, "cls\n")
            type_text(monitor, "vidmode %d\n" % number)
            wait_for_picture(monitor, picture_path, size, COMMAND_TIMEOUT, stable_count=3)
            check_glyphs(monitor, picture_path, size, (8, 16), 1, "Video mode set: %d: Super VGA %s" % (number, start),
                         font)
        print("  %d modes" % len([number for number in modes if number >= VGA_MODE_COUNT]))
        type_text(monitor, "vidmode 1\n")
        wait_for_text(monitor, dump_path, "Video mode set: 1: VGA 80x25 text, 16 colors (mode 03h)", COMMAND_TIMEOUT)
    finally:
        stop_qemu(qemu, monitor)


def run_mono_boot(iso_path, temp_dir):
    """Boots with mono=1, as on a monochrome display, and with the new name
    of the mode parameter, video_mode, for 640x350 monochrome graphics."""
    monitor_path = os.path.join(temp_dir, "monitor_mono.sock")
    dump_path = os.path.join(temp_dir, "screen_mono.bin")
    picture_path = os.path.join(temp_dir, "screen_mono.ppm")

    qemu = start_qemu(iso_path, monitor_path,
                      kernel_arguments(iso_path, "win_mode=0 vga_mode=1 video_mode=10 mono=1"))
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Booting with a monochrome display (mono=1 video_mode=10)...")
        wait_for_picture(monitor, picture_path, (640, 350), BOOT_TIMEOUT, stable_count=6)
        assert picture_colors(monitor, picture_path) == {b"\0\0\0", b"\xff\xff\xff"}
        type_text(monitor, "vidmode 9\n")
        screen = wait_for_text(monitor, dump_path, "Video mode set: 9: VGA 80x25 text, monochrome (mode 07h)",
                               COMMAND_TIMEOUT, address=MONO_TEXT_ADDRESS)
        assert "Your video card is VGA compatible, with a monochrome display!" in screen, screen
        assert "Type HELP for help." in screen, screen
        rows, modes = read_vidmode_list(monitor, dump_path, address=MONO_TEXT_ADDRESS)
        for line in ("VGA: monochrome display", "   1: 80x25 text, 16 grays (mode 03h)",
                     "   5: 640x480, 16 grays (mode 12h)", "   9: 80x25 text, monochrome (mode 07h) (current)",
                     "  11: 640x480, monochrome (mode 11h)"):
            assert line in rows, "%r is not in the VIDMODE output:\n%s" % (line, "\n".join(rows))
        check_svga_list(rows, modes)
        assert all("grays" in modes[number] for number in modes if number >= VGA_MODE_COUNT), modes
        # The color modes are shown in grays
        type_text(monitor, "vidmode 5\n")
        wait_for_picture(monitor, picture_path, (640, 480), COMMAND_TIMEOUT, stable_count=2)
        colors = picture_colors(monitor, picture_path)
        assert len(colors) > 2 and all(color[0] == color[1] == color[2] for color in colors), colors
    finally:
        stop_qemu(qemu, monitor)


def run_graphics_boot(iso_path, temp_dir):
    """Boots the 640x480x4 graphics entry of the GRUB menu."""
    monitor_path = os.path.join(temp_dir, "monitor_graphics.sock")
    dump_path = os.path.join(temp_dir, "screen_graphics.bin")
    picture_path = os.path.join(temp_dir, "screen_graphics.ppm")

    qemu = start_qemu(iso_path, monitor_path)
    monitor = None
    try:
        monitor = Monitor(monitor_path)

        print("Choosing the 640x480x4 graphics entry in GRUB...")
        wait_for_text(monitor, dump_path, "E93 (640x480x4 Graphics)", BOOT_TIMEOUT)
        monitor.command("sendkey down")
        monitor.command("sendkey ret")

        # The shell is ready when the picture stops changing
        wait_for_picture(monitor, picture_path, (640, 480), BOOT_TIMEOUT, stable_count=6)

        print("Going back to 80x25 text with the VIDMODE command...")
        type_text(monitor, "vidmode 1\n")
        screen = wait_for_text(monitor, dump_path, "Video mode set: 1: VGA 80x25 text, 16 colors (mode 03h)",
                               COMMAND_TIMEOUT)
        assert "Type HELP for help." in screen, screen
        assert ">vidmode 1\n" in screen, screen

        print("Checking UTF-8 text and the graphics mode font...")
        type_text(monitor, "vidmode 5\n")
        type_text(monitor, "cls\n")
        type_text(monitor, "type /boot/unicode.txt\n")
        wait_for_picture(monitor, picture_path, (640, 480), COMMAND_TIMEOUT, stable_count=4)
        check_glyphs(monitor, picture_path, (640, 480), (8, 16), 1, UNICODE_TEXT,
                     read_hex_font("unscii-16.hex"))

        print("Checking the cursor of typing in and typing over...")
        type_text(monitor, "cls\n")
        # The cursor is after the prompt: an underline, a block after Insert
        for key, lines in ((None, [0] * 15 + [0xFF]), ("insert", [0xFF] * 16), ("insert", [0] * 15 + [0xFF])):
            if key is not None:
                press(monitor, key)
            wait_for_picture(monitor, picture_path, (640, 480), COMMAND_TIMEOUT, stable_count=2)
            drawn = cell_lines(read_picture(monitor, picture_path)[1], (640, 480), (8, 16), 1, 0)
            assert drawn == lines, "The cursor cell is %r, not %r" % (drawn, lines)
    finally:
        stop_qemu(qemu, monitor)


# The disk boot: hard disks with FAT16, FAT32, FAT12, exFAT and FATX
# volumes, made with the tools of the host, and the drive letters they get
DISK_TOOLS = ("mkfs.fat", "fsck.fat", "mmd", "mcopy", "mdir", "sfdisk", "mkfs.exfat", "fsck.exfat")
DISK_DRIVES = [("C:", "FAT16", "IDE 0, MBR 1", "E93FAT16"), ("D:", "FAT32", "IDE 0, MBR 2", "E93FAT32"),
               ("E:", "FAT12", "IDE 0, MBR 5", "E93FAT12"), ("F:", "exFAT", "IDE 1, whole disk", "E93EXFAT"),
               ("G:", "FATX16", "IDE 3, whole disk", "-"), ("H:", "ISO 9660", "IDE 2, CD-ROM", "ISOIMAGE")]
# The partitions of disk 0: (first sector, sectors, FAT type, label)
DISK0_PARTITIONS = [(2048, 40960, 16, "E93FAT16"), (43008, 81920, 32, "E93FAT32"), (126976, 8192, 12, "E93FAT12")]
DISK0_TABLE = ("label: dos\nstart=2048, size=40960, type=6\nstart=43008, size=81920, type=c\n"
               "start=124928, type=5\nstart=126976, size=8192, type=1\n")


def find_host_tool(name):
    for directory in os.environ.get("PATH", "").split(os.pathsep) + ["/usr/sbin", "/sbin"]:
        path = os.path.join(directory, name)
        if os.path.isfile(path) and os.access(path, os.X_OK):
            return path
    return None


def host_tool(name, *arguments, stdin=None):
    environment = dict(os.environ, MTOOLS_SKIP_CHECK="1", LC_ALL="C.UTF-8")
    result = subprocess.run([find_host_tool(name)] + list(arguments), input=stdin, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, universal_newlines=True, env=environment)
    return result


def checked_tool(name, *arguments, stdin=None):
    result = host_tool(name, *arguments, stdin=stdin)
    assert result.returncode == 0, "%s %s:\n%s" % (name, " ".join(arguments), result.stdout)
    return result.stdout


def python_tool(script, *arguments):
    result = subprocess.run([sys.executable, os.path.join(REPOSITORY_DIRECTORY, "tests", script)] + list(arguments),
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    return result


def make_disk_images(temp_dir):
    """Makes the three disks of the disk boot and returns their paths."""
    def text_file(name, text):
        path = os.path.join(temp_dir, name)
        with open(path, "w") as file:
            file.write(text)
        return path

    disk0 = os.path.join(temp_dir, "fat_disk.img")
    with open(disk0, "wb") as image:
        image.truncate(96 << 20)
    checked_tool("sfdisk", "-q", disk0, stdin=DISK0_TABLE)
    for start, sectors, bits, label in DISK0_PARTITIONS:
        options = ["-s", "1"] if bits == 32 else []
        checked_tool("mkfs.fat", "-F", str(bits), "-n", label, "--offset", str(start), *options, disk0,
                     str(sectors // 2))
    fat16, fat32, fat12 = ("%s@@%d" % (disk0, start * 512) for start, _, _, _ in DISK0_PARTITIONS)
    checked_tool("mmd", "-i", fat16, "::/Long Directory Name", "::/docs")
    checked_tool("mcopy", "-i", fat16, text_file("f16.txt", "Hello from FAT16!\n"), "::/docs/A long file name.txt")
    checked_tool("mcopy", "-i", fat16, text_file("hello.txt", "Hello!\n"), "::/HELLO.TXT")
    checked_tool("mcopy", "-i", fat32, text_file("f32.txt", "Hello from FAT32!\n"), "::/README.TXT")
    checked_tool("mcopy", "-i", fat12, text_file("f12.txt", "Hello from the FAT12 logical drive!\n"),
                 "::/logical.txt")

    disk1 = os.path.join(temp_dir, "exfat_disk.img")
    with open(disk1, "wb") as image:
        image.truncate(32 << 20)
    checked_tool("mkfs.exfat", "-L", "E93EXFAT", disk1)
    for arguments in (("mkdir", disk1, "0", "/exFAT directory"),
                      ("put", disk1, "0", "/exFAT directory/long name.txt", text_file("ex.txt", "Hello from exFAT!\n"))):
        result = python_tool("exfat_image.py", *arguments)
        assert result.returncode == 0, result.stdout

    disk3 = os.path.join(temp_dir, "fatx_disk.img")
    for arguments in (("mkfs", disk3, str(32 << 20)), ("mkdir", disk3, "0", "/games"),
                      ("put", disk3, "0", "/games/readme.txt", text_file("fx.txt", "Hello from FATX!\n"))):
        result = python_tool("fatx_image.py", *arguments)
        assert result.returncode == 0, result.stdout
    return disk0, disk1, disk3


def run_and_expect(monitor, dump_path, command, output_lines):
    """Clears the screen, runs the command and waits for exactly its output."""
    type_text(monitor, "cls\n")
    type_text(monitor, command + "\n")
    wait_for_text(monitor, dump_path, ">" + command + "\n" + "".join(line + "\n" for line in output_lines) + ">",
                  COMMAND_TIMEOUT)


def check_disk_images(temp_dir, disk0, disk1, disk3, made, removed):
    """Checks the disks with the tools of the host after E93 has used them."""
    def check_fat(image, label):
        result = host_tool("fsck.fat", "-n", image)
        lines = [line for line in result.stdout.split("\n") if line and not line.startswith("fsck.fat ")]
        assert result.returncode == 0 and len(lines) == 1, "fsck.fat %s:\n%s" % (label, result.stdout)
        paths = set(line[2:].rstrip("/") for line in checked_tool("mdir", "-i", image, "-/", "-b", "::/").split("\n")
                    if line.startswith("::/"))
        return paths

    with open(disk0, "rb") as image:
        data = image.read()
    paths = {}
    for start, sectors, bits, label in DISK0_PARTITIONS:
        part = os.path.join(temp_dir, label + ".img")
        with open(part, "wb") as image:
            image.write(data[start * 512:(start + sectors) * 512])
        paths[label[3:]] = check_fat(part, label)
    result = host_tool("fsck.exfat", "-n", disk1)
    assert result.returncode == 0 and ": clean." in result.stdout, result.stdout
    paths["EXFAT"] = set(line.split("\t")[1] for line in python_tool("exfat_image.py", "ls", disk1, "0")
                         .stdout.split("\n") if line)
    result = python_tool("fatx_image.py", "check", disk3, "0")
    assert result.returncode == 0, result.stdout
    paths["FATX"] = set(line.split("\t")[1] for line in python_tool("fatx_image.py", "ls", disk3, "0")
                        .stdout.split("\n") if line)
    for volume, path in made:
        assert path in paths[volume], "%s is not on %s: %r" % (path, volume, sorted(paths[volume]))
    for volume, path in removed:
        assert path not in paths[volume], "%s is still on %s" % (path, volume)


def user_program(code):
    """Makes an E93 application (an i386 ELF executable linked at 0, see
    src/user/user.ld) of the machine code, with one segment."""
    header = struct.pack("<4sBBBB8xHHIIIIIHHHHHH", b"\x7fELF", 1, 1, 1, 0, 2, 3, 1, 0, 52, 0, 0, 52, 32, 1, 0, 0, 0)
    program = struct.pack("<8I", 1, 84, 0, 0, len(code), len(code), 5, 1)
    return header + program + code


# The end of a test application: exits with EAX as its exit code
USER_EXIT = b"\x89\xc3\xb8\x00\x00\x00\x00\xcd\x80"

# Test applications that try what ring 3 must not do, or call the kernel
# wrongly, and what RUN prints for them
USER_MODE_PROGRAMS = [
    # CLI: a privileged instruction
    ("CLI.ELF", b"\xfa" + USER_EXIT, ["CLI.ELF was stopped: General Protection Fault at 0x0"]),
    # HLT
    ("HLT.ELF", b"\xf4" + USER_EXIT, ["HLT.ELF was stopped: General Protection Fault at 0x0"]),
    # IN AL, 60h: the I/O ports are closed to ring 3
    ("PORT.ELF", b"\xe4\x60" + USER_EXIT, ["PORT.ELF was stopped: General Protection Fault at 0x0"]),
    # INT 21h: only INT 80h may be called from ring 3; GP with the IDT entry
    ("INT21.ELF", b"\xcd\x21" + USER_EXIT,
     ["INT21.ELF was stopped: General Protection Fault at 0x0, error code 0x10A"]),
    # Exit code 7
    ("EXIT7.ELF", b"\xb8\x07\x00\x00\x00" + USER_EXIT, ["The application ended with exit code 7."]),
    # E93_SYS_WRITE from an address outside the application: refused
    ("BADPTR.ELF", b"\xb8\x01\x00\x00\x00\xbb\x00\x00\x10\x00\xb9\x05\x00\x00\x00\xcd\x80" + USER_EXIT,
     ["The application ended with exit code -1."]),
    # E93_SYS_COMMAND and E93_SYS_RUN are for the shell only
    ("COMMAND.ELF", b"\xb8\x07\x00\x00\x00\xcd\x80" + USER_EXIT, ["The application ended with exit code -1."]),
    ("NESTED.ELF", b"\xb8\x08\x00\x00\x00\xcd\x80" + USER_EXIT, ["The application ended with exit code -1."]),
    # E93_SYS_PARENT_ID: the first shell (PID 1) started it
    ("PARENT.ELF", b"\xb8\x0c\x00\x00\x00\xcd\x80" + USER_EXIT, ["The application ended with exit code 1."]),
    # An unknown system call
    ("UNKNOWN.ELF", b"\xb8\x63\x00\x00\x00\xcd\x80" + USER_EXIT, ["The application ended with exit code -1."]),
]


def run_user_mode_boot(iso_path, temp_dir):
    """Runs E93HELLO.elf from the CD with RUN, and test applications from a
    floppy disk that do what ring 3 must not do: an exception stops them,
    and the shell goes on."""
    if find_host_tool("mkfs.fat") is None or find_host_tool("mcopy") is None:
        print("Skipping the user mode boot: mkfs.fat or mtools not installed")
        return
    floppy = os.path.join(temp_dir, "user_mode.img")
    checked_tool("mkfs.fat", "-C", "-F", "12", "-n", "E93APPS", floppy, "1440")
    for name, code, _ in USER_MODE_PROGRAMS:
        source = os.path.join(temp_dir, name)
        with open(source, "wb") as file:
            file.write(user_program(code))
        checked_tool("mcopy", "-i", floppy, source, "::/" + name)
    with open(os.path.join(temp_dir, "TEXT.ELF"), "w") as file:
        file.write("Not an application\n")
    checked_tool("mcopy", "-i", floppy, os.path.join(temp_dir, "TEXT.ELF"), "::/TEXT.ELF")
    # JMP $: runs until QEMU is stopped
    with open(os.path.join(temp_dir, "LOOP.ELF"), "wb") as file:
        file.write(user_program(b"\xeb\xfe"))
    checked_tool("mcopy", "-i", floppy, os.path.join(temp_dir, "LOOP.ELF"), "::/LOOP.ELF")

    monitor_path = os.path.join(temp_dir, "monitor_user_mode.sock")
    dump_path = os.path.join(temp_dir, "screen_user_mode.bin")
    qemu = start_qemu(iso_path, monitor_path, ["-drive", "file=%s,if=floppy,format=raw" % floppy])
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Checking RUN and user mode...")
        wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
        # The application of the CD, with and without its extension
        for command in ("run \\apps\\E93HELLO.elf", "RUN d:/APPS/e93hello", 'run "\\apps\\e93hello.elf"'):
            run_and_expect(monitor, dump_path, command, ["Hello, World!"])
        run_and_expect(monitor, dump_path, "cd \\apps", [])
        run_and_expect(monitor, dump_path, "run e93hello", ["Hello, World!"])
        run_and_expect(monitor, dump_path, "cd \\", [])
        for command, message in (("run", "Usage: RUN <file>"),
                                 ("run \\apps\\missing.elf", "File not found: \\apps\\missing.elf"),
                                 ("run \\apps", "This is a directory: \\apps"),
                                 ("run \\docs\\license.txt", "Not an E93 application: \\docs\\license.txt"),
                                 ("run a:\\text.elf", "Not an E93 application: a:\\text.elf"),
                                 ('run "\\apps\\e93hello.elf', "The closing \" is missing.")):
            run_and_expect(monitor, dump_path, command, [message])
        # Exceptions stop the applications, the kernel refuses what they may
        # not do, and the shell goes on
        for name, _, lines in USER_MODE_PROGRAMS:
            run_and_expect(monitor, dump_path, "run a:\\" + name.lower(), lines)
        run_and_expect(monitor, dump_path, "run a:\\cli", USER_MODE_PROGRAMS[0][2])
        run_and_expect(monitor, dump_path, "run \\apps\\e93hello", ["Hello, World!"])
        run_and_expect(monitor, dump_path, "pwd", ["D:\\"])
        type_text(monitor, "cls\n")
        type_text(monitor, "help run\n")
        wait_for_text(monitor, dump_path,
                      ">help run\n"
                      "RUN: Runs an application in user mode.\n"
                      "Usage: RUN <file>\n"
                      "  file: The application, such as \\APPS\\E93HELLO.elf. Without an extension,\n"
                      "  RUN also tries the name with .ELF. E93's applications are in \\APPS.\n"
                      ">", COMMAND_TIMEOUT)
        print("  %d test applications" % len(USER_MODE_PROGRAMS))

        # An application that runs: in ring 3, with IOPL 0, and with code,
        # data and stack segments that cover only its memory: its 2 bytes
        # and the 16 KB stack after them, at a 16-byte boundary. (QEMU's
        # emulator does not check the segment limits of memory accesses, so
        # an access beyond them cannot be tried here.)
        type_text(monitor, "cls\n")
        type_text(monitor, "run a:\\loop\n")
        time.sleep(1)
        registers = monitor.command("info registers").decode("ascii", "replace")
        match = re.search(r"EFL=([0-9a-f]{8}) .*CPL=3", registers)
        assert match and int(match.group(1), 16) & 0x3200 == 0x0200, registers
        bases = set()
        for name, selector, kind in (("CS", 0x3B, "fa"), ("DS", 0x43, "f3"), ("SS", 0x43, "f3"), ("ES", 0x43, "f3")):
            match = re.search(r"^%s =([0-9a-f]{4}) ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) DPL=3" % name, registers,
                              re.M)
            assert match and int(match.group(1), 16) == selector, registers
            assert int(match.group(3), 16) == 0x10 + 16384 - 1 and match.group(4)[4:6] == kind, registers
            bases.add(int(match.group(2), 16))
        assert len(bases) == 1 and bases.pop() >= 0x100000, registers
    finally:
        stop_qemu(qemu, monitor)


def run_disk_boot(iso_path, temp_dir):
    """Boots with hard disks that have partitions and FAT, exFAT and FATX
    volumes, uses them with DRIVES, DIR, TYPE, CD, MKDIR, MD, RMDIR and RD,
    and then checks them with the tools of the host."""
    missing = [name for name in DISK_TOOLS if find_host_tool(name) is None]
    if missing:
        print("Skipping the disk boot: %s not installed" % ", ".join(missing))
        return
    disk0, disk1, disk3 = make_disk_images(temp_dir)
    monitor_path = os.path.join(temp_dir, "monitor_disks.sock")
    dump_path = os.path.join(temp_dir, "screen_disks.bin")
    arguments = ["-drive", "file=%s,format=raw,if=ide,index=0" % disk0,
                 "-drive", "file=%s,format=raw,if=ide,index=1" % disk1,
                 "-drive", "file=%s,format=raw,if=ide,index=3" % disk3]

    qemu = start_qemu(iso_path, monitor_path, arguments)
    monitor = None
    made = [("FAT16", "/E93 made this"), ("FAT16", "/newdir"), ("FAT32", "/FAT32 long directory"),
            ("FAT12", "/logical dir"), ("EXFAT", "/exFAT made by E93"), ("FATX", "/games/E93 save")]
    removed = [("FAT16", "/to remove"), ("FAT32", "/rd test")]
    try:
        monitor = Monitor(monitor_path)
        print("Checking hard disks with FAT16, FAT32, FAT12, exFAT and FATX volumes...")
        wait_for_text(monitor, dump_path, "E93 (80x25 Text)", BOOT_TIMEOUT)
        monitor.command("sendkey ret")
        screen = wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
        # The volumes are not listed at startup; DRIVES lists them
        check_startup_screen(screen)

        # DRIVES: a row for each volume; the CD-ROM is the current drive
        rows = command_rows(monitor, dump_path, "drives")
        assert rows[0] == "Drive  Type     Size      Free      Label        Where", "\n".join(rows)
        # QEMU's floppy drive A: has no disk
        assert rows[1:3] == [FLOPPY_EMPTY_ROW, "  No disk in the drive"], "\n".join(rows)
        for index, (letter, fs, where, label) in enumerate(DISK_DRIVES):
            match = re.fullmatch(r"(\S+) +(\S+(?: 9660)?) +([0-9.]+ [KMG]?B|[0-9]+ bytes) +(\S+(?: \S+)?) +(\S+) +(.+)",
                                 rows[3 + index])
            assert match and match.group(1) == letter and match.group(2) == fs and match.group(5) == label and \
                match.group(6) == where, "%r\n%s" % (rows[3 + index], "\n".join(rows))
        assert rows[-2:] == ["  Read-only: CD-ROM", "Current drive: H:"], "\n".join(rows)

        # DIR shows the short and the long names of FAT, and the names of
        # the others; TYPE reads files of every volume
        type_text(monitor, "cls\n")
        type_text(monitor, "dir c:\\\n")
        screen = wait_for_text(monitor, dump_path, "3 entries\n", COMMAND_TIMEOUT)
        rows = screen.split("\n")
        assert "Directory of C:\\" in rows, screen
        assert any(row.endswith("  <DIR>       LONGDI~1     Long Directory Name") for row in rows), screen
        assert any(row.endswith("  <DIR>       DOCS         docs") for row in rows), screen
        assert any(re.fullmatch(r"[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2} +7 HELLO\.TXT +HELLO\.TXT", row)
                   for row in rows), screen
        assert any(row.startswith("7 bytes in 1 file, ") and row.endswith(" free") for row in rows), screen
        for command, text in (("type c:\\docs\\a long file name.txt", "Hello from FAT16!"),
                              ("type D:README.TXT", "Hello from FAT32!"),
                              ("type e:/LOGICAL.TXT", "Hello from the FAT12 logical drive!"),
                              ('type "f:\\exFAT directory\\LONG NAME.txt"', "Hello from exFAT!"),
                              ("type g:\\games\\readme.txt", "Hello from FATX!")):
            run_and_expect(monitor, dump_path, command, [text])
        type_text(monitor, "cls\n")
        type_text(monitor, "dir f:\n")
        screen = wait_for_text(monitor, dump_path, "1 entries\n", COMMAND_TIMEOUT)
        assert any(row.endswith("  <DIR>       exFAT directory") for row in screen.split("\n")), screen

        # Each drive has its own current directory
        run_and_expect(monitor, dump_path, "c:", [])
        run_and_expect(monitor, dump_path, "cd docs", [])
        run_and_expect(monitor, dump_path, "f:", [])
        run_and_expect(monitor, dump_path, 'cd "exFAT directory"', [])
        run_and_expect(monitor, dump_path, "pwd", ["F:\\exFAT directory"])
        run_and_expect(monitor, dump_path, "cd c:", ["C:\\docs"])
        run_and_expect(monitor, dump_path, "type c:a long file name.txt", ["Hello from FAT16!"])
        run_and_expect(monitor, dump_path, "c:", [])
        run_and_expect(monitor, dump_path, "pwd", ["C:\\docs"])
        run_and_expect(monitor, dump_path, "cd \\", [])
        run_and_expect(monitor, dump_path, "z:", ["Invalid drive: Z:"])

        # Making and removing directories, with the long and the short names
        for command in ("mkdir C:\\E93 made this", "md c:\\newdir", "md D:\\FAT32 long directory",
                        "mkdir e:\\logical dir", "md f:\\exFAT made by E93", "mkdir G:\\games\\E93 save",
                        "md c:\\to remove", "rd c:\\to remove", "mkdir d:\\rd test", "rmdir d:\\rd test"):
            run_and_expect(monitor, dump_path, command, [])
        # F:'s current directory is "exFAT directory": it cannot be removed
        run_and_expect(monitor, dump_path, "rd f:\\exFAT directory",
                       ["The current directory cannot be removed: f:\\exFAT directory"])
        run_and_expect(monitor, dump_path, "cd f:\\", [])
        run_and_expect(monitor, dump_path, "cd c:\\newdir", [])
        for command, message in (("rmdir f:\\exFAT directory", "The directory is not empty: f:\\exFAT directory"),
                                 ("md c:\\docs", "A file or directory with this name exists: c:\\docs"),
                                 ("md h:\\x", "The drive is read-only (CD-ROM): h:\\x"),
                                 ("rd c:\\newdir", "The current directory cannot be removed: c:\\newdir"),
                                 ("rd c:\\HELLO.TXT", "Not a directory: c:\\HELLO.TXT"),
                                 ("md c:\\bad|name", "Invalid name: c:\\bad|name"),
                                 ("md z:\\x", "Invalid drive: z:\\x"),
                                 ("rd c:\\", "The root directory cannot be removed: c:\\"),
                                 ("rd", "Usage: RD <path>")):
            run_and_expect(monitor, dump_path, command, [message])
        run_and_expect(monitor, dump_path, "cd ..", [])
        type_text(monitor, "cls\n")
        type_text(monitor, "dir c:\n")
        screen = wait_for_text(monitor, dump_path, "5 entries\n", COMMAND_TIMEOUT)
        rows = screen.split("\n")
        assert any(row.endswith("  <DIR>       E93MAD~1     E93 made this") for row in rows), screen
        assert any(row.endswith("  <DIR>       NEWDIR       newdir") for row in rows), screen
        type_text(monitor, "cls\n")
        type_text(monitor, "help md\n")
        wait_for_text(monitor, dump_path,
                      ">help md\nMD: Makes a directory (short for MKDIR).\nUsage: MD <path>\n"
                      "  path: The new directory, such as C:\\NEW, NEW or \"Long name\".\n>", COMMAND_TIMEOUT)
        check_file_commands(monitor, dump_path)
    finally:
        stop_qemu(qemu, monitor)

    check_disk_images(temp_dir, disk0, disk1, disk3, [item for item in made + FILES_MADE if item not in FILES_REMOVED],
                      removed + FILES_REMOVED)
    check_written_files(temp_dir, disk3)
    print("  %d volumes; fsck.fat, fsck.exfat, mdir and fatx_image.py agree" % len(DISK_DRIVES))


# What check_file_commands() leaves on the disks of the disk boot, and takes
# away from them
FILES_MADE = [("FAT16", "/licenses/license.txt"), ("FAT16", "/licenses/gplv3.txt"), ("FAT16", "/licenses/bsd3.txt"),
              ("FAT16", "/licenses/cc0.txt"), ("FAT16", "/long name.txt"), ("FAT16", "/E93 made this/newdir"),
              ("FAT16", "/docs"), ("FAT32", "/note.txt"), ("FATX", "/moved readme.txt")]
FILES_REMOVED = [("FAT16", "/HELLO.TXT"), ("FAT16", "/note.txt"), ("FAT16", "/test.txt"), ("FAT16", "/newdir"),
                 ("FAT16", "/empty file.txt"), ("FAT16", "/docs/A long file name.txt"), ("FAT16", "/docs/moved.txt"),
                 ("FATX", "/games/readme.txt")]


def answer_prompt(monitor, dump_path, command, prompt, key, output_lines):
    """Runs a command that asks a question, answers it with the key and
    waits for exactly the output after it."""
    type_text(monitor, "cls\n")
    type_text(monitor, command + "\n")
    wait_for_text(monitor, dump_path, ">" + command + "\n" + prompt.rstrip(), COMMAND_TIMEOUT)
    type_text(monitor, key)
    wait_for_text(monitor, dump_path, ">" + command + "\n" + prompt + key.upper() + "\n" +
                  "".join(line + "\n" for line in output_lines) + ">", COMMAND_TIMEOUT)


def check_file_commands(monitor, dump_path):
    """NEWFILE, COPY (from the CD-ROM, and between drives), MOVE, DEL and
    DELETE on the disks of the disk boot."""
    print("Checking NEWFILE, COPY, MOVE, DEL and DELETE...")
    cd = [letter for letter, fs, _, _ in DISK_DRIVES if fs == "ISO 9660"][0].lower()
    for command, output in (("newfile c:\\note.txt Hello from NEWFILE", []),
                            ("type c:\\note.txt", ["Hello from NEWFILE"]),
                            ("newfile c:\\note.txt x", ["A file or directory with this name exists: c:\\note.txt"]),
                            ('newfile "c:\\empty file.txt"', []),
                            ("copy %s\\boot\\test.txt c:\\" % cd, ["1 file(s) copied"]),
                            ("type c:\\test.txt", ["Hello from the E93 CD-ROM!"]),
                            ("md c:\\licenses", []),
                            ("copy %s\\docs\\*.txt c:\\licenses" % cd, ["4 file(s) copied"]),
                            ('copy "f:\\exFAT directory\\long name.txt" c:', ["1 file(s) copied"]),
                            ("copy /y %s\\boot\\test.txt c:\\" % cd, ["1 file(s) copied"])):
        run_and_expect(monitor, dump_path, command, output)
    # A file that is there is replaced only after asking
    answer_prompt(monitor, dump_path, "copy %s\\boot\\test.txt c:\\" % cd,
                  "Overwrite C:\\test.txt (Yes/No/All)? ", "n", ["0 file(s) copied"])
    answer_prompt(monitor, dump_path, "copy %s\\boot\\test.txt c:\\" % cd,
                  "Overwrite C:\\test.txt (Yes/No/All)? ", "y", ["1 file(s) copied"])
    for command, output in (("move c:\\test.txt c:\\docs\\moved.txt", ["1 file(s) moved"]),
                            ("move c:\\note.txt d:\\", ["1 file(s) moved"]),
                            ("type d:\\note.txt", ["Hello from NEWFILE"]),
                            ('move c:\\newdir "c:\\E93 made this"', ["1 directory moved"]),
                            ('move g:\\games\\readme.txt "g:\\moved readme.txt"', ["1 file(s) moved"]),
                            ('type "g:\\moved readme.txt"', ["Hello from FATX!"]),
                            ("del c:\\HELLO.TXT", []),
                            ("delete c:\\empty file.txt", []),
                            ("del c:\\nothing.txt", ["File not found: c:\\nothing.txt"]),
                            ("del c:\\*.xyz", ["File not found: c:\\*.xyz"]),
                            ("del %s\\boot\\test.txt" % cd,
                             ["The drive is read-only (CD-ROM): %s\\boot\\test.txt" % cd]),
                            ('copy "c:\\long name.txt" %s\\' % cd, ["The drive is read-only (CD-ROM): %s\\" % cd]),
                            ("move c:\\docs c:\\docs\\inner",
                             ["A directory cannot be moved into itself: C:\\docs\\inner", "0 file(s) moved"])):
        run_and_expect(monitor, dump_path, command, output)
    # *.* asks too
    answer_prompt(monitor, dump_path, "del c:\\docs\\*.*",
                  "All files in C:\\docs will be deleted!\nAre you sure (Y/N)? ", "y", [])
    type_text(monitor, "cls\n")
    type_text(monitor, "dir c:\\docs\n")
    wait_for_text(monitor, dump_path, "\n0 entries\n0 bytes in 0 files, ", COMMAND_TIMEOUT)
    type_text(monitor, "cls\n")
    type_text(monitor, "help del\n")
    wait_for_text(monitor, dump_path,
                  ">help del\nDEL: Deletes files.\nUsage: DEL <file>\n"
                  "  file: The file to delete; * and ? in its name choose more files.\n"
                  "  A directory, or *.*, deletes all files in it after asking.\n>", COMMAND_TIMEOUT)


def check_written_files(temp_dir, disk3):
    """The files that E93 wrote, as the tools of the host read them; uses
    the volumes that check_disk_images() took out of disk 0."""
    def mtools_read(label, path):
        environment = dict(os.environ, MTOOLS_SKIP_CHECK="1", LC_ALL="C.UTF-8")
        result = subprocess.run([find_host_tool("mcopy"), "-i", os.path.join(temp_dir, label + ".img"), "::" + path,
                                 "-"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=environment)
        assert result.returncode == 0, result.stdout
        return result.stdout

    for name, source in (("license.txt", "LICENSE"), ("gplv3.txt", "LICENSE.GPLv3"), ("bsd3.txt", "LICENSE.BSD-3-Clause"),
                         ("cc0.txt", "LICENSE.CC0-1.0")):
        with open(os.path.join(REPOSITORY_DIRECTORY, source), "rb") as original:
            assert mtools_read("E93FAT16", "/licenses/" + name) == original.read(), "/licenses/%s differs" % name
    assert mtools_read("E93FAT16", "/long name.txt") == b"Hello from exFAT!\n"
    assert mtools_read("E93FAT32", "/note.txt") == b"Hello from NEWFILE\r\n"
    result = subprocess.run([sys.executable, os.path.join(REPOSITORY_DIRECTORY, "tests", "fatx_image.py"), "cat", disk3,
                             "0", "/moved readme.txt"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert result.returncode == 0 and result.stdout == b"Hello from FATX!\n", result.stdout
    print("  Files written by E93 read back with mcopy and fatx_image.py")


# The floppy boot: QEMU's 82077AA-like controller with a 1.44 MB and a 720 KB
# disk (both in 1.44 MB drives, which QEMU picks for these images), made with
# mkfs.fat and mtools. The QEMU monitor names the drives floppy0 and floppy1.
FLOPPY_TOOLS = ("mkfs.fat", "fsck.fat", "mmd", "mcopy", "mdir")
FLOPPY_EMPTY_ROW = 'A:     -        -         -         -            Floppy A, 2.88 MB 3.5"'
FLOPPY_NESTED = "::/Long Directory/Nested Directory"
FLOPPY_NESTED_TEXT = "Hello from the nested directory of the floppy disk!"
# A file of 79-character lines that spans several cylinders, so that TYPE
# reads it with multi-track reads and seeks; the screen shows every byte
FLOPPY_TRACKS_TEXT = "".join("TRACKS.TXT line %03d: %s\n" % (number, ("%03d" % number) * 19)[:58]
                             for number in range(256))
# An empty drive must answer within this time (seconds)
FLOPPY_EMPTY_LIMIT = 2.0


def make_floppy_image(temp_dir, name, kilobytes, label, files, directories=()):
    """Makes a FAT12 floppy image with the directories and files ([(path,
    text)]) and returns its path."""
    path = os.path.join(temp_dir, name)
    checked_tool("mkfs.fat", "-C", "-F", "12", "-n", label, path, str(kilobytes))
    for directory in directories:
        checked_tool("mmd", "-i", path, directory)
    for index, (target, text) in enumerate(files):
        source = os.path.join(temp_dir, "%s.%d.txt" % (name, index))
        with open(source, "w") as file:
            file.write(text)
        checked_tool("mcopy", "-i", path, source, "::/" + target)
    return path


def timed_command(monitor, dump_path, command, output_lines):
    """Runs a command and returns the seconds from its Enter key to its
    output (exactly output_lines)."""
    type_text(monitor, "cls\n")
    type_text(monitor, command)
    expected = ">" + command + "\n" + "".join(line + "\n" for line in output_lines) + ">"
    start = time.time()
    monitor.command("sendkey ret")
    deadline = start + COMMAND_TIMEOUT
    screen = ""
    while time.time() < deadline:
        screen = read_screen(monitor, dump_path)
        if expected in screen:
            return time.time() - start
        time.sleep(0.05)
    raise AssertionError("Text not found on screen: %r\n--- Screen ---\n%s" % (expected, screen))


def check_empty_floppy_drive(monitor, dump_path):
    """DRIVES lists the empty A:, and DIR A: says quickly that there is no
    disk. Returns the time DIR A: took."""
    rows = command_rows(monitor, dump_path, "drives")
    assert rows[1:3] == [FLOPPY_EMPTY_ROW, "  No disk in the drive"], "\n".join(rows)
    elapsed = timed_command(monitor, dump_path, "dir a:", ["No disk in drive A: a:"])
    assert elapsed < FLOPPY_EMPTY_LIMIT, "DIR A: took %.2f s" % elapsed
    run_and_expect(monitor, dump_path, "a:", ["No disk in drive A: A:"])
    run_and_expect(monitor, dump_path, "pwd", ["D:\\"])
    return elapsed


def drives_row(rows, letter):
    return next(row for row in rows if row.startswith(letter + " "))


def run_floppy_boot(iso_path, temp_dir):
    """Boots with a 1.44 MB disk in A: and a 720 KB one in B:, uses them
    with DRIVES, DIR, TYPE, CD, MKDIR and RMDIR, takes the disk out of A:,
    puts another one in and then a write-protected one, and checks the
    images with the tools of the host afterwards."""
    missing = [name for name in FLOPPY_TOOLS if find_host_tool(name) is None]
    if missing:
        print("Skipping the floppy boot: %s not installed" % ", ".join(missing))
        return
    image_a = make_floppy_image(temp_dir, "floppy_a.img", 1440, "E93FLOPPY",
                                [("Long Directory/Nested Directory/A long file name.txt", FLOPPY_NESTED_TEXT + "\n"),
                                 ("HELLO.TXT", "Hello from A:!\n"), ("TRACKS.TXT", FLOPPY_TRACKS_TEXT)],
                                ["::/Long Directory", FLOPPY_NESTED])
    image_b = make_floppy_image(temp_dir, "floppy_b.img", 720, "E93DD", [("DD.TXT", "Hello from the 720 KB disk!\n")])
    other = make_floppy_image(temp_dir, "floppy_other.img", 1440, "OTHERDISK", [("OTHER.TXT", "Another disk.\n")])
    monitor_path = os.path.join(temp_dir, "monitor_floppy.sock")
    dump_path = os.path.join(temp_dir, "screen_floppy.bin")
    arguments = ["-drive", "if=floppy,index=0,format=raw,file=%s" % image_a,
                 "-drive", "if=floppy,index=1,format=raw,file=%s" % image_b]

    qemu = start_qemu(iso_path, monitor_path, arguments)
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Checking floppy disks in A: (1.44 MB) and B: (720 KB)...")
        wait_for_text(monitor, dump_path, "E93 (80x25 Text)", BOOT_TIMEOUT)
        monitor.command("sendkey ret")
        screen = wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
        check_startup_screen(screen)
        block_info = monitor.command("info block").decode("ascii", "replace")
        assert "floppy0" in block_info and "floppy1" in block_info, block_info

        # The format of each disk is found: 2880 and 1440 sectors
        rows = command_rows(monitor, dump_path, "drives")
        text = "\n".join(rows)
        assert re.fullmatch(r'A: +FAT12 +1\.4 MB +1\.[0-9] MB +E93FLOPPY +Floppy A, 1\.44 MB 3\.5"',
                            drives_row(rows, "A:")), text
        assert re.fullmatch(r'B: +FAT12 +713 KB +7[0-9]{2} KB +E93DD +Floppy B, 1\.44 MB 3\.5"',
                            drives_row(rows, "B:")), text
        assert "No disk" not in text and "Read-only: write" not in text, text

        type_text(monitor, "cls\n")
        type_text(monitor, "dir a:\n")
        screen = wait_for_text(monitor, dump_path, "3 entries\n", COMMAND_TIMEOUT)
        rows = screen.split("\n")
        assert any(row.endswith("  <DIR>       LONGDI~1     Long Directory") for row in rows), screen
        assert any(re.search(r" %d TRACKS\.TXT +TRACKS\.TXT$" % len(FLOPPY_TRACKS_TEXT), row) for row in rows), screen
        run_and_expect(monitor, dump_path, "type b:dd.txt", ["Hello from the 720 KB disk!"])
        run_and_expect(monitor, dump_path, 'type "a:\\long directory\\nested directory\\a long file name.txt"',
                       [FLOPPY_NESTED_TEXT])

        # Every row of the file that spans several cylinders
        expected = type_rows(FLOPPY_TRACKS_TEXT)
        while expected and expected[-1] == "":
            expected.pop()
        type_text(monitor, "cls\n")
        type_text(monitor, "type a:tracks.txt\n")
        lines = read_paged_lines(monitor, dump_path, expected[-1], timeout=60, poll=0.05)
        assert lines == expected, "TYPE A:TRACKS.TXT differs at row %d" % next(
            (index for index, (a, b) in enumerate(zip(lines, expected)) if a != b), min(len(lines), len(expected)))

        # The current drive and directory, and writing on both disks
        run_and_expect(monitor, dump_path, "a:", [])
        run_and_expect(monitor, dump_path, "cd long directory\\nested directory", [])
        run_and_expect(monitor, dump_path, "pwd", ["A:\\Long Directory\\Nested Directory"])
        run_and_expect(monitor, dump_path, "type a long file name.txt", [FLOPPY_NESTED_TEXT])
        for command in ("mkdir E93 floppy dir", "md \\TOP", "mkdir b:\\Made on the 720 KB disk",
                        "md b:\\gone", "rd b:\\gone", "mkdir to remove", "rmdir to remove"):
            run_and_expect(monitor, dump_path, command, [])
        type_text(monitor, "cls\n")
        type_text(monitor, "dir\n")
        screen = wait_for_text(monitor, dump_path, "2 entries\n", COMMAND_TIMEOUT)
        assert any(row.endswith("  <DIR>       E93FLO~1     E93 floppy dir") for row in screen.split("\n")), screen
        run_and_expect(monitor, dump_path, "cd \\", [])

        # Taking the disk out: the next use says so, quickly
        monitor.command("eject floppy0")
        elapsed = timed_command(monitor, dump_path, "dir a:", ["No disk in drive A: a:"])
        assert elapsed < FLOPPY_EMPTY_LIMIT, "DIR A: took %.2f s" % elapsed
        rows = command_rows(monitor, dump_path, "drives")
        assert rows[1:3] == ['A:     -        -         -         -            Floppy A, 1.44 MB 3.5"',
                             "  No disk in the drive"], "\n".join(rows)
        # A: is still the current drive; the next disk starts at its root
        run_and_expect(monitor, dump_path, "pwd", ["A:\\"])

        # Another disk: its files and label, nothing of the old one
        monitor.command("change floppy0 %s raw" % other)
        type_text(monitor, "cls\n")
        type_text(monitor, "dir a:\n")
        screen = wait_for_text(monitor, dump_path, "1 entries\n", COMMAND_TIMEOUT)
        assert "OTHER.TXT" in screen and "TRACKS" not in screen and "LONGDI" not in screen, screen
        rows = command_rows(monitor, dump_path, "drives")
        assert re.fullmatch(r'A: +FAT12 +1\.4 MB +1\.[0-9] MB +OTHERDISK +Floppy A, 1\.44 MB 3\.5"',
                            drives_row(rows, "A:")), "\n".join(rows)

        # The first disk again, write-protected: it can be read, not written
        monitor.command("change floppy0 %s raw read-only" % image_a)
        type_text(monitor, "cls\n")
        type_text(monitor, "dir a:\\\n")
        screen = wait_for_text(monitor, dump_path, "4 entries\n", COMMAND_TIMEOUT)
        assert "TOP" in screen and "OTHER" not in screen, screen
        run_and_expect(monitor, dump_path, "mkdir a:\\x", ["The drive is read-only (write-protected): a:\\x"])
        rows = command_rows(monitor, dump_path, "drives")
        assert drives_row(rows, "A:").startswith("A:     FAT12") and \
            rows[rows.index(drives_row(rows, "A:")) + 1] == "  Read-only: write-protected", "\n".join(rows)
    finally:
        stop_qemu(qemu, monitor)

    for image, made, removed in ((image_a, ["/Long Directory/Nested Directory/E93 floppy dir", "/TOP"],
                                  ["/Long Directory/Nested Directory/to remove", "/x"]),
                                 (image_b, ["/Made on the 720 KB disk"], ["/gone"])):
        result = host_tool("fsck.fat", "-n", image)
        assert result.returncode == 0, "fsck.fat %s:\n%s" % (image, result.stdout)
        paths = set(line[2:].rstrip("/") for line in checked_tool("mdir", "-i", image, "-/", "-b", "::/").split("\n")
                    if line.startswith("::/"))
        for path in made:
            assert path in paths, "%s is not on %s: %r" % (path, image, sorted(paths))
        for path in removed:
            assert path not in paths, "%s is still on %s" % (path, image)
    print("  Eject, change and write protection work; fsck.fat and mdir agree")


def press(monitor, key, times=1):
    for _ in range(times):
        monitor.command("sendkey " + key)
        time.sleep(0.05)


def check_line_editing(monitor, dump_path):
    """Left and Right move in the line; typing and Backspace work there."""
    type_text(monitor, "cls\n")
    type_text(monitor, "pd")
    press(monitor, "left")
    type_text(monitor, "w")
    wait_for_text(monitor, dump_path, ">pwd\n", COMMAND_TIMEOUT)
    # Right stops at the end of the line, Left at its start
    press(monitor, "right", 3)
    type_text(monitor, "x")
    wait_for_text(monitor, dump_path, ">pwdx\n", COMMAND_TIMEOUT)
    press(monitor, "left", 6)
    press(monitor, "backspace")
    press(monitor, "right", 4)
    press(monitor, "backspace")
    # Enter runs the whole line from anywhere in it
    press(monitor, "left", 2)
    press(monitor, "ret")
    wait_for_text(monitor, dump_path, ">pwd\nD:\\\n>", COMMAND_TIMEOUT)

    # A line of two rows: editing in the first row moves the rest
    type_text(monitor, "cls\n")
    type_text(monitor, "a" * 70 + "b" * 20)
    press(monitor, "left", 85)
    type_text(monitor, "XY")
    wait_for_text(monitor, dump_path, ">" + "a" * 5 + "XY" + "a" * 65 + "b" * 7 + "\n" + "b" * 13 + "\n",
                  COMMAND_TIMEOUT)
    press(monitor, "backspace", 2)
    wait_for_text(monitor, dump_path, ">" + "a" * 70 + "b" * 9 + "\n" + "b" * 11 + "\n", COMMAND_TIMEOUT)
    # A line from the history replaces it whole
    press(monitor, "up", 2)
    screen = wait_for_text(monitor, dump_path, ">pwd\n", COMMAND_TIMEOUT)
    assert "a" * 5 not in screen and "b" * 5 not in screen, screen
    press(monitor, "ret")
    wait_for_text(monitor, dump_path, ">pwd\nD:\\\n>", COMMAND_TIMEOUT)


def check_delete_and_insert(monitor, dump_path):
    """Delete removes the character at the cursor; Insert switches to typing
    over the characters, which ends with the line."""
    type_text(monitor, "cls\n")
    type_text(monitor, "pwxd")
    press(monitor, "left", 2)
    press(monitor, "delete")
    wait_for_text(monitor, dump_path, ">pwd\n", COMMAND_TIMEOUT)
    # Nothing to delete at the end of the line
    press(monitor, "right", 2)
    press(monitor, "delete")
    press(monitor, "ret")
    wait_for_text(monitor, dump_path, ">pwd\nD:\\\n>", COMMAND_TIMEOUT)

    # A line of two rows: the rest of the line moves back
    type_text(monitor, "cls\n")
    type_text(monitor, "a" * 70 + "b" * 20)
    press(monitor, "left", 85)
    press(monitor, "delete", 3)
    wait_for_text(monitor, dump_path, ">" + "a" * 67 + "b" * 12 + "\n" + "b" * 8 + "\n", COMMAND_TIMEOUT)
    # The line before CLS
    press(monitor, "up", 2)
    press(monitor, "ret")
    wait_for_text(monitor, dump_path, ">pwd\nD:\\\n>", COMMAND_TIMEOUT)

    # Typing over a character, and adding at the end of the line
    type_text(monitor, "cls\n")
    type_text(monitor, "pq")
    press(monitor, "left")
    press(monitor, "insert")
    type_text(monitor, "wd")
    wait_for_text(monitor, dump_path, ">pwd\n", COMMAND_TIMEOUT)
    # Insert again goes back to putting the characters in
    press(monitor, "left", 3)
    press(monitor, "insert")
    type_text(monitor, "x")
    wait_for_text(monitor, dump_path, ">xpwd\n", COMMAND_TIMEOUT)
    press(monitor, "left")
    press(monitor, "delete")
    press(monitor, "insert")
    press(monitor, "ret")
    wait_for_text(monitor, dump_path, ">pwd\nD:\\\n>", COMMAND_TIMEOUT)
    # A new line starts with putting the characters in
    type_text(monitor, "pd")
    press(monitor, "left")
    type_text(monitor, "w\n")
    wait_for_text(monitor, dump_path, ">pwd\nD:\\\n>pwd\nD:\\\n>", COMMAND_TIMEOUT)


# The keypad keys of QEMU's sendkey and what they type with Num Lock on
KEYPAD_NUMBERS = [("kp_%d" % digit, str(digit)) for digit in range(10)] + [
    ("kp_decimal", "."), ("kp_add", "+"), ("kp_subtract", "-"), ("kp_multiply", "*"), ("kp_divide", "/")]


def check_keypad(monitor, dump_path):
    """With Num Lock on, the keypad types digits; with Num Lock off, and
    with Shift, its keys are the arrow keys, Insert and Delete. Pause does
    not change Num Lock. Num Lock starts as the BIOS left it."""
    type_text(monitor, "cls\n")
    press(monitor, "kp_1")
    press(monitor, "kp_enter")
    screen = wait_for_screen(monitor, dump_path, lambda lines: ">" in lines[1:], "the prompt", COMMAND_TIMEOUT)
    if screen.startswith(">1\n"):
        print("  Num Lock starts on")
    else:
        print("  Num Lock starts off")
        press(monitor, "num_lock")
    press(monitor, "pause")

    type_text(monitor, "cls\n")
    for key, _ in KEYPAD_NUMBERS:
        press(monitor, key)
    typed = "".join(character for _, character in KEYPAD_NUMBERS)
    wait_for_text(monitor, dump_path, ">" + typed + "\n", COMMAND_TIMEOUT)
    # With Shift: Left, Left, Delete (the *) and Insert, then 5 goes over the /
    for key in ("shift-kp_4", "shift-kp_4", "shift-kp_decimal", "shift-kp_0"):
        press(monitor, key)
    press(monitor, "kp_5")
    wait_for_text(monitor, dump_path, ">" + typed[:-2] + "5\n", COMMAND_TIMEOUT)
    # Keypad Enter runs the line
    press(monitor, "kp_enter")
    wait_for_text(monitor, dump_path, "Unrecognized command: " + typed[:-2] + "5\n>", COMMAND_TIMEOUT)

    # Num Lock off: 4 and 6 move, . deletes, 0 is Insert, 8 is Up
    press(monitor, "num_lock")
    type_text(monitor, "cls\n")
    type_text(monitor, "pwxd")
    for key in ("kp_4", "kp_4", "kp_decimal", "kp_6", "kp_0", "kp_0"):
        press(monitor, key)
    # 1, 3, 5, 7 and 9 (End, Page Down, Home, Page Up) do nothing in the shell
    for key in ("kp_1", "kp_3", "kp_5", "kp_7", "kp_9"):
        press(monitor, key)
    wait_for_text(monitor, dump_path, ">pwd\n", COMMAND_TIMEOUT)
    press(monitor, "kp_enter")
    wait_for_text(monitor, dump_path, ">pwd\nD:\\\n>", COMMAND_TIMEOUT)
    type_text(monitor, "cls\n")
    # The history: CLS, PWD, back to CLS, PWD
    for key in ("kp_8", "kp_8", "kp_2", "kp_8"):
        press(monitor, key)
    wait_for_text(monitor, dump_path, ">pwd\n", COMMAND_TIMEOUT)
    press(monitor, "ret")
    wait_for_text(monitor, dump_path, ">pwd\nD:\\\n>", COMMAND_TIMEOUT)
    # The operators do not depend on Num Lock
    press(monitor, "kp_add")
    press(monitor, "kp_subtract")
    press(monitor, "kp_divide")
    press(monitor, "kp_multiply")
    press(monitor, "kp_enter")
    wait_for_text(monitor, dump_path, "Unrecognized command: +-/*\n>", COMMAND_TIMEOUT)
    press(monitor, "num_lock")


def check_beep(monitor, dump_path):
    """BEEP beeps, and BEEP <frequency> <duration> plays the frequency for
    the duration; wrong arguments are reported."""
    type_text(monitor, "cls\n")
    type_text(monitor, "beep\n")
    wait_for_text(monitor, dump_path, ">beep\n>", COMMAND_TIMEOUT)
    type_text(monitor, "cls\n")
    type_text(monitor, "beep 440 1500\n")
    start = time.time()
    wait_for_text(monitor, dump_path, ">beep 440 1500\n>", COMMAND_TIMEOUT)
    assert time.time() - start >= 1.0, "BEEP 440 1500 took %.2f s" % (time.time() - start)
    for arguments, output in (
            ("440", "BEEP takes both a frequency and a duration, or neither.\nType HELP BEEP for its usage."),
            ("x 100", "Unknown argument: x\nType HELP BEEP for its usage."),
            ("440 1o", "Unknown argument: 1o\nType HELP BEEP for its usage."),
            ("440 100 5", "Unknown argument: 5\nType HELP BEEP for its usage."),
            ("123456 100", "Unknown argument: 123456\nType HELP BEEP for its usage."),
            ("19 100", "The frequency must be from 20 to 20000 Hz: 19"),
            ("20001 100", "The frequency must be from 20 to 20000 Hz: 20001"),
            ("440 0", "The duration must be from 1 to 10000 ms: 0"),
            ("440 10001", "The duration must be from 1 to 10000 ms: 10001")):
        type_text(monitor, "cls\n")
        type_text(monitor, "beep %s\n" % arguments)
        wait_for_text(monitor, dump_path, ">beep %s\n%s\n>" % (arguments, output), COMMAND_TIMEOUT)
    type_text(monitor, "cls\n")
    type_text(monitor, "help beep\n")
    wait_for_text(monitor, dump_path,
                  ">help beep\n"
                  "BEEP: Beeps from the PC speaker.\n"
                  "Usage: BEEP [frequency duration]\n"
                  "  frequency: The pitch in Hz, from 20 to 20000; without it, 1000 Hz.\n"
                  "  duration: The length in milliseconds, from 1 to 10000; without it, 100 ms.\n"
                  ">", COMMAND_TIMEOUT)


# What AUDIODEVS and AUDIOTEST print for the PC speaker, and without a
# Sound Blaster
AUDIODEVS_SPEAKER_LINES = ["PC speaker (driver: speaker)", "  PIT channel 2 (ports 42h and 43h) and port 61h"]
AUDIODEVS_SPEAKER_DETAIL = "  Square waves of 20 to 20000 Hz, one at a time"
AUDIODEVS_NO_SB16 = "No Sound Blaster was found at ports 220h, 240h, 260h and 280h."
AUDIOTEST_SPEAKER = "PC speaker: a C major scale, 523 to 1047 Hz... done."
AUDIOTEST_NO_SB16 = "No Sound Blaster was found."
# QEMU's sb16 device: its settings, and the tones of AUDIOTEST
AUDIODEVS_SB16_LINES = ["Sound Blaster 16 (driver: sb16)", "  Port 220h, IRQ 5, DMA 1, 16-bit DMA 5, DSP 4.05"]
AUDIOTEST_SB16_LINES = ["Sound Blaster 16: 440 Hz for 1 s (8-bit samples at 22050 Hz)... OK",
                        "Sound Blaster 16: 880 Hz for 1 s (16-bit samples at 22050 Hz)... OK"]
# 22050 samples in blocks of 4096 8-bit or 2048 16-bit samples
AUDIOTEST_SB16_INTERRUPTS = "  Interrupts so far: %d of 8-bit and %d of 16-bit transfers"


def check_audio(monitor, dump_path):
    """AUDIODEVS and AUDIOTEST on a machine without a Sound Blaster 16: the
    PC speaker is listed and tested, the Sound Blaster 16 is not found."""
    run_and_expect(monitor, dump_path, "audiodevs", AUDIODEVS_SPEAKER_LINES + [AUDIODEVS_NO_SB16])
    run_and_expect(monitor, dump_path, "AudioDevs /v",
                   AUDIODEVS_SPEAKER_LINES + [AUDIODEVS_SPEAKER_DETAIL, AUDIODEVS_NO_SB16])
    start = time.time()
    run_and_expect(monitor, dump_path, "audiotest", [AUDIOTEST_SPEAKER, AUDIOTEST_NO_SB16])
    # Eight notes of 150 ms
    assert time.time() - start >= 1.0, "AUDIOTEST took %.2f s" % (time.time() - start)
    run_and_expect(monitor, dump_path, "audiotest Speaker", [AUDIOTEST_SPEAKER])
    run_and_expect(monitor, dump_path, "audiotest sb16", [AUDIOTEST_NO_SB16])
    run_and_expect(monitor, dump_path, "audiotest SB", [AUDIOTEST_NO_SB16])
    for command, argument in (("audiodevs /x", "/x"), ("audiotest foo", "foo"), ("audiotest sb16 x", "x"),
                              ("audiotest speakers", "speakers")):
        name = command.split()[0].upper()
        run_and_expect(monitor, dump_path, command,
                       ["Unknown argument: " + argument, "Type HELP %s for its usage." % name])
    run_and_expect(monitor, dump_path, "help audiodevs",
                   ["AUDIODEVS: Lists the audio devices and their drivers.",
                    "Usage: AUDIODEVS [/V]",
                    "  /V: Also shows the DMA buffer, the interrupts and the mixer volumes."])
    run_and_expect(monitor, dump_path, "help audiotest",
                   ["AUDIOTEST: Plays a test sound on the audio devices.",
                    "Usage: AUDIOTEST [device]",
                    "  device: SPEAKER for the PC speaker, or SB or SB16 for the Sound Blaster.",
                    "  Without it, AUDIOTEST tests every audio device that was found."])


def wav_tones(path, gap=0.1):
    """Returns the tones in a WAV file, as a list of (frequency, seconds),
    from the changes of sign: a tone ends where no rise comes for gap
    seconds. None if the file is not a WAV file with sound."""
    import wave
    try:
        with wave.open(path, "rb") as sound:
            rate = sound.getframerate()
            width = sound.getsampwidth()
            channels = sound.getnchannels()
            frames = sound.readframes(sound.getnframes())
    except (OSError, EOFError, wave.Error):
        return None
    step = width * channels
    samples = [int.from_bytes(frames[i:i + width], "little", signed=(width > 1)) - (0 if width > 1 else 128)
               for i in range(0, len(frames) - step + 1, step)]
    rises = [i for i in range(1, len(samples)) if samples[i - 1] <= 0 < samples[i]]
    tones = []
    first = 0
    for i in range(1, len(rises) + 1):
        if i == len(rises) or rises[i] - rises[i - 1] > gap * rate:
            # A few rises are a click, not a tone
            if i - first >= 20:
                seconds = (rises[i - 1] - rises[first]) / rate
                tones.append(((i - 1 - first) / seconds, seconds))
            first = i
    return tones or None


# QEMU's sb16 device with the DSP version of an older card, and the IRQ
# and the 8-bit DMA channel of its jumpers, which E93 must find by a test:
# (name, version, IRQ, DMA, the name that E93 gives it, whether it has the
# mixer of the Sound Blaster Pro). The DSP 1.xx plays block by block, the
# later ones in the auto-initialize mode. The rate is that of the time
# constant of 22050 Hz.
SB_OLD_BOOTS = [
    ("sb1", 0x0105, 7, 1, "Sound Blaster 1.x", False),
    ("sb2", 0x0201, 3, 3, "Sound Blaster 2.0", False),
    ("sbpro", 0x0302, 10, 0, "Sound Blaster Pro 2", True),
]
SB_OLD_RATE = 22222


def run_old_sound_boot(iso_path, temp_dir, kind, version, irq, dma, name, pro_mixer):
    """Boots with QEMU's Sound Blaster set to an older DSP version and
    other jumpers: AUDIODEVS shows the IRQ and the DMA channel that E93
    found, and AUDIOTEST plays the 8-bit tone block by block or in the
    auto-initialize mode."""
    monitor_path = os.path.join(temp_dir, "monitor_%s.sock" % kind)
    dump_path = os.path.join(temp_dir, "screen_%s.bin" % kind)
    wav_path = os.path.join(temp_dir, "%s.wav" % kind)
    qemu = start_qemu(iso_path, monitor_path,
                      ["-audiodev", "wav,id=snd,path=%s" % wav_path,
                       "-device", "sb16,audiodev=snd,version=%d,irq=%d,dma=%d" % (version, irq, dma)])
    monitor = None
    dsp = "%d.%02d" % (version >> 8, version & 0xFF)
    try:
        monitor = Monitor(monitor_path)
        print("Checking AUDIODEVS and AUDIOTEST with a %s (DSP %s, IRQ %d, DMA %d)..." % (name, dsp, irq, dma))
        wait_for_text(monitor, dump_path, "E93 (80x25 Text)", BOOT_TIMEOUT)
        monitor.command("sendkey ret")
        check_startup_screen(wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT))
        lines = ["%s (driver: sb16)" % name,
                 "  Port 220h, IRQ %d%s, DMA %d, DSP %s" % (irq, " (9)" if irq == 2 else "", dma, dsp),
                 "  8-bit samples only; the IRQ and the DMA channel were found by a test"]
        run_and_expect(monitor, dump_path, "audiodevs", AUDIODEVS_SPEAKER_LINES + lines)
        start = time.time()
        run_and_expect(monitor, dump_path, "audiotest sb",
                       ["%s: 440 Hz for 1 s (8-bit samples at %d Hz)... OK" % (name, SB_OLD_RATE)])
        elapsed = time.time() - start
        assert elapsed >= 1.0, "AUDIOTEST SB took %.2f s" % elapsed
        rows = command_rows(monitor, dump_path, "audiodevs /v")
        text = "\n".join(rows)
        assert rows[3:6] == lines, text
        assert re.fullmatch(r"  DMA buffer: 8192 bytes at 0x00[0-9A-F]{6}, in two blocks", rows[6]), text
        # 22222 samples in blocks of 4096
        assert rows[7] == AUDIOTEST_SB16_INTERRUPTS % (6, 0), text
        if pro_mixer:
            assert rows[8] == "  Mixer volumes (left/right):", text
            assert re.fullmatch(r"    Master \d+%/\d+%, voice \d+%/\d+%, FM \d+%/\d+%", rows[9]), text
            assert re.fullmatch(r"    CD \d+%/\d+%, line \d+%/\d+%, microphone \d+%", rows[10]), text
            assert len(rows) == 11, text
        else:
            assert len(rows) == 8, text
        rows = command_rows(monitor, dump_path, "isadevs")
        assert any(row.startswith("220-22F") and name in row for row in rows), "\n".join(rows)
        print("  AUDIOTEST SB took %.1f s" % elapsed)
    finally:
        stop_qemu(qemu, monitor)
    tones = wav_tones(wav_path)
    if tones is None:
        print("  QEMU wrote no Sound Blaster sound to the WAV file; the tone is not checked")
        return
    assert len(tones) == 1, tones
    frequency, seconds = tones[0]
    assert abs(frequency - 440) <= 440 * 0.02 and 0.9 <= seconds <= 1.1, tones
    print("  %.1f Hz for %.2f s" % tones[0])


def run_sound_boot(iso_path, temp_dir):
    """Boots with QEMU's Sound Blaster 16, whose sound goes to a WAV file:
    AUDIODEVS lists it, and AUDIOTEST plays its tones, which are checked
    in the file."""
    if "sb16" not in qemu_devices():
        print("  QEMU has no sb16 device; AUDIODEVS and AUDIOTEST are not checked with it")
        return
    monitor_path = os.path.join(temp_dir, "monitor_sb16.sock")
    dump_path = os.path.join(temp_dir, "screen_sb16.bin")
    wav_path = os.path.join(temp_dir, "sb16.wav")
    qemu = start_qemu(iso_path, monitor_path, ["-audiodev", "wav,id=snd,path=%s" % wav_path,
                                               "-device", "sb16,audiodev=snd"])
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Checking AUDIODEVS and AUDIOTEST with a Sound Blaster 16...")
        wait_for_text(monitor, dump_path, "E93 (80x25 Text)", BOOT_TIMEOUT)
        monitor.command("sendkey ret")
        check_startup_screen(wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT))
        run_and_expect(monitor, dump_path, "audiodevs", AUDIODEVS_SPEAKER_LINES + AUDIODEVS_SB16_LINES)
        rows = command_rows(monitor, dump_path, "audiodevs /v")
        text = "\n".join(rows)
        assert rows[:4] == AUDIODEVS_SPEAKER_LINES + [AUDIODEVS_SPEAKER_DETAIL] + AUDIODEVS_SB16_LINES[:1], text
        assert rows[4] == AUDIODEVS_SB16_LINES[1], text
        assert re.fullmatch(r"  DMA buffer: 8192 bytes at 0x00[0-9A-F]{6}, in two blocks", rows[5]), text
        assert rows[6] == AUDIOTEST_SB16_INTERRUPTS % (0, 0), text
        assert rows[7] == "  Mixer volumes (left/right):", text
        assert re.fullmatch(r"    Master \d+%/\d+%, voice \d+%/\d+%, MIDI \d+%/\d+%", rows[8]), text
        assert re.fullmatch(r"    CD \d+%/\d+%, line \d+%/\d+%, microphone \d+%, PC speaker \d+%", rows[9]), text
        assert re.fullmatch(r"    Output gain [1248]x/[1248]x, treble \d+%/\d+%, bass \d+%/\d+%", rows[10]), text
        assert len(rows) == 11, text
        start = time.time()
        run_and_expect(monitor, dump_path, "audiotest sb16", AUDIOTEST_SB16_LINES)
        elapsed = time.time() - start
        assert elapsed >= 2.0, "AUDIOTEST SB16 took %.2f s" % elapsed
        # Each block ended with an interrupt
        rows = command_rows(monitor, dump_path, "audiodevs /v")
        assert rows[6] == AUDIOTEST_SB16_INTERRUPTS % (6, 11), "\n".join(rows)
        print("  AUDIOTEST SB16 took %.1f s" % elapsed)
    finally:
        stop_qemu(qemu, monitor)
    tones = wav_tones(wav_path)
    if tones is None:
        # As with the PC speaker, some versions of QEMU may write no sound
        # to the file; the interrupts show that the blocks were played
        print("  QEMU wrote no Sound Blaster 16 sound to the WAV file; the tones are not checked")
        return
    assert len(tones) == 2, tones
    for (frequency, seconds), expected in zip(tones, (440, 880)):
        assert abs(frequency - expected) <= expected * 0.02 and 0.9 <= seconds <= 1.1, tones
    print("  " + ", ".join("%.1f Hz for %.2f s" % tone for tone in tones))


def wav_frequency(path):
    """Returns the frequency of the sound in a WAV file of QEMU's PC speaker
    and how many seconds it is heard, from the changes of sign; None if the
    file is not a WAV file with sound."""
    import wave
    try:
        with wave.open(path, "rb") as sound:
            rate = sound.getframerate()
            width = sound.getsampwidth()
            channels = sound.getnchannels()
            frames = sound.readframes(sound.getnframes())
    except (OSError, EOFError, wave.Error):
        return None
    step = width * channels
    samples = [int.from_bytes(frames[i:i + width], "little", signed=(width > 1)) - (0 if width > 1 else 128)
               for i in range(0, len(frames) - step + 1, step)]
    rises = [i for i in range(1, len(samples)) if samples[i - 1] <= 0 < samples[i]]
    if len(rises) < 2:
        return None
    # The beep is where the rises are close to each other
    period = sorted(rises[i] - rises[i - 1] for i in range(1, len(rises)))[len(rises) // 2]
    heard = [rises[i] for i in range(1, len(rises)) if rises[i] - rises[i - 1] <= 2 * period]
    return rate / period, (heard[-1] - heard[0]) / rate


def check_hybrid_mbr(iso_path):
    """The first sector of the ISO image is GRUB 2's boot_hybrid.img with
    an active partition, as a USB stick needs it (and Rufus finds in DD
    mode)."""
    with open(iso_path, "rb") as image:
        sector = image.read(512)
        size = os.fstat(image.fileno()).st_size
    assert sector[510:512] == b"\x55\xaa", "The ISO image has no MBR signature"
    entries = [sector[446 + 16 * i:462 + 16 * i] for i in range(4)]
    assert entries[0][0] == 0x80 and entries[0][4] != 0, entries[0].hex()
    first = int.from_bytes(entries[0][8:12], "little")
    count = int.from_bytes(entries[0][12:16], "little")
    assert first >= 1 and (first + count) * 512 <= size, (first, count, size)
    assert not any(entry[4] for entry in entries[1:]), sector[446:510].hex()


def run_hybrid_boot(iso_path, temp_dir, kind):
    """Boots the ISO image written to a disk as it is: an IDE hard disk or
    a USB stick, without a CD in the CD-ROM drive. The PC speaker goes to
    a WAV file, to check the frequency and the duration of BEEP."""
    monitor_path = os.path.join(temp_dir, "monitor_%s.sock" % kind)
    dump_path = os.path.join(temp_dir, "screen_%s.bin" % kind)
    wav_path = os.path.join(temp_dir, "speaker_%s.wav" % kind)
    # QEMU's messages go to a file: a pipe that is not read could fill up
    # and stop QEMU
    log_path = os.path.join(temp_dir, "qemu_%s.log" % kind)
    if kind == "usb":
        drive = ["-drive", "if=none,id=stick,format=raw,snapshot=on,file=%s" % iso_path, "-usb",
                 "-device", "usb-storage,drive=stick,bootindex=0"]
    else:
        drive = ["-drive", "if=ide,index=0,format=raw,snapshot=on,file=%s" % iso_path, "-boot", "c"]
    with open(log_path, "wb") as log:
        qemu = subprocess.Popen(
            ["qemu-system-i386", "-display", "none", "-no-reboot", "-monitor", "unix:%s,server,nowait" % monitor_path,
             "-audiodev", "wav,id=speaker,path=%s" % wav_path, "-machine", "pcspk-audiodev=speaker"] + drive,
            stdout=subprocess.DEVNULL, stderr=log)
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Booting the ISO image as a %s..." % ("USB stick" if kind == "usb" else "hard disk"))
        wait_for_text(monitor, dump_path, "E93 (80x25 Text)", BOOT_TIMEOUT)
        monitor.command("sendkey ret")
        screen = wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
        assert SHELL_STARTUP_LINE in screen.split("\n"), screen
        run_and_expect(monitor, dump_path, "ver", ["E93 version " + read_version(), "Git hash: " + read_git_hash()])
        rows = command_rows(monitor, dump_path, "drives")
        if kind == "hd":
            # The ISO 9660 volume of the disk is not read; its partition is listed
            assert any(re.fullmatch(r"- +- +[0-9.]+ MB +- +- +IDE 0, MBR 1", row) for row in rows), "\n".join(rows)
            assert "  No file system that E93 knows (type CDh)" in rows, "\n".join(rows)
        if kind == "usb":
            type_text(monitor, "cls\n")
            type_text(monitor, "beep 440 500\n")
            wait_for_text(monitor, dump_path, ">beep 440 500\n>", COMMAND_TIMEOUT)
    finally:
        stop_qemu(qemu, monitor)
    if kind == "usb":
        measured = wav_frequency(wav_path)
        if measured is None:
            # Some versions of QEMU write no sound of the PC speaker to the
            # file; the length of BEEP is checked by the first boot
            with open(log_path, "rb") as log:
                messages = log.read().decode("utf-8", "replace").strip()
            print("  QEMU wrote no PC speaker sound to the WAV file; the BEEP frequency is not checked")
            if messages:
                print("  QEMU said: " + messages[-500:].replace("\n", "\n    "))
            return
        frequency, seconds = measured
        assert 430 <= frequency <= 450 and 0.4 <= seconds <= 0.6, "BEEP 440 500: %.1f Hz for %.2f s" % (
            frequency, seconds)
        print("  BEEP 440 500: %.1f Hz for %.2f s" % (frequency, seconds))


def run_udf_boot(iso_path, temp_dir):
    """Boots with a UDF 2.00 disc written with a VAT, as a CD-R is, in a
    second CD-ROM drive that comes first: it is the drive that E93 mounts.
    Finding its VAT needs READ CAPACITY."""
    monitor_path = os.path.join(temp_dir, "monitor_udf.sock")
    dump_path = os.path.join(temp_dir, "screen_udf.bin")
    disc = os.path.join(temp_dir, "disc.udf")
    long_name = "A long UDF directory name " + "z" * 100
    udf_image.make(disc, 0x0200, {
        long_name: {"inside.txt": b"Inside a long name\n"},
        "hello.txt": b"Hello from a UDF disc\n",
        "link": udf_image.Link("hello.txt"),
    }, kind="virtual", label="UDFDISC")

    qemu = subprocess.Popen(
        ["qemu-system-i386",
         "-drive", "if=none,id=e93,media=cdrom,readonly=on,format=raw,file=" + iso_path,
         "-device", "ide-cd,drive=e93,bus=ide.1,unit=0,bootindex=0",
         "-drive", "if=ide,index=0,media=cdrom,format=raw,file=" + disc,
         "-display", "none", "-no-reboot", "-monitor", "unix:%s,server,nowait" % monitor_path],
        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    monitor = None
    try:
        monitor = Monitor(monitor_path)

        print("Checking a UDF disc in a second CD-ROM drive...")
        wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
        rows = command_rows(monitor, dump_path, "drives")
        assert re.fullmatch(r"D: +UDF +.+ +UDFDISC +IDE 0, CD-ROM", drives_row(rows, "D:")), "\n".join(rows)

        type_text(monitor, "cls\n")
        type_text(monitor, "dir\n")
        screen = wait_for_text(monitor, dump_path, "3 entries", COMMAND_TIMEOUT)
        assert "<DIR>       " in screen and "<LINK>      link" in screen, screen
        type_text(monitor, "cls\n")
        type_text(monitor, "type link\n")
        wait_for_text(monitor, dump_path, "Hello from a UDF disc\n>", COMMAND_TIMEOUT)

        # A name longer than a row of the screen
        type_text(monitor, "cls\n")
        type_text(monitor, "cd " + long_name + "\n")
        type_text(monitor, "type inside.txt\n")
        wait_for_text(monitor, dump_path, "Inside a long name\n", COMMAND_TIMEOUT)
        type_text(monitor, "cls\n")
        type_text(monitor, "pwd\n")
        path = "D:\\" + long_name
        wait_for_text(monitor, dump_path, "\n" + path[:80].rstrip() + "\n" + path[80:] + "\n", COMMAND_TIMEOUT)
        type_text(monitor, "cls\n")
        type_text(monitor, "md new\n")
        wait_for_text(monitor, dump_path, "The drive is read-only (CD-ROM): new", COMMAND_TIMEOUT)
    finally:
        stop_qemu(qemu, monitor)


def run_img_boot(img_path, iso_path, temp_dir, kind):
    """Boots E93.img with GRUB 2: as the IDE hard disk ("hd"), as the hard
    disk with the CD in the CD-ROM drive ("cd", booted from the CD) or as a USB stick ("usb"), which E93 cannot read."""
    monitor_path = os.path.join(temp_dir, "monitor_img_%s.sock" % kind)
    dump_path = os.path.join(temp_dir, "screen_img_%s.bin" % kind)
    # The image is not changed: QEMU writes to a temporary copy
    disk = "format=raw,snapshot=on,file=%s" % img_path
    if kind == "usb":
        drive = ["-drive", "if=none,id=stick," + disk, "-usb", "-device", "usb-storage,drive=stick,bootindex=0"]
    elif kind == "cd":
        drive = ["-drive", "if=ide,index=0," + disk, "-cdrom", iso_path, "-boot", "order=dc"]
    else:
        drive = ["-drive", "if=ide,index=0," + disk, "-boot", "c"]
    qemu = subprocess.Popen(
        ["qemu-system-i386", "-display", "none", "-no-reboot", "-monitor", "unix:%s,server,nowait" % monitor_path]
        + drive, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    monitor = None
    try:
        monitor = Monitor(monitor_path)
        print("Booting E93.img %s..." % {"hd": "as a hard disk", "cd": "as a hard disk with the CD",
                                          "usb": "as a USB stick"}[kind])
        # The menu of GRUB 2 (grub.cfg), from the disk or from the CD
        wait_for_text(monitor, dump_path, "E93 (80x25 Text)", BOOT_TIMEOUT)
        monitor.command("sendkey ret")
        screen = wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
        assert SHELL_STARTUP_LINE in screen.split("\n"), screen
        # The CD-ROM drive of QEMU is empty without the CD: E93 does not warn
        # about it
        check_startup_screen(screen)
        if kind == "usb":
            # E93 has no USB driver: no drives other than the floppy drive
            rows = command_rows(monitor, dump_path, "drives")
            assert not any(re.match(r"[C-Z]: ", row) for row in rows), "\n".join(rows)
            return
        rows = command_rows(monitor, dump_path, "drives")
        assert re.fullmatch(r"C: +FAT32 +.+ +E93 +IDE 0, MBR 1", drives_row(rows, "C:")), "\n".join(rows)
        if kind == "cd":
            # The CD-ROM is D: after the hard disk, and the current drive
            assert re.fullmatch(r"D: +ISO 9660 +.+ +ISOIMAGE +IDE 2, CD-ROM", drives_row(rows, "D:")), \
                "\n".join(rows)
            assert rows[-1] == "Current drive: D:", "\n".join(rows)
            run_and_expect(monitor, dump_path, "c:", [])
        else:
            assert rows[-1] == "Current drive: C:", "\n".join(rows)
        run_and_expect(monitor, dump_path, "pwd", ["C:\\"])
        type_text(monitor, "cls\n")
        type_text(monitor, "dir \\boot\\grub\n")
        screen = wait_for_text(monitor, dump_path, "1 entries", COMMAND_TIMEOUT)
        assert "grub.cfg" in screen, screen
        type_text(monitor, "cls\n")
        type_text(monitor, "dir \\docs\n")
        screen = wait_for_text(monitor, dump_path, "4 entries", COMMAND_TIMEOUT)
        for name in ("license.txt", "gplv3.txt", "bsd3.txt", "cc0.txt"):
            assert name in screen, screen
        run_and_expect(monitor, dump_path, "run c:\\apps\\e93hello.elf", ["Hello, World!"])
        if kind == "hd":
            # Without a CD, PCIDEVS reads the names from C:\etc\pci.ids
            type_text(monitor, "cls\n")
            type_text(monitor, "pcidevs\n")
            screen = wait_for_text(monitor, dump_path, "PCI Devices Count: 6\n>", COMMAND_TIMEOUT)
            assert "0x8086:0x1237 Intel Corporation 440FX - 82441FX PMC [Natoma]" in screen, screen
    finally:
        stop_qemu(qemu, monitor)


def check_img_layout(img_path):
    """E93.img is a 1 GB disk with GRUB 2's boot code, one active FAT32
    (LBA) partition from 1 MB to its end and GRUB 2's core.img in the
    sectors before it."""
    with open(img_path, "rb") as image:
        sector = image.read(512)
        core = image.read(512)
    assert sector[510:512] == b"\x55\xaa", sector[510:512].hex()
    entries = [sector[446 + 16 * i:462 + 16 * i] for i in range(4)]
    first = int.from_bytes(entries[0][8:12], "little")
    count = int.from_bytes(entries[0][12:16], "little")
    assert entries[0][0] == 0x80 and entries[0][4] == 0x0C and first == 2048, entries[0].hex()
    assert (first + count) * 512 == os.path.getsize(img_path) == 1024 * 1024 * 1024, (first, count)
    assert not any(any(entry) for entry in entries[1:]), sector[446:510].hex()
    # The block list of core.img: the rest of it starts at sector 2
    assert int.from_bytes(core[500:508], "little") == 2, core[500:512].hex()


def run(iso_path, img_path=None):
    with tempfile.TemporaryDirectory() as temp_dir:
        monitor_path = os.path.join(temp_dir, "monitor.sock")
        dump_path = os.path.join(temp_dir, "screen.bin")
        picture_path = os.path.join(temp_dir, "screen.ppm")

        qemu = start_qemu(iso_path, monitor_path)

        monitor = None
        try:
            monitor = Monitor(monitor_path)

            print("Waiting for the shell...")
            screen = wait_for_text(monitor, dump_path, "Type HELP for help.", BOOT_TIMEOUT)
            assert "Found a VGA compatible video card." in screen, screen
            assert "Detecting the CPU..." in screen, screen
            # QEMU's default machine has an empty 2.88 MB floppy drive
            assert FLOPPY_STARTUP_LINE in screen.split("\n"), screen
            check_startup_screen(screen)
            # Without hard disks, the CD-ROM drive (IDE device 2) is D:
            rows = command_rows(monitor, dump_path, "drives")
            assert re.fullmatch(r"D: +ISO 9660 +.+ +ISOIMAGE +IDE 2, CD-ROM", drives_row(rows, "D:")), "\n".join(rows)

            print("Checking the HELP command (typed in lowercase)...")
            monitor.command("sendkey ctrl-l")  # Not a printable key, must be ignored
            type_text(monitor, "cls\n")
            type_text(monitor, "help\n")
            rows = read_paged_output(monitor, dump_path, HELP_LINES[-1])
            for line in HELP_LINES:
                assert line in rows, "%r is not in the HELP output:\n%s" % (line, "\n".join(rows))
            # The list has only the descriptions; HELP <command> shows the usage
            assert not any("[" in row or "<" in row for row in rows), "\n".join(rows)

            print("Checking HELP with a command name...")
            type_text(monitor, "cls\n")
            type_text(monitor, "help Cd\n")
            wait_for_text(monitor, dump_path,
                          ">help Cd\n"
                          "CD: Changes the current directory.\n"
                          "Usage: CD [path]\n"
                          "  path: The directory to go to. Without it, CD prints the current directory.\n"
                          "  Each drive has its own: CD C:\\DOCS changes C:'s, CD C: prints it.\n"
                          ">", COMMAND_TIMEOUT)
            # Spaces after the name do not matter
            type_text(monitor, "cls\n")
            type_text(monitor, "HELP vidmode \n")
            wait_for_text(monitor, dump_path,
                          "VIDMODE: Lists or sets the video modes.\n"
                          "Usage: VIDMODE [number | device]\n"
                          "  number: The video mode to set. Without arguments, VIDMODE lists all modes.\n"
                          "  device: The modes of one device: VGA, SVGA, 8514, XGA, EGA, CGA, MDA or PGC.\n"
                          ">", COMMAND_TIMEOUT)
            # A command without arguments has only the usage line
            type_text(monitor, "cls\n")
            type_text(monitor, "help cls\n")
            wait_for_text(monitor, dump_path, ">help cls\nCLS: Clears the screen.\nUsage: CLS\n>", COMMAND_TIMEOUT)

            print("Checking the BEEP command...")
            check_beep(monitor, dump_path)
            print("Checking the AUDIODEVS and AUDIOTEST commands...")
            check_audio(monitor, dump_path)
            type_text(monitor, "cls\n")
            type_text(monitor, "help foo\n")
            wait_for_text(monitor, dump_path,
                          ">help foo\nUnknown command: FOO\nType HELP to list the commands.\n>", COMMAND_TIMEOUT)

            print("Checking the VER command...")
            check_version(monitor, dump_path)

            print("Checking the SHOWCPU command...")
            speed = check_showcpu(monitor, dump_path, SHOWCPU_DEFAULT)
            print("  %s MHz" % speed)
            type_text(monitor, "cls\n")
            type_text(monitor, "help showcpu\n")
            wait_for_text(monitor, dump_path,
                          ">help showcpu\n"
                          "SHOWCPU: Shows the brand, model, speed and FPU of the CPU.\n"
                          "Usage: SHOWCPU [/V]\n"
                          "  /V: Also shows the CPUID details, the features, the caches and CR0.\n"
                          ">", COMMAND_TIMEOUT)

            print("Checking the MEM and MEMMAP commands...")
            total, used = check_memory(monitor, dump_path, MEMORY_DEFAULT_MB)
            print("  %d KB total, %d KB used" % (total, used))
            type_text(monitor, "cls\n")
            type_text(monitor, "help memmap\n")
            wait_for_text(monitor, dump_path,
                          ">help memmap\n"
                          "MEMMAP: Shows the BIOS memory map and where E93 is in it.\n"
                          "Usage: MEMMAP\n"
                          ">", COMMAND_TIMEOUT)
            type_text(monitor, "cls\n")
            type_text(monitor, "help mem\n")
            wait_for_text(monitor, dump_path,
                          ">help mem\n"
                          "MEM: Shows the total, used and free memory.\n"
                          "Usage: MEM [/V]\n"
                          "  /V: Shows the BIOS memory map and where E93 is in it, as MEMMAP does.\n"
                          ">", COMMAND_TIMEOUT)

            print("Checking the PCIDEVS command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "PCIDEVS\n")
            screen = wait_for_text(monitor, dump_path, "PCI Devices Count: 6\n>", COMMAND_TIMEOUT)
            assert "0x8086:0x1237" in screen, screen
            # The names come from pci.ids on the CD
            assert "0x8086:0x1237 Intel Corporation 440FX - 82441FX PMC [Natoma]" in screen, screen
            assert "0x8086:0x7113 Intel Corporation 82371AB/EB/MB PIIX4 ACPI" in screen, screen
            print("Checking PCIDEVS /V...")
            count = check_pcidevs_verbose(monitor, dump_path, PCIDEVS_DEFAULT_LINES)
            print("  %d devices" % count)
            for argument in ("/x", "v"):
                type_text(monitor, "cls\n")
                type_text(monitor, "pcidevs /v " + argument + "\n")
                wait_for_text(monitor, dump_path,
                              ">pcidevs /v %s\nUnknown argument: %s\nType HELP PCIDEVS for its usage.\n>"
                              % (argument, argument), COMMAND_TIMEOUT)
            type_text(monitor, "cls\n")
            type_text(monitor, "help pcidevs\n")
            wait_for_text(monitor, dump_path,
                          ">help pcidevs\n"
                          "PCIDEVS: Lists PCI devices.\n"
                          "Usage: PCIDEVS [/V]\n"
                          "  /V: Also shows the class, registers, IRQ, BARs, windows and capabilities.\n"
                          ">", COMMAND_TIMEOUT)

            print("Checking the IDEDEVS command...")
            check_idedevs(monitor, dump_path, [IDEDEVS_CDROM])
            type_text(monitor, "cls\n")
            type_text(monitor, "help idedevs\n")
            wait_for_text(monitor, dump_path,
                          ">help idedevs\n"
                          "IDEDEVS: Lists IDE devices.\n"
                          "Usage: IDEDEVS [/V]\n"
                          "  /V: Also shows the channel, the controller and the IDENTIFY data.\n"
                          ">", COMMAND_TIMEOUT)

            print("Checking the ISADEVS command...")
            # The cards of the isapc boot are not there
            absent_names = ISADEVS_ABSENT_NAMES + ["Sound Blaster", "FM synthesizer", "Ethernet"]
            table = check_isadevs(monitor, dump_path, "ISA bus: Yes, PCI-to-ISA bridge at 00:01.0 (8086:7000)", {},
                                  absent_names)
            print("  %d devices" % len(table))

            print("Checking the empty floppy drive...")
            elapsed = check_empty_floppy_drive(monitor, dump_path)
            print("  DIR A: says that there is no disk in %.2f s" % elapsed)

            print("Checking the DIR command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "dir /boot\n")
            screen = wait_for_text(monitor, dump_path, "4 entries", COMMAND_TIMEOUT)
            assert "<DIR>       grub" in screen, screen
            assert "test.txt" in screen, screen
            assert "unicode.txt" in screen, screen
            type_text(monitor, "cls\n")
            type_text(monitor, "dir /etc\n")
            screen = wait_for_text(monitor, dump_path, "1 entries", COMMAND_TIMEOUT)
            assert "pci.ids" in screen, screen
            # The license files are in /docs
            type_text(monitor, "cls\n")
            type_text(monitor, "dir /docs\n")
            screen = wait_for_text(monitor, dump_path, "4 entries", COMMAND_TIMEOUT)
            assert "license.txt" in screen, screen
            assert "gplv3.txt" in screen, screen
            assert "bsd3.txt" in screen, screen
            assert "cc0.txt" in screen, screen

            print("Checking the TYPE command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "type /BOOT/TEST.TXT\n")
            wait_for_text(monitor, dump_path, "Hello from the E93 CD-ROM!", COMMAND_TIMEOUT)
            type_text(monitor, "type /boot/missing.txt\n")
            wait_for_text(monitor, dump_path, "File not found: /boot/missing.txt", COMMAND_TIMEOUT)

            print("Checking the pager with TYPE of a long file...")
            check_pager(monitor, dump_path)

            print("Checking UTF-8 text and the text mode font...")
            type_text(monitor, "cls\n")
            type_text(monitor, "type /boot/unicode.txt\n")
            wait_for_text(monitor, dump_path, ">type /boot/unicode.txt\n" + UNICODE_TEXT_CP437 + "\n", COMMAND_TIMEOUT)
            # 80x25 text has 9x16 characters; the 9th pixel column is blank
            check_glyphs(monitor, picture_path, (720, 400), (9, 16), 1, UNICODE_TEXT_CP437,
                         read_hex_font("moderndos-8x16.hex"))

            print("Checking the CD and PWD commands...")
            type_text(monitor, "cls\n")
            type_text(monitor, "pwd\n")
            wait_for_text(monitor, dump_path, ">pwd\nD:\\\n", COMMAND_TIMEOUT)
            # Names are matched without regard to case, PWD shows them as on the CD
            type_text(monitor, "cd BOOT\n")
            type_text(monitor, "pwd\n")
            wait_for_text(monitor, dump_path, ">pwd\nD:\\boot\n", COMMAND_TIMEOUT)
            # DIR and TYPE use the current directory for relative paths
            type_text(monitor, "cls\n")
            type_text(monitor, "dir\n")
            screen = wait_for_text(monitor, dump_path, "4 entries", COMMAND_TIMEOUT)
            assert "<DIR>       grub" in screen, screen
            type_text(monitor, "type test.txt\n")
            wait_for_text(monitor, dump_path, "Hello from the E93 CD-ROM!", COMMAND_TIMEOUT)
            type_text(monitor, "cls\n")
            type_text(monitor, "cd grub\n")
            type_text(monitor, "cd\n")
            wait_for_text(monitor, dump_path, ">cd\nD:\\boot\\grub\n", COMMAND_TIMEOUT)
            type_text(monitor, "cd ../../docs\n")
            type_text(monitor, "pwd\n")
            wait_for_text(monitor, dump_path, ">pwd\nD:\\docs\n", COMMAND_TIMEOUT)
            type_text(monitor, "cls\n")
            type_text(monitor, "cd missing\n")
            wait_for_text(monitor, dump_path, "File not found: missing", COMMAND_TIMEOUT)
            type_text(monitor, "cd /boot/test.txt\n")
            wait_for_text(monitor, dump_path, "Not a directory: /boot/test.txt", COMMAND_TIMEOUT)
            # A failed CD keeps the current directory
            type_text(monitor, "pwd\n")
            wait_for_text(monitor, dump_path, ">pwd\nD:\\docs\n", COMMAND_TIMEOUT)
            type_text(monitor, "cd /\n")
            type_text(monitor, "pwd\n")
            wait_for_text(monitor, dump_path, ">cd /\n>pwd\nD:\\\n", COMMAND_TIMEOUT)

            print("Checking the command history...")
            type_text(monitor, "cls\n")
            type_text(monitor, "pwd\n")
            type_text(monitor, "cls\n")
            # Up shows the older lines; Down goes back to the typed line
            type_text(monitor, "dir")
            monitor.command("sendkey up")
            monitor.command("sendkey up")
            wait_for_text(monitor, dump_path, ">pwd\n", COMMAND_TIMEOUT)
            monitor.command("sendkey down")
            wait_for_text(monitor, dump_path, ">cls\n", COMMAND_TIMEOUT)
            monitor.command("sendkey down")
            wait_for_text(monitor, dump_path, ">dir\n", COMMAND_TIMEOUT)
            for _ in range(3):
                monitor.command("sendkey backspace")
            # A line longer than a row is erased whole when it is replaced
            type_text(monitor, "x" * 100)
            wait_for_text(monitor, dump_path, "x" * 21 + "\n", COMMAND_TIMEOUT)
            monitor.command("sendkey up")
            monitor.command("sendkey up")
            monitor.command("sendkey ret")
            screen = wait_for_text(monitor, dump_path, ">pwd\nD:\\\n", COMMAND_TIMEOUT)
            assert "x" not in screen, screen

            print("Checking the Left and Right arrow keys...")
            check_line_editing(monitor, dump_path)
            print("Checking the Delete and Insert keys...")
            check_delete_and_insert(monitor, dump_path)
            print("Checking the keypad and Num Lock...")
            check_keypad(monitor, dump_path)

            print("Checking an unknown command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "Foo\n")
            wait_for_text(monitor, dump_path, "Unrecognized command: FOO", COMMAND_TIMEOUT)

            print("Checking the PAGE command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "page\n")
            wait_for_text(monitor, dump_path, "Memory has been allocated.", COMMAND_TIMEOUT)

            print("Checking the VIDMODE command and the VGA modes...")
            modes = check_video_modes(monitor, dump_path, picture_path)
            print("Checking Super VGA modes (VBE)...")
            check_svga_modes(monitor, dump_path, picture_path, modes, read_hex_font("unscii-16.hex"))
            print("  %d Super VGA modes" % len([number for number in modes if number >= VGA_MODE_COUNT]))

            stop_qemu(qemu, monitor)
            monitor = None
            qemu = None

            run_graphics_boot(iso_path, temp_dir)

            run_svga_boot(iso_path, temp_dir, find_video_mode(modes, "640x480, 256 colors"),
                          read_hex_font("unscii-16.hex"))
            run_cirrus_boot(iso_path, temp_dir, read_hex_font("unscii-16.hex"))
            run_mono_boot(iso_path, temp_dir)

            for expected in SHOWCPU_OLDER_MODELS:
                run_cpu_boot(iso_path, temp_dir, expected)

            for megabytes in (MEMORY_SMALL_MB, MEMORY_LARGE_MB):
                run_memory_boot(iso_path, temp_dir, megabytes)

            run_isa_boot(iso_path, temp_dir)

            run_sound_boot(iso_path, temp_dir)
            if "sb16" in qemu_devices():
                for boot in SB_OLD_BOOTS:
                    run_old_sound_boot(iso_path, temp_dir, *boot)

            run_user_mode_boot(iso_path, temp_dir)

            run_power_boot(iso_path, temp_dir)

            run_disk_boot(iso_path, temp_dir)

            run_floppy_boot(iso_path, temp_dir)

            run_udf_boot(iso_path, temp_dir)

            check_hybrid_mbr(iso_path)
            for kind in ("hd", "usb"):
                run_hybrid_boot(iso_path, temp_dir, kind)

            if img_path is not None:
                check_img_layout(img_path)
                for kind in ("hd", "cd", "usb"):
                    run_img_boot(img_path, iso_path, temp_dir, kind)
            else:
                print("No E93.img given; the hard disk image is not tested")

            print("Boot test passed.")
            return 0
        except (AssertionError, RuntimeError, socket.timeout) as error:
            print("Boot test failed: %s" % error)
            return 1
        finally:
            if qemu is not None:
                stop_qemu(qemu, monitor)


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        print("Usage: %s path/to/E93.iso [path/to/E93.img]" % sys.argv[0])
        sys.exit(2)
    sys.exit(run(*sys.argv[1:]))
