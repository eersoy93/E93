#!/usr/bin/env python3
# DESCRIPTION: E93 QEMU Boot Test
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.
#
# Boots the E93 ISO in QEMU without a display, types shell commands through
# the QEMU monitor and checks the text in VGA memory (0xB8000).
#
# Usage: boot_test.py path/to/E93.iso

import os
import socket
import subprocess
import sys
import tempfile
import time

VGA_TEXT_ADDRESS = 0xB8000
VGA_TEXT_SIZE = 80 * 25 * 2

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


def read_screen(monitor, dump_path):
    # The path is quoted: the monitor would read '/' as a division otherwise
    response = monitor.command('pmemsave 0x%x %d "%s"' % (VGA_TEXT_ADDRESS, VGA_TEXT_SIZE, dump_path))
    if not os.path.exists(dump_path):
        raise RuntimeError("pmemsave failed: %s" % response.decode("ascii", "replace"))
    with open(dump_path, "rb") as dump:
        data = dump.read()
    characters = data[0::2]
    lines = [characters[i:i + 80].decode("ascii", "replace").rstrip() for i in range(0, len(characters), 80)]
    return "\n".join(lines)


def wait_for_text(monitor, dump_path, text, timeout):
    deadline = time.time() + timeout
    screen = ""
    while time.time() < deadline:
        screen = read_screen(monitor, dump_path)
        if text in screen:
            return screen
        time.sleep(0.5)
    raise AssertionError("Text not found on screen: %r\n--- Screen ---\n%s" % (text, screen))


def type_text(monitor, text):
    keys = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot"}
    for character in text:
        key = keys.get(character, character)
        if character.isupper():
            key = "shift-" + character.lower()
        monitor.command("sendkey " + key)
        time.sleep(0.05)


def run(iso_path):
    with tempfile.TemporaryDirectory() as temp_dir:
        monitor_path = os.path.join(temp_dir, "monitor.sock")
        dump_path = os.path.join(temp_dir, "screen.bin")

        qemu = subprocess.Popen(
            ["qemu-system-i386", "-cdrom", iso_path, "-boot", "d",
             "-display", "none", "-no-reboot",
             "-monitor", "unix:%s,server,nowait" % monitor_path],
            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)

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
            wait_for_text(monitor, dump_path, "PCIDEVS: Lists PCI devices.", COMMAND_TIMEOUT)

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
            screen = wait_for_text(monitor, dump_path, "3 entries", COMMAND_TIMEOUT)
            assert "<DIR>       grub" in screen, screen
            assert "test.txt" in screen, screen
            type_text(monitor, "cls\n")
            type_text(monitor, "dir /etc\n")
            screen = wait_for_text(monitor, dump_path, "1 entries", COMMAND_TIMEOUT)
            assert "pci.ids" in screen, screen
            # The license files are in /docs
            type_text(monitor, "cls\n")
            type_text(monitor, "dir /docs\n")
            screen = wait_for_text(monitor, dump_path, "3 entries", COMMAND_TIMEOUT)
            assert "license.txt" in screen, screen
            assert "gplv2.txt" in screen, screen
            assert "bsd3.txt" in screen, screen

            print("Checking the TYPE command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "type /BOOT/TEST.TXT\n")
            wait_for_text(monitor, dump_path, "Hello from the E93 CD-ROM!", COMMAND_TIMEOUT)
            type_text(monitor, "type /boot/missing.txt\n")
            wait_for_text(monitor, dump_path, "File not found: /boot/missing.txt", COMMAND_TIMEOUT)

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
            screen = wait_for_text(monitor, dump_path, "3 entries", COMMAND_TIMEOUT)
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

            print("Checking an unknown command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "Foo\n")
            wait_for_text(monitor, dump_path, "Unrecognized command: FOO", COMMAND_TIMEOUT)

            print("Checking the PAGE command...")
            type_text(monitor, "cls\n")
            type_text(monitor, "page\n")
            wait_for_text(monitor, dump_path, "Memory has been allocated.", COMMAND_TIMEOUT)

            print("Boot test passed.")
            return 0
        except (AssertionError, RuntimeError, socket.timeout) as error:
            print("Boot test failed: %s" % error)
            return 1
        finally:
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


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print("Usage: %s path/to/E93.iso" % sys.argv[0])
        sys.exit(2)
    sys.exit(run(sys.argv[1]))
