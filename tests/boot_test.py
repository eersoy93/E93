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
# Usage: boot_test.py path/to/E93.iso

import os
import socket
import subprocess
import sys
import tempfile
import time

VGA_TEXT_ADDRESS = 0xB8000

FONTS_DIRECTORY = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "data", "fonts")

# The UTF-8 text of /boot/unicode.txt, and how text modes show it with
# code page 437: characters that it does not have become '?'
UNICODE_TEXT = "Unicode: \u00e7\u011f\u0131\u00f6\u015f\u00fc \u00c7\u011e\u0130\u00d6\u015e\u00dc \u20ac"
UNICODE_TEXT_CP437 = "Unicode: \u00e7??\u00f6?\u00fc \u00c7??\u00d6?\u00dc ?"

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


def read_screen(monitor, dump_path, cols=80, rows=25):
    # The path is quoted: the monitor would read '/' as a division otherwise
    response = monitor.command('pmemsave 0x%x %d "%s"' % (VGA_TEXT_ADDRESS, cols * rows * 2, dump_path))
    if not os.path.exists(dump_path):
        raise RuntimeError("pmemsave failed: %s" % response.decode("ascii", "replace"))
    with open(dump_path, "rb") as dump:
        data = dump.read()
    characters = data[0::2]
    lines = [characters[i:i + cols].decode("cp437").rstrip() for i in range(0, len(characters), cols)]
    return "\n".join(lines)


def wait_for_text(monitor, dump_path, text, timeout, cols=80, rows=25):
    deadline = time.time() + timeout
    screen = ""
    while time.time() < deadline:
        screen = read_screen(monitor, dump_path, cols, rows)
        if text in screen:
            return screen
        time.sleep(0.5)
    raise AssertionError("Text not found on screen: %r\n--- Screen ---\n%s" % (text, screen))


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


def type_text(monitor, text):
    keys = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot"}
    for character in text:
        key = keys.get(character, character)
        if character.isupper():
            key = "shift-" + character.lower()
        monitor.command("sendkey " + key)
        time.sleep(0.05)


def start_qemu(iso_path, monitor_path):
    return subprocess.Popen(
        ["qemu-system-i386", "-cdrom", iso_path, "-boot", "d",
         "-display", "none", "-no-reboot",
         "-monitor", "unix:%s,server,nowait" % monitor_path],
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


def check_vga_modes(monitor, dump_path, picture_path):
    type_text(monitor, "cls\n")
    type_text(monitor, "vgamode\n")
    screen = wait_for_text(monitor, dump_path, "VGA 8: 320x200x8 (Mode Y)", COMMAND_TIMEOUT)
    assert "VGA 0: 40x25 text (mode 01h)" in screen, screen
    assert "VGA 1: 80x25 text (mode 03h) [current]" in screen, screen
    assert "VGA 5: 640x480x4 (mode 12h)" in screen, screen
    assert "VGA 6: 320x200x8 (mode 13h)" in screen, screen
    assert "VGA 7: 320x240x8 (Mode X)" in screen, screen
    type_text(monitor, "vgamode 9\n")
    wait_for_text(monitor, dump_path, "Unknown VGA mode: 9", COMMAND_TIMEOUT)
    type_text(monitor, "vgamode x\n")
    wait_for_text(monitor, dump_path, "Unknown VGA mode: x", COMMAND_TIMEOUT)

    # QEMU shows the 320 pixel wide modes with doubled pixels
    type_text(monitor, "cls\n")
    for mode, size in ((5, (640, 480)), (6, (640, 400)), (7, (640, 480)), (8, (640, 400))):
        type_text(monitor, "vgamode %d\n" % mode)
        wait_for_picture(monitor, picture_path, size, COMMAND_TIMEOUT)

    # Text modes; the text on the screen is kept when the mode changes
    for mode, name, cols, rows, size in ((2, "80x50 text", 80, 50, (720, 400)),
                                         (3, "90x30 text", 90, 30, (720, 480)),
                                         (4, "90x60 text", 90, 60, (720, 480)),
                                         (0, "40x25 text", 40, 25, (640, 400))):
        type_text(monitor, "vgamode %d\n" % mode)
        # The message is cut at the end of a 40 column line
        message = ("VGA mode set: VGA %d: %s" % (mode, name))[:cols]
        wait_for_text(monitor, dump_path, message, COMMAND_TIMEOUT, cols, rows)
        wait_for_picture(monitor, picture_path, size, COMMAND_TIMEOUT)

    type_text(monitor, "vgamode 1\n")
    screen = wait_for_text(monitor, dump_path, "VGA mode set: VGA 1: 80x25 text (mode 03h)", COMMAND_TIMEOUT)
    assert "VGA mode set: VGA 5: 640x480x4" in screen, screen
    assert "VGA mode set: VGA 7: 320x240x8 (Mode X)" in screen, screen
    assert "VGA mode set: VGA 8: 320x200x8 (Mode Y)" in screen, screen
    assert ">vgamode 3\n" in screen, screen
    wait_for_picture(monitor, picture_path, (720, 400), COMMAND_TIMEOUT)
    type_text(monitor, "vgamode\n")
    wait_for_text(monitor, dump_path, "VGA 1: 80x25 text (mode 03h) [current]", COMMAND_TIMEOUT)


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

        print("Going back to 80x25 text with the VGAMODE command...")
        type_text(monitor, "vgamode 1\n")
        screen = wait_for_text(monitor, dump_path, "VGA mode set: VGA 1: 80x25 text (mode 03h)", COMMAND_TIMEOUT)
        assert "Type HELP for help." in screen, screen
        assert ">vgamode 1\n" in screen, screen

        print("Checking UTF-8 text and the graphics mode font...")
        type_text(monitor, "vgamode 5\n")
        type_text(monitor, "cls\n")
        type_text(monitor, "type /boot/unicode.txt\n")
        wait_for_picture(monitor, picture_path, (640, 480), COMMAND_TIMEOUT, stable_count=4)
        check_glyphs(monitor, picture_path, (640, 480), (8, 16), 1, UNICODE_TEXT,
                     read_hex_font("unscii-16.hex"))
    finally:
        stop_qemu(qemu, monitor)


def run(iso_path):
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
            assert "Your video card is VGA compatible!" in screen, screen
            assert "ATAPI" in screen, screen
            assert "ISO 9660 file system mounted from IDE device" in screen, screen

            print("Checking the HELP command (typed in lowercase)...")
            monitor.command("sendkey ctrl-l")  # Not a printable key, must be ignored
            type_text(monitor, "cls\n")
            type_text(monitor, "help\n")
            screen = wait_for_text(monitor, dump_path, "PCIDEVS: Lists PCI devices.", COMMAND_TIMEOUT)
            assert "VGAMODE: Lists or sets the VGA modes: VGAMODE [number]" in screen, screen

            print("Checking the PCIDEVS command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "PCIDEVS\n")
            screen = wait_for_text(monitor, dump_path, "PCI Devices Count:", COMMAND_TIMEOUT)
            assert "0x8086:0x1237" in screen, screen
            # The names come from pci.ids on the CD
            assert "0x8086:0x1237 Intel Corporation 440FX - 82441FX PMC [Natoma]" in screen, screen
            assert "0x8086:0x7113 Intel Corporation 82371AB/EB/MB PIIX4 ACPI" in screen, screen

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
            assert "gplv2.txt" in screen, screen
            assert "bsd3.txt" in screen, screen
            assert "cc0.txt" in screen, screen

            print("Checking the TYPE command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "type /BOOT/TEST.TXT\n")
            wait_for_text(monitor, dump_path, "Hello from the E93 CD-ROM!", COMMAND_TIMEOUT)
            type_text(monitor, "type /boot/missing.txt\n")
            wait_for_text(monitor, dump_path, "File not found: /boot/missing.txt", COMMAND_TIMEOUT)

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
            wait_for_text(monitor, dump_path, ">pwd\n/\n", COMMAND_TIMEOUT)
            # Names are matched without regard to case, PWD shows them as on the CD
            type_text(monitor, "cd BOOT\n")
            type_text(monitor, "pwd\n")
            wait_for_text(monitor, dump_path, ">pwd\n/boot\n", COMMAND_TIMEOUT)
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
            wait_for_text(monitor, dump_path, ">cd\n/boot/grub\n", COMMAND_TIMEOUT)
            type_text(monitor, "cd ../../docs\n")
            type_text(monitor, "pwd\n")
            wait_for_text(monitor, dump_path, ">pwd\n/docs\n", COMMAND_TIMEOUT)
            type_text(monitor, "cls\n")
            type_text(monitor, "cd missing\n")
            wait_for_text(monitor, dump_path, "File not found: missing", COMMAND_TIMEOUT)
            type_text(monitor, "cd /boot/test.txt\n")
            wait_for_text(monitor, dump_path, "Not a directory: /boot/test.txt", COMMAND_TIMEOUT)
            # A failed CD keeps the current directory
            type_text(monitor, "pwd\n")
            wait_for_text(monitor, dump_path, ">pwd\n/docs\n", COMMAND_TIMEOUT)
            type_text(monitor, "cd /\n")
            type_text(monitor, "pwd\n")
            wait_for_text(monitor, dump_path, ">cd /\n>pwd\n/\n", COMMAND_TIMEOUT)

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
            screen = wait_for_text(monitor, dump_path, ">pwd\n/\n", COMMAND_TIMEOUT)
            assert "x" not in screen, screen

            print("Checking an unknown command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "Foo\n")
            wait_for_text(monitor, dump_path, "Unrecognized command: FOO", COMMAND_TIMEOUT)

            print("Checking the PAGE command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "page\n")
            wait_for_text(monitor, dump_path, "Memory has been allocated.", COMMAND_TIMEOUT)

            print("Checking the VGAMODE command...")
            check_vga_modes(monitor, dump_path, picture_path)

            stop_qemu(qemu, monitor)
            monitor = None
            qemu = None

            run_graphics_boot(iso_path, temp_dir)

            print("Boot test passed.")
            return 0
        except (AssertionError, RuntimeError, socket.timeout) as error:
            print("Boot test failed: %s" % error)
            return 1
        finally:
            if qemu is not None:
                stop_qemu(qemu, monitor)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print("Usage: %s path/to/E93.iso" % sys.argv[0])
        sys.exit(2)
    sys.exit(run(sys.argv[1]))
