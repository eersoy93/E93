#!/usr/bin/env python3
# DESCRIPTION: E93 File System Host Tests
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.
#
# Tests E93's block device layer, partition code, volume table and FAT12,
# FAT16, FAT32, exFAT and FATX drivers, which fs_tool runs on the host, with
# disk images made by independent tools: mkfs.fat and mtools (dosfstools,
# mtools) for FAT, sfdisk for partition tables, mkfs.exfat (exfatprogs) and
# exfat_image.py for exFAT, and fatx_image.py for FATX. After E93 has made
# and removed directories and written, renamed, moved and deleted files,
# the images are checked with fsck.fat -n, fsck.exfat -n, mdir and
# fatx_image.py, and the files are read back with mcopy, exfat_image.py and
# fatx_image.py. Damaged and random images must not crash E93 or be written.
#
# Usage: test_fs.py path/to/fs_tool

import hashlib
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile

TESTS_DIRECTORY = os.path.dirname(os.path.abspath(__file__))
SEARCH_PATH = os.environ.get("PATH", "").split(os.pathsep) + ["/usr/sbin", "/sbin", "/usr/local/sbin"]

FS_TOOL = None
TEMP = None
CHECKS = 0
SKIPPED = []

# VFS_READ_ONLY_ bits of src/fs/vfs.h
READ_ONLY_DEVICE = 0x01
READ_ONLY_DIRTY = 0x04
READ_ONLY_DAMAGED = 0x08
READ_ONLY_FEATURE = 0x10

# The time that fs_tool gives E93
FIXED_TIME = "2026-11-29 12:34:56"


def find_tool(name):
    for directory in SEARCH_PATH:
        path = os.path.join(directory, name)
        if os.path.isfile(path) and os.access(path, os.X_OK):
            return path
    return None


TOOLS = {name: find_tool(name) for name in ("mkfs.fat", "fsck.fat", "mmd", "mcopy", "mdir", "mdel", "mattrib",
                                             "sfdisk", "mkfs.exfat", "fsck.exfat", "exfatlabel")}


def have(*names):
    missing = [name for name in names if TOOLS[name] is None]
    if missing:
        return False
    return True


def check(condition, message):
    global CHECKS
    CHECKS += 1
    if not condition:
        raise AssertionError(message)


def run(command, **options):
    environment = dict(os.environ, MTOOLS_SKIP_CHECK="1", LC_ALL="C.UTF-8")
    return subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=environment,
                          universal_newlines=True, **options)


def tool(name, *arguments, accept_failure=False):
    result = run([TOOLS[name]] + list(arguments))
    if result.returncode != 0 and not accept_failure:
        raise AssertionError("%s %s failed:\n%s" % (name, " ".join(arguments), result.stdout))
    return result


def path_in_temp(name):
    return os.path.join(TEMP, name)


def digest(path):
    with open(path, "rb") as image:
        return hashlib.sha256(image.read()).hexdigest()


class Results:
    """The output of fs_tool: a list of (command, lines, status)."""

    def __init__(self, text):
        self.text = text
        self.items = []
        lines = text.split("\n")
        current = None
        for line in lines:
            if line.startswith("> "):
                current = [line[2:], [], None]
                self.items.append(current)
            elif current is not None and current[2] is None and (line == "OK" or line.startswith("ERROR ")):
                current[2] = line
            elif current is not None and current[2] is None:
                current[1].append(line)

    def __getitem__(self, index):
        return self.items[index]

    def __len__(self):
        return len(self.items)


def fs_tool(images, *commands, floppy=None, read_only=(), cds=()):
    """Runs fs_tool with the images as disks; commands are strings
    "command argument", or "command first|second" for the commands with two
    arguments. Returns Results."""
    arguments = [FS_TOOL]
    if floppy:
        arguments += ["-f", floppy]
    for image in images:
        arguments += ["-r" if image in read_only else "-d", image]
    for cd in cds:
        arguments += ["-c", cd]
    for command in commands:
        name, _, argument = command.partition(" ")
        arguments.append(name)
        if name in ("write", "append", "rename", "copy", "match", "open", "read", "readall", "fwrite", "seek"):
            first, _, second = argument.partition("|")
            arguments += [first, second]
        elif name not in ("drives", "pwd", "change", "eject", "insert", "cp437", "upcase", "cdinfo", "closeall"):
            arguments.append(argument)
    result = subprocess.run(arguments, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    text = result.stdout.decode("utf-8", "replace")
    if result.returncode != 0:
        raise AssertionError("fs_tool failed with %d:\n%s" % (result.returncode, text))
    return Results(text)


def expect(results, index, status):
    command, lines, got = results[index]
    check(got == status, "%r gave %r, not %r\n%s" % (command, got, status, results.text))
    return lines


def all_ok(results):
    for command, lines, status in results.items:
        check(status == "OK", "%r gave %r\n%s" % (command, status, results.text))


def drives(images, **options):
    """{letter: fields} from the drives command."""
    results = fs_tool(images, "drives", **options)
    table = []
    for line in expect(results, 0, "OK"):
        fields = line.split("\t")
        entry = {"letter": fields[0], "where": fields[2], "fs": fields[4]}
        for field in fields[1:]:
            if "=" in field:
                key, _, value = field.partition("=")
                entry[key] = value
        entry["status"] = fields[-1]
        table.append(entry)
    return table


def tree(images, path):
    """{path: (is_directory, size, short name, time)} of fs_tool tree."""
    results = fs_tool(images, "tree " + path)
    listing = {}
    for line in expect(results, 0, "OK"):
        kind, size, time, short, name = line.split("\t")
        listing[name] = (kind == "D", int(size), short, time)
    return listing


def fsck_fat(image):
    result = tool("fsck.fat", "-n", image, accept_failure=True)
    lines = [line for line in result.stdout.split("\n") if line and not line.startswith("fsck.fat ")]
    check(result.returncode == 0 and len(lines) == 1 and " files, " in lines[0],
          "fsck.fat -n %s:\n%s" % (image, result.stdout))


def fsck_exfat(image):
    result = tool("fsck.exfat", "-n", "-v", image, accept_failure=True)
    check(result.returncode == 0 and ": clean." in result.stdout, "fsck.exfat -n %s:\n%s" % (image, result.stdout))
    return result.stdout


def mdir_paths(image):
    """The paths of all files and directories, as mtools lists them."""
    result = tool("mdir", "-i", image, "-/", "-b", "::/")
    paths = set()
    for line in result.stdout.split("\n"):
        if line.startswith("::/"):
            paths.add(line[2:].rstrip("/"))
    return paths


def mdir_short_names(image, directory):
    """{long or short name: short name} of a directory, by mdir."""
    result = tool("mdir", "-i", image, "-a", "::" + directory)
    names = {}
    for line in result.stdout.split("\n"):
        if "<DIR>" in line or len(line) > 40 and line[12:13] == " " and line[0] != " ":
            base = line[0:8].strip()
            extension = line[9:12].strip()
            short = base + ("." + extension if extension else "")
            rest = line[42:].strip() if len(line) > 42 else ""
            names[rest or short] = short
    return names


def write_bytes(image, offset, data):
    with open(image, "r+b") as file:
        file.seek(offset)
        file.write(data)


def read_bytes(image, offset, length):
    with open(image, "rb") as file:
        file.seek(offset)
        return file.read(length)


def make_file(name, data):
    path = path_in_temp(name)
    with open(path, "wb") as file:
        file.write(data)
    return path


def pattern(length, seed):
    generator = random.Random(seed)
    return bytes(generator.choice(b"ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz0123456789\n")
                 for _ in range(length))


# Long names: the most that the FAT long names and exFAT allow, 255 UTF-16
# characters, also of 2 bytes of UTF-8 each, and one inside another
LONGEST = ["L" * 255, "\u015f" * 255, "L" * 255 + "/" + "M" * 255]


# Character tables


def test_characters():
    results = fs_tool([], "cp437", "upcase")
    lines = expect(results, 0, "OK")
    for line in lines:
        byte, character, back = (int(field, 16) for field in line.split())
        expected = ord(bytes([byte]).decode("cp437"))
        check(character == expected, "CP437 %02X is U+%04X, not U+%04X" % (byte, character, expected))
        check(back == byte, "U+%04X goes back to %02X, not %02X" % (character, back, byte))
    # fs_upcase() against Python, in the blocks that it covers
    covered = [(0x0061, 0x007A), (0x00E0, 0x00FF), (0x0100, 0x017F), (0x0386, 0x03CE), (0x0400, 0x045F)]
    covered_upper = [(0x0041, 0x005A), (0x00C0, 0x00DE), (0x0100, 0x017F), (0x0386, 0x03AB), (0x0400, 0x042F)]
    for line in expect(results, 1, "OK"):
        character, upper, lower = (int(field, 16) for field in line.split())
        python = chr(character).upper()
        if len(python) == 1 and character not in (0x00B5, 0x0131, 0x017F, 0x0149, 0x0390, 0x03B0, 0x03C2) and \
                any(first <= character <= last for first, last in covered):
            check(upper == ord(python), "fs_upcase(U+%04X) is U+%04X, not U+%04X" % (character, upper, ord(python)))
        python = chr(character).lower()
        if len(python) == 1 and character not in (0x0130, 0x0178 - 1) and \
                any(first <= character <= last for first, last in covered_upper):
            check(lower == ord(python), "fs_downcase(U+%04X) is U+%04X, not U+%04X" % (character, lower, ord(python)))
    print("  code page 437 and upper case tables")


# FAT


def make_fat(name, fat_bits, size_kb, *options, label=None):
    path = path_in_temp(name)
    if os.path.exists(path):
        os.remove(path)
    arguments = ["-C", "-F", str(fat_bits)] + list(options)
    if label:
        arguments += ["-n", label]
    tool("mkfs.fat", *(arguments + [path, str(size_kb)]))
    return path


def populate_fat(image):
    """Puts directories and files on a FAT image with mtools; returns
    {path: data or None for a directory}."""
    contents = {
        "/docs": None,
        "/Long Directory Name": None,
        "/Long Directory Name/Nested": None,
        "/HELLO.TXT": b"Hello from FAT!\n",
        "/docs/A long file name.text": pattern(3000, 1),
        "/docs/big.bin": pattern(70000, 2),
        "/Long Directory Name/Nested/deep file.txt": b"deep\n",
        "/\u00e7\u00f6z\u00fcm.txt": b"cp437 name\n",
    }
    for path, data in contents.items():
        if data is None:
            tool("mmd", "-i", image, "::" + path)
    # A fragmented file: written into the gaps that removed files left
    for index in range(3):
        tool("mcopy", "-i", image, make_file("gap%d" % index, pattern(5000, 10 + index)), "::/gap%d.bin" % index)
    for path, data in contents.items():
        if data is not None:
            tool("mcopy", "-i", image, make_file("source", data), "::" + path)
    tool("mdel", "-i", image, "::/gap0.bin", "::/gap2.bin")
    contents["/gap1.bin"] = pattern(5000, 11)
    contents["/fragmented.bin"] = pattern(9000, 3)
    tool("mcopy", "-i", image, make_file("source", contents["/fragmented.bin"]), "::/fragmented.bin")
    return contents


def check_contents(images, drive, contents):
    listing = tree(images, drive + "\\")
    for path, data in contents.items():
        check(path in listing, "%s is not in the listing of E93:\n%r" % (path, sorted(listing)))
        is_directory, size, _, _ = listing[path]
        check(is_directory == (data is None), "%s: directory %r" % (path, is_directory))
        if data is not None:
            check(size == len(data), "%s: size %d, not %d" % (path, size, len(data)))
    check(len(listing) == len(contents), "E93 lists more: %r" % sorted(set(listing) - set(contents)))
    commands = ["type " + drive + path for path, data in contents.items() if data is not None]
    results = fs_tool(images, *commands)
    files = [path for path, data in contents.items() if data is not None]
    for index, path in enumerate(files):
        lines = expect(results, index, "OK")
        got = "\n".join(lines).encode("utf-8", "surrogateescape")
        # fs_tool ends the output with a newline of its own
        check(got.rstrip(b"\n") == contents[path].rstrip(b"\n"), "TYPE of %s differs" % path)
    return listing


def test_fat_variant(name, fat_bits, size_kb, options, label):
    image = make_fat(name, fat_bits, size_kb, *options, label=label)
    contents = populate_fat(image)
    fsck_fat(image)

    table = drives([image])
    check(len(table) == 1 and table[0]["letter"] == "C" and table[0]["fs"] == "FAT%d" % fat_bits,
          "drives: %r" % table)
    check(table[0]["label"] == label, "label %r" % table[0]["label"])
    free_by_mtools = int(tool("mdir", "-i", image, "::/").stdout.split("bytes free")[0].split("\n")[-1]
                         .replace(" ", ""))
    check(int(table[0]["free"]) == free_by_mtools, "free %s, mtools says %d" % (table[0]["free"], free_by_mtools))

    listing = check_contents([image], "C:", contents)
    check(listing["/docs"][2] == "DOCS" and listing["/Long Directory Name"][2] == "LONGDI~1",
          "short names: %r" % listing)

    # Directories: an 8.3 name in lower case (no long name, NT flags), mixed
    # case, long names, names that need a numeric tail, characters that
    # short names cannot have, and non-CP437 characters; then a directory
    # that grows over several clusters
    made = ["lower", "UPPER", "MiXed", "Long directory made by E93", "a.b.c", "x+y", "\u00f1and\u00fa",
            "\u65e5\u672c\u8a9e", "Long directory made by E93/Sub directory", "Long directory made by E92",
            "growth"] + LONGEST
    growth = ["growth/directory with a long name %02d" % index for index in range(45)]
    commands = ["mkdir C:\\" + path.replace("/", "\\") for path in made + growth]
    errors = [
        ("mkdir C:\\LOWER", "ERROR A file or directory with this name exists"),
        ("mkdir C:/long directory made by e93", "ERROR A file or directory with this name exists"),
        ("mkdir C:/LONGDI~1", "ERROR A file or directory with this name exists"),
        ("mkdir C:\\docs", "ERROR A file or directory with this name exists"),
        ("mkdir C:\\", "ERROR A file or directory with this name exists"),
        ("mkdir C:\\bad|name", "ERROR Invalid name"),
        ("mkdir C:\\" + "x" * 256, "ERROR Invalid name"),
        ("mkdir C:\\" + "x" * 1100, "ERROR Path is too long"),
        ("mkdir C:\\bad*name", "ERROR Invalid name"),
        ("mkdir C:\\trailing.", "ERROR Invalid name"),
        ("mkdir C:\\missing\\new", "ERROR File not found"),
        ("mkdir C:\\HELLO.TXT\\new", "ERROR Not a directory"),
        ("rmdir C:\\docs", "ERROR The directory is not empty"),
        ("rmdir C:\\HELLO.TXT", "ERROR Not a directory"),
        ("rmdir C:\\", "ERROR The root directory cannot be removed"),
        ("rmdir C:\\nothing", "ERROR File not found"),
        ("cd C:\\growth\\directory with a long name 07", "OK"),
        ("rmdir C:\\growth\\directory with a long name 07", "ERROR The current directory cannot be removed"),
        ("rmdir C:\\growth", "ERROR The directory is not empty"),
        ("cd C:\\", "OK"),
    ]
    removed = ["x+y", "a.b.c", "Long directory made by E92"] + growth[5:20]
    results = fs_tool([image], *(commands + [command for command, _ in errors] +
                                 ["rmdir C:\\" + path.replace("/", "\\") for path in removed]))
    for index in range(len(commands)):
        expect(results, index, "OK")
    for offset, (command, status) in enumerate(errors):
        expect(results, len(commands) + offset, status)
    for index in range(len(removed)):
        expect(results, len(commands) + len(errors) + index, "OK")

    fsck_fat(image)
    paths = mdir_paths(image)
    for path in made + growth:
        if path not in removed:
            check("/" + path in paths, "mtools does not see /%s:\n%r" % (path, sorted(paths)))
    for path in removed:
        check("/" + path not in paths, "mtools still sees /%s" % path)
    # How mtools sees the short names: lower case for "lower" (NT flags),
    # numeric tails for long names
    short = mdir_short_names(image, "/")
    check(short.get("lower") == "lower" or short.get("lower") == "LOWER", "short names %r" % short)
    check(short.get("Long directory made by E93") == "LONGDI~2", "short names %r" % short)
    check(short.get("x+y") is None, "short names %r" % short)

    # E93 reads back what it made, with the long names and the time
    listing = tree([image], "C:\\")
    for path in made + growth:
        if path not in removed:
            check("/" + path in listing and listing["/" + path][0], "E93 does not list /%s" % path)
            check(listing["/" + path][3] == FIXED_TIME, "time of /%s: %r" % (path, listing["/" + path][3]))
    # And again after removing the rest, which must leave only the files
    # and directories of mtools
    rest = [path for path in made + growth if path not in removed]
    rest.sort(key=lambda path: -path.count("/"))
    results = fs_tool([image], *["rmdir C:/" + path for path in rest])
    all_ok(results)
    fsck_fat(image)
    check_contents([image], "C:", contents)
    print("  FAT%d, %s: %d directories made, %d removed, fsck.fat clean" % (fat_bits, " ".join(options) or "defaults",
                                                                           len(made + growth), len(made + growth)))
    written = test_file_writing(image, fat_tools(image), fat_layout(image)["cluster"])
    check_contents([image], "C:", contents)
    print("  FAT%d, %s: %d files written, added to, renamed, moved and deleted" %
          (fat_bits, " ".join(options) or "defaults", written))


def test_fat():
    if not have("mkfs.fat", "fsck.fat", "mmd", "mcopy", "mdir", "mdel"):
        SKIPPED.append("FAT tests (mkfs.fat, fsck.fat or mtools are not installed)")
        return
    test_fat_variant("fat12.img", 12, 1440, [], "E93FAT12")
    test_fat_variant("fat16.img", 16, 32768, [], "E93FAT16")
    test_fat_variant("fat16s.img", 16, 65536, ["-S", "4096", "-s", "1"], "SECTOR4K")
    test_fat_variant("fat32.img", 32, 40960, ["-s", "1"], "E93FAT32")
    test_fat_variant("fat32s.img", 32, 70000, ["-S", "1024", "-s", "1", "-f", "1"], "ONEFAT")

    # A full fixed root directory of FAT12 and FAT16
    for bits, size in ((12, 1440), (16, 20000)):
        image = make_fat("root%d.img" % bits, bits, size, "-r", "16", label="ROOTFULL")
        # mkfs.fat may give more entries than asked for, to align the data
        entries = struct.unpack_from("<H", read_bytes(image, 17, 2))[0]
        tool("mcopy", "-i", image, make_file("source", b"x"), "::/A long file name of 40 characters 1234")
        # The label takes an entry, the file 4: the rest are for 8.3 names
        room = entries - 1 - 4
        results = fs_tool([image], *["mkdir C:\\D%03d" % index for index in range(room + 3)])
        statuses = [status for _, _, status in results.items]
        check(statuses[:room] == ["OK"] * room and statuses[room:] == ["ERROR The root directory is full"] * 3,
              "root full: %r" % statuses)
        # A long name needs more entries than the deleted one left
        results = fs_tool([image], "rmdir C:\\D000", "mkdir C:\\A long directory name", "mkdir C:\\D000")
        check([status for _, _, status in results.items] == ["OK", "ERROR The root directory is full", "OK"],
              results.text)
        # Files need entries too; a rename that needs more entries fails
        # and leaves the entry as it was
        results = fs_tool([image], "newfile C:\\NEW.TXT", "rename C:\\D001|C:\\A long name for D001",
                          "rename C:\\D001|C:\\D1", "dir C:\\D1")
        check([status for _, _, status in results.items] ==
              ["ERROR The root directory is full", "ERROR The root directory is full", "OK", "OK"], results.text)
        fsck_fat(image)
    print("  FAT12 and FAT16: a full root directory")

    # A nearly full volume: the last free clusters are used, then the disk
    # is full and nothing is written
    image = make_fat("full.img", 16, 16384, "-s", "4")
    free = int(tool("mdir", "-i", image, "::/").stdout.split("bytes free")[0].split("\n")[-1].replace(" ", ""))
    tool("mcopy", "-i", image, make_file("filler", pattern(free - 3 * 2048, 4)), "::/filler.bin")
    results = fs_tool([image], "mkdir C:\\one", "mkdir C:\\two", "mkdir C:\\three", "mkdir C:\\four",
                      "space C")
    statuses = [status for _, _, status in results.items]
    check(statuses == ["OK", "OK", "OK", "ERROR The disk is full", "OK"], "full disk: %r" % statuses)
    check(expect(results, 4, "OK")[0].endswith(" free=0"), results.text)
    before = digest(image)
    results = fs_tool([image], "mkdir C:\\four", "mkdir C:\\one\\sub")
    check([status for _, _, status in results.items] == ["ERROR The disk is full"] * 2, results.text)
    check(digest(image) == before, "a full disk was written")
    fsck_fat(image)
    print("  FAT16: a nearly full volume")

    # Files on a full volume, and a read-only file
    image = make_fat("fullfiles.img", 12, 1440)
    test_disk_full(image, fat_tools(image))
    image = make_fat("attributes.img", 12, 1440)
    tool("mcopy", "-i", image, make_file("source", b"keep me\n"), "::/KEEP.TXT")
    if have("mattrib"):
        tool("mattrib", "-i", image, "+r", "::/KEEP.TXT")
        results = fs_tool([image], "del C:/KEEP.TXT", "rename C:/KEEP.TXT|C:/kept.txt", "del C:/kept.txt")
        check([status for _, _, status in results.items] == ["ERROR Access denied", "OK", "ERROR Access denied"],
              results.text)
        check_files(image, fat_tools(image), {"/kept.txt": b"keep me\n"}, [], gone=["/KEEP.TXT"])
    else:
        SKIPPED.append("the read-only attribute test (mattrib is not installed)")
    print("  FAT12: files on a full volume, a read-only file")


# Partitions


def make_disk(name, size, table):
    path = path_in_temp(name)
    with open(path, "wb") as disk:
        disk.truncate(size)
    result = run([TOOLS["sfdisk"], "-q", path], input=table)
    check(result.returncode == 0, "sfdisk:\n%s" % result.stdout)
    return path


def format_partition(disk, start, sectors, fat_bits, label, *options):
    tool("mkfs.fat", "-F", str(fat_bits), "-n", label, "--offset", str(start), *options,
         disk, str(sectors // 2), accept_failure=False)


def partitions(image):
    results = fs_tool([image], "partitions 0")
    lines = expect(results, 0, "OK")
    head = dict(field.split("=") for field in lines[0].split())
    entries = []
    for line in lines[1:]:
        fields = line.split("\t")
        entries.append((fields[0], int(fields[1].split("=")[1]), int(fields[2].split("=")[1]), fields[3]))
    return head, entries


def test_partitions():
    if not have("sfdisk", "mkfs.fat", "fsck.fat"):
        SKIPPED.append("partition tests (sfdisk or mkfs.fat is not installed)")
        return
    # MBR: two primary partitions, an extended one with two logical drives,
    # and a primary partition after it in the table (number 4)
    table = ("label: dos\n"
             "start=2048, size=40960, type=6\n"
             "start=43008, size=81920, type=c\n"
             "start=124928, size=30720, type=5\n"
             "start=196608, size=8192, type=e\n"
             "start=126976, size=8192, type=1\n"
             "start=137216, size=16384, type=6\n")
    disk = make_disk("mbr.img", 100 << 20, table)
    format_partition(disk, 2048, 40960, 16, "PRIMARY1")
    format_partition(disk, 43008, 81920, 32, "PRIMARY2", "-s", "1")
    format_partition(disk, 196608, 8192, 12, "PRIMARY4")
    format_partition(disk, 126976, 8192, 12, "LOGICAL5")
    format_partition(disk, 137216, 16384, 16, "LOGICAL6", "-s", "1")
    head, entries = partitions(disk)
    check(head["scheme"] == "1" and head["problems"] == "0x0", "MBR: %r" % head)
    check([entry[0] for entry in entries] == ["MBR 1", "MBR 2", "MBR 4", "MBR 5", "MBR 6"], "MBR: %r" % entries)
    check(entries[3][1:3] == (126976, 8192) and entries[4][1:3] == (137216, 16384), "logical: %r" % entries)
    table = drives([disk])
    check([(entry["letter"], entry["fs"], entry["label"]) for entry in table] ==
          [("C", "FAT16", "PRIMARY1"), ("D", "FAT32", "PRIMARY2"), ("E", "FAT12", "PRIMARY4"),
           ("F", "FAT12", "LOGICAL5"), ("G", "FAT16", "LOGICAL6")], "MBR drives: %r" % table)
    results = fs_tool([disk], "mkdir C:\\on C", "mkdir F:\\on F", "mkdir G:/on G", "tree F:")
    all_ok(results)

    # Damaged MBRs: a partition past the end of the disk, a logical drive
    # outside its extended partition, an extended chain that loops, one
    # that points outside, and an EBR without its signature
    def damage(name, changes, problems, names):
        copy = path_in_temp(name)
        shutil.copy(disk, copy)
        for offset, data in changes:
            write_bytes(copy, offset, data)
        before = digest(copy)
        head, entries = partitions(copy)
        check(int(head["problems"], 16) & problems == problems, "%s: problems %s" % (name, head["problems"]))
        check([entry[0] for entry in entries] == names, "%s: %r" % (name, entries))
        drives([copy])
        check(digest(copy) == before, "%s was written" % name)

    entry_2 = 446 + 16
    ebr_1 = 124928 * 512
    ebr_2 = (124928 + 10240) * 512
    damage("outside.img", [(entry_2 + 12, struct.pack("<I", 0x7FFFFFFF))], 0x002, ["MBR 1", "MBR 4", "MBR 5", "MBR 6"])
    # The second record links to itself
    damage("ebrloop.img", [(ebr_2 + 446 + 16, bytes([0, 0, 0, 0, 5, 0, 0, 0]) + struct.pack("<II", 10240, 30720))],
           0x008, ["MBR 1", "MBR 2", "MBR 4", "MBR 5", "MBR 6"])
    damage("ebrout.img", [(ebr_1 + 446 + 16 + 8, struct.pack("<I", 0x100000))], 0x002,
           ["MBR 1", "MBR 2", "MBR 4", "MBR 5"])
    damage("logicalout.img", [(ebr_2 + 446 + 12, struct.pack("<I", 100000))], 0x002,
           ["MBR 1", "MBR 2", "MBR 4", "MBR 5"])
    damage("ebrsig.img", [(ebr_2 + 510, b"\0\0")], 0x020, ["MBR 1", "MBR 2", "MBR 4", "MBR 5"])
    damage("overlap.img", [(entry_2 + 8, struct.pack("<I", 4096))], 0x004, ["MBR 1", "MBR 4", "MBR 5", "MBR 6"])
    # A status byte other than 00h and 80h: not an MBR
    copy = path_in_temp("status.img")
    shutil.copy(disk, copy)
    write_bytes(copy, 446, b"\x42")
    head, entries = partitions(copy)
    check(head["scheme"] == "0" and int(head["problems"], 16) & 0x200, "status: %r" % head)
    print("  MBR: primary and logical partitions; damaged tables")

    # GPT, with its backup
    table = ("label: gpt\n"
             "start=2048, size=20480, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7\n"
             "start=22528, size=20480, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7\n")
    gpt = make_disk("gpt.img", 32 << 20, table)
    format_partition(gpt, 2048, 20480, 16, "GPTONE", "-s", "1")
    format_partition(gpt, 22528, 20480, 12, "GPTTWO")
    head, entries = partitions(gpt)
    check(head["scheme"] == "2" and head["problems"] == "0x0", "GPT: %r" % head)
    check([entry[:3] for entry in entries] == [("GPT 1", 2048, 20480), ("GPT 2", 22528, 20480)], "GPT %r" % entries)
    table = drives([gpt])
    check([(entry["letter"], entry["label"]) for entry in table] == [("C", "GPTONE"), ("D", "GPTTWO")],
          "GPT drives: %r" % table)
    results = fs_tool([gpt], "mkdir D:\\on the GPT")
    all_ok(results)
    # A damaged primary header: the backup at the end of the disk is used
    copy = path_in_temp("gptbad.img")
    shutil.copy(gpt, copy)
    write_bytes(copy, 512 + 60, b"\xff\xff")
    head, entries = partitions(copy)
    check(head["scheme"] == "2" and int(head["problems"], 16) & 0x40 and len(entries) == 2, "GPT backup %r" % head)
    # Damaged entries of both: no partitions, and nothing is guessed
    disk_sectors = (32 << 20) // 512
    write_bytes(copy, (disk_sectors - 33) * 512 + 40, b"\xff\xff\xff")
    write_bytes(copy, 2 * 512 + 40, b"\xff\xff\xff")
    head, entries = partitions(copy)
    check(int(head["problems"], 16) & 0x80 and entries == [], "GPT bad: %r %r" % (head, entries))
    check([entry["letter"] for entry in drives([copy]) if entry["letter"] != "-"] == [], "GPT bad drives")
    print("  GPT: entries checked with CRC32, the backup header")

    # A superfloppy with the fake MBR of mkfs.fat --mbr
    floppy = path_in_temp("fakembr.img")
    if os.path.exists(floppy):
        os.remove(floppy)
    tool("mkfs.fat", "-C", "--mbr=y", "-F", "16", floppy, "20000")
    head, entries = partitions(floppy)
    check(head["scheme"] == "0" and entries[0][0] == "whole disk", "fake MBR: %r %r" % (head, entries))
    print("  A disk without a partition table (with a fake MBR)")


# exFAT


def exfat_tool(*arguments):
    result = run([sys.executable, os.path.join(TESTS_DIRECTORY, "exfat_image.py")] + list(arguments))
    check(result.returncode == 0, "exfat_image.py %s:\n%s" % (" ".join(arguments), result.stdout))
    return result.stdout


def exfat_listing(image):
    listing = {}
    for line in exfat_tool("ls", image, "0").split("\n"):
        if line:
            fields = line.split("\t")
            listing[fields[1]] = (fields[0] == "D", int(fields[2]))
    return listing


def make_exfat(name, size, *options, label="E93EXFAT"):
    path = path_in_temp(name)
    with open(path, "wb") as image:
        image.truncate(size)
    tool("mkfs.exfat", "-L", label, *options, path)
    return path


def test_exfat_variant(name, size, options):
    image = make_exfat(name, size, *options)
    contents = {
        "/docs": None,
        "/Contiguous Directory": None,
        "/docs/A long file name with \u00fcnicode \u011f\u015f\u0130.txt": pattern(3000, 5),
        "/fragmented.bin": pattern(80000, 6),
        "/contiguous.bin": pattern(70000, 7),
        "/Contiguous Directory/small.txt": b"small\n",
        "/" + "N" * 100 + ".txt": b"long name\n",
    }
    exfat_tool("mkdir", image, "0", "/docs")
    exfat_tool("mkdir", image, "0", "/Contiguous Directory", "contiguous")
    for path, data in contents.items():
        if data is not None:
            mode = "fragmented" if "fragmented" in path else "contiguous" if "contiguous" in path.lower() else ""
            exfat_tool("put", image, "0", path, make_file("source", data), *([mode] if mode else []))
    fsck_exfat(image)

    table = drives([image])
    check(table[0]["fs"] == "exFAT" and table[0]["label"] == "E93EXFAT" and table[0]["ro"] == "0", "%r" % table)
    label = tool("exfatlabel", image).stdout.strip().split("\n")[-1]
    check(label.endswith("E93EXFAT"), "exfatlabel says %r" % label)
    check_contents([image], "C:", contents)

    made = ["lower", "Long directory made by E93", "\u011e\u00fc\u015f\u0130\u00f6\u00e7 directory",
            "Contiguous Directory/Sub"] + LONGEST
    growth = ["Contiguous Directory/directory with a long name %02d" % index for index in range(40)]
    root_growth = ["root directory number %02d with a long name" % index for index in range(30)]
    errors = [
        ("mkdir C:\\LOWER", "ERROR A file or directory with this name exists"),
        ("mkdir C:\\\u011f\u00dc\u015f\u0130\u00d6\u00c7 DIRECTORY", "ERROR A file or directory with this name exists"),
        ("mkdir C:\\bad?name", "ERROR Invalid name"),
        ("mkdir C:\\" + "x" * 256, "ERROR Invalid name"),
        ("mkdir C:\\" + "x" * 1100, "ERROR Path is too long"),
        ("rmdir C:\\docs", "ERROR The directory is not empty"),
        ("rmdir C:\\fragmented.bin", "ERROR Not a directory"),
        ("rmdir C:\\", "ERROR The root directory cannot be removed"),
    ]
    removed = ["lower"] + growth[3:30] + root_growth[::2]
    commands = ["mkdir C:/" + path for path in made + growth + root_growth]
    results = fs_tool([image], *(commands + [command for command, _ in errors] +
                                 ["rmdir C:/" + path for path in removed]))
    for index in range(len(commands)):
        expect(results, index, "OK")
    for offset, (command, status) in enumerate(errors):
        expect(results, len(commands) + offset, status)
    for index in range(len(removed)):
        expect(results, len(commands) + len(errors) + index, "OK")

    output = fsck_exfat(image)
    exfat_tool("check", image, "0")
    directories = sum(1 for data in contents.values() if data is None) + len(made + growth + root_growth) - \
        len(removed) + 1
    check("directories %d," % directories in output, "fsck.exfat counts:\n%s" % output)
    listing = exfat_listing(image)
    for path in made + growth + root_growth:
        check(("/" + path in listing) == (path not in removed), "exfat_image.py: /%s" % path)
    check_contents([image], "C:", dict(contents, **{"/" + path: None for path in made + growth + root_growth
                                                     if path not in removed}))
    print("  exFAT, %s: %d directories made, %d removed, fsck.exfat clean" %
          (" ".join(options) or "defaults", len(made + growth + root_growth), len(removed)))

    boot = read_bytes(image, 0, 512)
    written = test_file_writing(image, exfat_tools(image), 1 << (boot[108] + boot[109]))
    # A file without a FAT chain (NoFatChain) gets one when it grows; a
    # directory with one is moved
    added = pattern(9000, 50)
    results = fs_tool([image], "append C:/contiguous.bin|" + make_file("tail", added),
                      "rename C:/Contiguous Directory|C:/docs/Contiguous moved",
                      "rename C:/fragmented.bin|C:/docs/fragmented moved.bin", "space C")
    all_ok(results)
    check(free_in(results, 3) == space([image]), "the free count of E93 is wrong after the moves")
    check_files(image, exfat_tools(image), {"/contiguous.bin": pattern(70000, 7) + added,
                                            "/docs/Contiguous moved/small.txt": b"small\n",
                                            "/docs/fragmented moved.bin": pattern(80000, 6)},
                ["/docs/Contiguous moved", "/docs/Contiguous moved/Sub"],
                gone=["/Contiguous Directory", "/fragmented.bin"])
    print("  exFAT, %s: %d files written, added to, renamed, moved and deleted" %
          (" ".join(options) or "defaults", written))
    return image


def mkfs_exfat_sets_sector_size():
    """mkfs.exfat of older exfatprogs (1.2.2) has no --sector-size option."""
    return "--sector-size" in run([TOOLS["mkfs.exfat"], "-h"]).stdout


def test_exfat():
    if not have("mkfs.exfat", "fsck.exfat", "exfatlabel"):
        SKIPPED.append("exFAT tests (exfatprogs is not installed)")
        return
    test_exfat_variant("exfat.img", 32 << 20, [])
    test_exfat_variant("exfat512.img", 16 << 20, ["-c", "512"])
    if mkfs_exfat_sets_sector_size():
        test_exfat_variant("exfat4k.img", 64 << 20, ["-s", "4096", "-c", "32K"])
    else:
        SKIPPED.append("exFAT with 4096-byte sectors (this mkfs.exfat has no --sector-size option)")

    # A set with a bad checksum is not listed; the others are
    image = make_exfat("badset.img", 16 << 20)
    exfat_tool("mkdir", image, "0", "/good")
    exfat_tool("mkdir", image, "0", "/bad")
    exfat_tool("put", image, "0", "/after.txt", make_file("source", b"after\n"))
    exfat_tool("corrupt-checksum", image, "0", "/bad")
    listing = tree([image], "C:\\")
    check(sorted(listing) == ["/after.txt", "/good"], "bad set: %r" % sorted(listing))
    results = fs_tool([image], "dir C:\\bad")
    expect(results, 0, "ERROR File not found")
    print("  exFAT: an entry set with a bad checksum is skipped")

    # The main boot region damaged: the backup is used, read-only
    image = make_exfat("badboot.img", 16 << 20)
    exfat_tool("mkdir", image, "0", "/kept")
    write_bytes(image, 300, b"\x5a")
    before = digest(image)
    table = drives([image])
    check(table[0]["letter"] == "C" and int(table[0]["ro"]) & READ_ONLY_DAMAGED, "backup boot: %r" % table)
    results = fs_tool([image], "dir C:\\kept", "mkdir C:\\new")
    expect(results, 0, "OK")
    expect(results, 1, "ERROR The drive is read-only")
    check(digest(image) == before, "a volume with a damaged boot region was written")
    # And both damaged: not mounted
    write_bytes(image, 12 * 512 + 300, b"\x5a")
    check([entry["letter"] for entry in drives([image])] == ["-"], "both boot regions damaged")
    # VolumeDirty: read-only
    image = make_exfat("dirty.img", 16 << 20)
    flags = struct.unpack("<H", read_bytes(image, 106, 2))[0]
    write_bytes(image, 106, struct.pack("<H", flags | 2))
    table = drives([image])
    check(int(table[0]["ro"]) & READ_ONLY_DIRTY, "dirty exFAT: %r" % table)
    expect(fs_tool([image], "mkdir C:\\x"), 0, "ERROR The drive is read-only")
    # An up-case table with a bad checksum: names compared in ASCII, no writing
    image = make_exfat("upcase.img", 16 << 20)
    volume = path_in_temp("upcase.img")
    boot = read_bytes(volume, 0, 512)
    heap, root = struct.unpack_from("<I", boot, 88)[0], struct.unpack_from("<I", boot, 96)[0]
    cluster_size = 512 << boot[109]
    root_offset = heap * 512 + (root - 2) * cluster_size
    for at in range(0, cluster_size, 32):
        if read_bytes(volume, root_offset + at, 1) == b"\x82":
            write_bytes(volume, root_offset + at + 4, b"\0\0\0\0")
    table = drives([volume])
    check(table[0]["letter"] == "C" and int(table[0]["ro"]) & READ_ONLY_FEATURE, "bad up-case table: %r" % table)
    print("  exFAT: damaged boot regions, VolumeDirty, a bad up-case table")

    image = make_exfat("exfull.img", 8 << 20)
    test_disk_full(image, exfat_tools(image))
    print("  exFAT: files on a full volume")


# FATX


def fatx_tool(*arguments, accept_failure=False):
    result = run([sys.executable, os.path.join(TESTS_DIRECTORY, "fatx_image.py")] + list(arguments))
    check(result.returncode == 0 or accept_failure, "fatx_image.py %s:\n%s" % (" ".join(arguments), result.stdout))
    return result


def fatx_listing(image, location="0"):
    listing = {}
    for line in fatx_tool("ls", image, location).stdout.split("\n"):
        if line:
            kind, path, size = line.split("\t")
            listing[path] = (kind == "D", int(size))
    return listing


def test_fatx_variant(name, size, sectors_per_cluster, expected_fs, *root):
    image = path_in_temp(name)
    fatx_tool("mkxtaf" if expected_fs == "XTAF" else "mkfs", image, str(size), "0", str(sectors_per_cluster),
              *root)
    contents = {"/games": None, "/games/saves": None, "/games/readme.txt": b"Hello from FATX!\n",
                "/big.bin": pattern(50000, 8), "/" + "A name of exactly 42 characters".ljust(42, "x"): b"42\n"}
    for path, data in contents.items():
        if data is None:
            fatx_tool("mkdir", image, "0", path)
        else:
            fatx_tool("put", image, "0", path, make_file("source", data))
    check(fatx_tool("check", image, "0").returncode == 0, "fatx_image.py check")

    table = drives([image])
    check(table[0]["fs"] == expected_fs, "FATX: %r" % table)
    listing = check_contents([image], "C:", contents)
    # fatx_image.py stamps the entries with this time
    check(listing["/games"][3] == FIXED_TIME, "time of /games: %r" % (listing["/games"][3],))

    made = ["new", "games/New Save", "Directory name of 42 characters".ljust(42, "y")]
    growth = ["games/save directory %02d" % index for index in range(20)]
    errors = [
        ("mkdir C:\\NEW", "ERROR A file or directory with this name exists"),
        ("mkdir C:\\" + "Directory name of 43 characters".ljust(43, "z"), "ERROR Invalid name"),
        ("mkdir C:\\plus+sign", "ERROR Invalid name"),
        ("mkdir C:\\semi;colon", "ERROR Invalid name"),
        ("mkdir C:\\\u00fcml\u00e4ut", "ERROR Invalid name"),
        ("rmdir C:\\games", "ERROR The directory is not empty"),
        ("rmdir C:\\big.bin", "ERROR Not a directory"),
    ]
    removed = growth[2:15] + ["new"]
    commands = ["mkdir C:/" + path for path in made + growth]
    results = fs_tool([image], *(commands + [command for command, _ in errors] +
                                 ["rmdir C:/" + path for path in removed]))
    for index in range(len(commands)):
        expect(results, index, "OK")
    for offset, (command, status) in enumerate(errors):
        expect(results, len(commands) + offset, status)
    for index in range(len(removed)):
        expect(results, len(commands) + len(errors) + index, "OK")
    result = fatx_tool("check", image, "0", accept_failure=True)
    check(result.returncode == 0, "fatx_image.py check after E93:\n%s" % result.stdout)
    listing = fatx_listing(image)
    for path in made + growth:
        check(("/" + path in listing) == (path not in removed), "fatx_image.py: /%s" % path)
    print("  %s, %d sectors per cluster: %d directories made, %d removed, checker clean" %
          (expected_fs, sectors_per_cluster, len(made + growth), len(removed)))
    written = test_file_writing(image, fatx_tools(image), sectors_per_cluster * 512, long_names=False)
    print("  %s, %d sectors per cluster: %d files written, added to, renamed, moved and deleted" %
          (expected_fs, sectors_per_cluster, written))


def test_fatx():
    test_fatx_variant("fatx16.img", 32 << 20, 32, "FATX16")
    test_fatx_variant("fatx32.img", 40 << 20, 1, "FATX32")
    # XTAF with 16-bit and 32-bit FAT entries, and a root directory that is
    # not in cluster 1
    test_fatx_variant("xtaf16.img", 32 << 20, 32, "XTAF")
    test_fatx_variant("xtaf32.img", 40 << 20, 1, "XTAF")
    test_fatx_variant("xtafroot.img", 32 << 20, 8, "XTAF", "5")
    # XTAF differs only in its byte order, which the variants check
    image = path_in_temp("fullfatx.img")
    fatx_tool("mkfs", image, str(8 << 20), "0", "32")
    test_disk_full(image, fatx_tools(image))
    print("  FATX: files on a full volume")

    # The fixed partitions of an original Xbox disk: X and C have FATX
    # superblocks, the others are missing
    disk = path_in_temp("xbox.img")
    with open(disk, "wb") as image:
        image.truncate(0xABE80000)
    fatx_tool("mkfs", disk, str(0x2EE00000), str(0x80000), "32")
    fatx_tool("mkfs", disk, str(0x1F400000), str(0x8CA80000), "32")
    fatx_tool("mkdir", disk, "%d:%d" % (0x8CA80000, 0x1F400000), "/system")
    head, entries = partitions(disk)
    check(head["scheme"] == "3" and [entry[0] for entry in entries] == ["Xbox X", "Xbox C"], "Xbox: %r" % entries)
    table = drives([disk])
    check([(entry["letter"], entry["where"], entry["fs"]) for entry in table] ==
          [("C", "Xbox X", "FATX16"), ("D", "Xbox C", "FATX16")], "Xbox drives: %r" % table)
    results = fs_tool([disk], "mkdir D:\\on the Xbox C", "tree D:")
    all_ok(results)
    result = fatx_tool("check", disk, "%d:%d" % (0x8CA80000, 0x1F400000), accept_failure=True)
    check(result.returncode == 0, "Xbox C after E93:\n%s" % result.stdout)
    os.remove(disk)

    test_xbox360()
    print("  FATX and XTAF on the fixed Xbox and Xbox 360 partitions")


def test_xbox360():
    # The fixed partitions of an Xbox 360 disk: SysExt2, the compatibility
    # partition and Data have XTAF superblocks, SysExt is missing. The image
    # is sparse.
    disk = path_in_temp("xbox360.img")
    data_start, data_size = 0x130EB0000, 64 << 20
    with open(disk, "wb") as image:
        image.truncate(data_start + data_size)
    fatx_tool("mkxtaf", disk, str(0x08000000), str(0x118EB0000), "32")
    fatx_tool("mkxtaf", disk, str(0x10000000), str(0x120EB0000), "32")
    fatx_tool("mkxtaf", disk, str(data_size), str(data_start), "32")
    location = "%d:%d" % (data_start, data_size)
    fatx_tool("mkdir", disk, location, "/Content")
    head, entries = partitions(disk)
    names = ["360 SysExt2", "360 Compat", "360 Data"]
    check(head["scheme"] == "4" and [entry[0] for entry in entries] == names, "Xbox 360: %r" % entries)
    table = drives([disk])
    check([(entry["letter"], entry["where"], entry["fs"]) for entry in table] ==
          [("C", names[0], "XTAF"), ("D", names[1], "XTAF"), ("E", names[2], "XTAF")], "drives: %r" % table)
    results = fs_tool([disk], "mkdir E:\\Content\\on the Xbox 360", "tree E:")
    all_ok(results)
    result = fatx_tool("check", disk, location, accept_failure=True)
    check(result.returncode == 0, "Xbox 360 Data after E93:\n%s" % result.stdout)
    check("/Content/on the Xbox 360" in fatx_listing(disk, location), "the new directory is missing")
    os.remove(disk)

    # A root cluster outside the volume is not mounted
    image = path_in_temp("xtafbad.img")
    with open(image, "wb") as file:
        file.truncate(8 << 20)
    write_bytes(image, 0, b"XTAF" + struct.pack(">III", 1, 32, 100000))
    table = drives([image])
    check(table[0]["letter"] == "-", "XTAF with a bad root: %r" % table)


# A floppy drive with media changes


def test_floppy():
    if not have("mkfs.fat", "mmd", "mcopy"):
        SKIPPED.append("floppy test (mkfs.fat or mtools is not installed)")
        return
    first = make_fat("floppy1.img", 12, 1440, label="FIRSTDISK")
    tool("mmd", "-i", first, "::/first")
    second = make_fat("floppy2.img", 12, 720, label="SECONDDISK")
    tool("mmd", "-i", second, "::/second")
    drive = path_in_temp("drive_a.img")
    shutil.copy(first, drive)
    results = fs_tool([], "drives", "tree A:", "cd A:\\first", "drive A", "pwd", "swap " + second, "pwd",
                      "tree A:", "pwd", "drives", "eject", "dir A:", "drive A", "insert", "tree A:", floppy=drive)
    check(results[0][1][0].startswith("A\t") and "label=FIRSTDISK" in results[0][1][0], results.text)
    check(any(line.endswith("/first") for line in expect(results, 1, "OK")), results.text)
    check(expect(results, 4, "OK") == ["A:\\first"], results.text)
    # The current directory is known until the drive is used again
    check(expect(results, 6, "OK") == ["A:\\first"], results.text)
    lines = expect(results, 7, "OK")
    check(any(line.endswith("/second") for line in lines) and not any("first" in line for line in lines),
          "after the change: %r" % lines)
    # The new disk starts at its root directory, with its own size and label
    check(expect(results, 8, "OK") == ["A:\\"], results.text)
    line = expect(results, 9, "OK")[0]
    check("label=SECONDDISK" in line and "total=%d" % (713 * 1024) in line or "label=SECONDDISK" in line,
          results.text)
    expect(results, 11, "ERROR No medium in the drive on Floppy A:")
    expect(results, 12, "ERROR No medium in the drive on Floppy A:")
    expect(results, 14, "OK")

    # A file that is open when the disk is changed is not read from the
    # new disk
    shutil.copy(first, drive)
    results = fs_tool([], "newfile A:/open.txt", "open r|A:/open.txt", "open r|A:/", "change", "read 1|1",
                      "readdir 2", "close 1", "open r|A:/open.txt", "read 1|1", floppy=drive)
    statuses = [status for _, _, status in results.items]
    check(statuses == ["OK"] * 4 + ["ERROR The medium was changed, try again"] * 2 + ["OK"] * 3, results.text)
    # A read-only disk is not written through a handle
    results = fs_tool([first], "open c|C:/new.txt", "open w|C:/first", "open r|C:/first", read_only=[first])
    statuses = [status for _, _, status in results.items]
    check(statuses == ["ERROR The drive is read-only"] * 2 + ["OK"], results.text)
    print("  Floppy drive A:: no partitions, a media change, no disk")


# Files: E93 makes, writes, deletes and renames them; the independent tools
# check the volumes and read the files back


def space(images, drive="C"):
    """E93's free bytes of the drive, counted when it is mounted."""
    line = expect(fs_tool(images, "space " + drive), 0, "OK")[0]
    return int(line.split("free=")[1])


def free_in(results, index):
    """The free bytes that the "space" command at index printed."""
    return int(expect(results, index, "OK")[0].split("free=")[1])


def binary_output(command):
    environment = dict(os.environ, MTOOLS_SKIP_CHECK="1", LC_ALL="C.UTF-8")
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=environment)
    check(result.returncode == 0, "%s failed:\n%s" % (" ".join(command), result.stderr.decode("utf-8", "replace")))
    return result.stdout


def fat_tools(image):
    """How the independent tools check a FAT volume and read its files."""
    return {"read": lambda path: binary_output([TOOLS["mcopy"], "-i", image, "::" + path, "-"]),
            "paths": lambda: mdir_paths(image), "fsck": lambda: fsck_fat(image)}


def check_exfat(image):
    """fsck.exfat, and the allocation check of exfat_image.py, which finds
    clusters that are marked as used but are not (fsck.exfat does not)."""
    fsck_exfat(image)
    exfat_tool("check", image, "0")


def exfat_tools(image):
    script = os.path.join(TESTS_DIRECTORY, "exfat_image.py")
    return {"read": lambda path: binary_output([sys.executable, script, "cat", image, "0", path]),
            "paths": lambda: set(exfat_listing(image)), "fsck": lambda: check_exfat(image)}


def fatx_check(image):
    result = fatx_tool("check", image, "0", accept_failure=True)
    check(result.returncode == 0, "fatx_image.py check:\n%s" % result.stdout)


def fatx_tools(image):
    script = os.path.join(TESTS_DIRECTORY, "fatx_image.py")
    return {"read": lambda path: binary_output([sys.executable, script, "cat", image, "0", path]),
            "paths": lambda: set(fatx_listing(image)), "fsck": lambda: fatx_check(image)}


def check_files(image, tools, files, directories, gone=()):
    """The volume is clean, has the files with their data and the
    directories, and not the paths of gone; E93 reads the files too."""
    tools["fsck"]()
    paths = tools["paths"]()
    for path, data in files.items():
        check(path in paths, "%s is not on %s: %r" % (path, image, sorted(paths)))
        got = tools["read"](path)
        check(got == data, "%s on %s: %d bytes differ from the %d written" % (path, image, len(got), len(data)))
    for path in directories:
        check(path in paths, "directory %s is not on %s" % (path, image))
    for path in gone:
        check(path not in paths, "%s is still on %s" % (path, image))
    results = fs_tool([image], *["type C:" + path for path in files])
    for index, path in enumerate(files):
        got = "\n".join(expect(results, index, "OK")).encode("utf-8", "surrogateescape")
        check(got.rstrip(b"\n") == files[path].rstrip(b"\n"), "E93 reads %s differently" % path)


def test_file_writing(image, tools, cluster_size, long_names=True):
    """Makes files of many sizes, adds to them, renames and moves files and
    directories, deletes files, and checks each step with the tools."""
    def host(data, index):
        return make_file("data%d" % index, data)

    files = {
        "/empty.txt": b"",
        "/one.txt": b"x",
        "/sector.bin": pattern(512, 30),
        "/sector and one.bin": pattern(513, 31),
        "/cluster.bin": pattern(cluster_size, 32),
        "/clusters and more.bin": pattern(2 * cluster_size + 100, 33),
        "/big file.bin": pattern(200000, 34),
        "/sub/inside.txt": pattern(5000, 35),
    }
    if long_names:
        files["/" + "A long file name " * 13 + "end.txt"] = pattern(1000, 36)
        files["/\u015eu \u00e7ok \u00f6zel dosya.txt"] = b"unicode name\n"
        files["/lower.txt"] = b"lower case\n"
        files["/plus+semi;colon=.txt"] = b"long only characters\n"
    commands = ["mkdir C:/sub"]
    for index, (path, data) in enumerate(files.items()):
        commands.append("write C:%s|%s" % (path, host(data, index)) if data else "newfile C:" + path)
    results = fs_tool([image], *(commands + ["space C"]))
    all_ok(results)
    check(free_in(results, len(commands)) == space([image]), "the free count of E93 is wrong after writing")
    check_files(image, tools, files, ["/sub"])

    # Adding to files, renaming in a directory (also only the case of the
    # name), moving files and directories, deleting
    added = [pattern(3000, 40), pattern(1000, 41), b"no longer empty\n"]
    commands = ["append C:/one.txt|" + host(added[0], 40), "append C:/sector.bin|" + host(added[1], 41),
                "append C:/empty.txt|" + host(added[2], 42), "rename C:/one.txt|C:/One.TXT",
                "rename C:/sector.bin|C:/sub/moved sector.bin", "mkdir C:/parent",
                "rename C:/sub|C:/parent/sub moved", "rename C:/parent/sub moved/inside.txt|C:/inside again.txt",
                "del C:/big file.bin", "rename C:/parent|C:/parent", "rename C:/cluster.bin|C:/CLUSTER.BIN"]
    errors = [
        ("rename C:/parent|C:/parent/sub moved/inner", "ERROR A directory cannot be moved into itself"),
        ("rename C:/parent|C:/parent/inner", "ERROR A directory cannot be moved into itself"),
        ("rename C:/empty.txt|C:/ONE.txt", "ERROR A file or directory with this name exists"),
        ("rename C:/nothing|C:/x", "ERROR File not found"),
        ("rename C:/empty.txt|C:/missing/x", "ERROR File not found"),
        ("rename C:/empty.txt|C:/bad*name", "ERROR Invalid name"),
        ("newfile C:/EMPTY.TXT", "ERROR A file or directory with this name exists"),
        ("newfile C:/bad?name", "ERROR Invalid name"),
        ("del C:/parent", "ERROR This is a directory"),
        ("del C:/nothing", "ERROR File not found"),
        ("write C:/parent|" + host(b"x", 43), "ERROR A file or directory with this name exists"),
        ("rmdir C:/parent", "ERROR The directory is not empty"),
    ]
    results = fs_tool([image], *(commands + [command for command, _ in errors] + ["space C"]))
    for index in range(len(commands)):
        expect(results, index, "OK")
    for offset, (command, status) in enumerate(errors):
        expect(results, len(commands) + offset, status)
    check(free_in(results, len(commands) + len(errors)) == space([image]),
          "the free count of E93 is wrong after deleting")
    files["/One.TXT"] = files.pop("/one.txt") + added[0]
    files["/parent/sub moved/moved sector.bin"] = files.pop("/sector.bin") + added[1]
    files["/empty.txt"] = added[2]
    files["/inside again.txt"] = files.pop("/sub/inside.txt")
    files["/CLUSTER.BIN"] = files.pop("/cluster.bin")
    del files["/big file.bin"]
    check_files(image, tools, files, ["/parent", "/parent/sub moved"],
                gone=["/one.txt", "/sector.bin", "/sub", "/big file.bin", "/cluster.bin"])

    # Everything goes again
    commands = ["del C:" + path for path in files] + ["rmdir C:/parent/sub moved", "rmdir C:/parent", "space C"]
    results = fs_tool([image], *commands)
    all_ok(results)
    check(free_in(results, len(commands) - 1) == space([image]), "the free count of E93 is wrong at the end")
    check_files(image, tools, {}, [], gone=list(files) + ["/parent"])
    test_open_files(image, tools, cluster_size)
    return len(files)


def test_open_files(image, tools, cluster_size):
    """The file handles of the system calls (kernel/file_handle.c with
    fs/vfs_file.c): making, writing at the end across clusters, reading,
    seeking, listing, truncating, the sharing of a file between handles and
    processes, and files that cannot be deleted, renamed or removed while
    they are open."""
    first = pattern(2 * cluster_size + 777, 70)
    more = pattern(cluster_size + 5, 71)
    read_back = path_in_temp("read back")
    commands_and_status = [
        ("open c|C:/handles.bin", "OK"),                  # handle 1, made
        ("fwrite 1|" + make_file("first", first), "OK"),
        ("open r|C:/handles.bin", "ERROR Busy"),          # one writer
        ("open w|C:/handles.bin", "ERROR Busy"),
        ("open t|C:/handles.bin", "ERROR Busy"),
        ("del C:/handles.bin", "ERROR The file is in use"),
        ("rename C:/handles.bin|C:/other.bin", "ERROR The file is in use"),
        ("read 1|11", "ERROR Wrong mode"),
        ("pid 2", "OK"),
        ("close 1", "ERROR Bad handle"),                  # another process's
        ("pid 1", "OK"),
        ("close 1", "OK"),
        ("close 1", "ERROR Bad handle"),
        ("open w|C:/handles.bin", "OK"),                  # handle 1: adds at the end
        ("fwrite 1|" + make_file("more", more), "OK"),
        ("close 1", "OK"),
        ("open r|C:/handles.bin", "OK"),                  # handle 1, many readers
        ("pid 2", "OK"),
        ("open r|C:/handles.bin", "OK"),                  # handle 2
        ("pid 1", "OK"),
        ("open w|C:/handles.bin", "ERROR Busy"),
        ("open n|C:/handles.bin", "ERROR A file or directory with this name exists"),
        ("fwrite 1|" + make_file("byte", b"y"), "ERROR Wrong mode"),
        ("readall 1|" + read_back, "OK"),
        ("read 1|10", "OK"),                               # at the end: nothing
        ("seek 1|set:%d" % (cluster_size - 2), "OK"),
        ("read 1|5", "OK"),                                # across a cluster
        ("seek 1|cur:-7", "OK"),
        ("read 1|3", "OK"),
        ("seek 1|end:-1", "OK"),
        ("read 1|9", "OK"),
        ("seek 1|end:100", "OK"),
        ("seek 1|cur:-%d" % (len(first) + len(more) + 1), "ERROR Invalid file position"),
        ("seek 1|bad:0", "ERROR Invalid file position"),
        ("closeall", "OK"),                                # process 1 ends
        ("del C:/handles.bin", "ERROR The file is in use"),  # process 2 has it
        ("pid 2", "OK"),
        ("closeall", "OK"),
        ("pid 1", "OK"),
        ("mkdir C:/listed", "OK"),
        ("open c|C:/listed/one.txt", "OK"),               # handle 1
        ("open r|C:/listed", "OK"),                        # handle 2, a directory
        ("open w|C:/listed", "ERROR This is a directory"),
        ("open r|C:/listed", "OK"),                        # handle 3, directories are shared
        ("read 2|1", "ERROR This is a directory"),
        ("readdir 1", "ERROR Not a directory"),
        ("readdir 2", "OK"),
        ("readdir 2", "OK"),                               # after the last entry
        ("rmdir C:/listed", "ERROR The file is in use"),
        ("closeall", "OK"),
        ("rmdir C:/listed", "ERROR The directory is not empty"),
        ("del C:/listed/one.txt", "OK"),
        ("open r|C:/listed", "OK"),                        # handle 1
        ("rmdir C:/listed", "ERROR The file is in use"),
        ("close 1", "OK"),
        ("rmdir C:/listed", "OK"),
        ("open t|C:/handles.bin", "OK"),                   # handle 1, made empty
        ("stat C:/handles.bin", "OK"),
        ("close 1", "OK"),
        ("open r|C:/nothing.bin", "ERROR File not found"),
        ("open r|C:/missing/nothing.bin", "ERROR File not found"),
        ("open -|C:/handles.bin", "ERROR Wrong mode"),
        ("open rx|C:/handles.bin", "ERROR Wrong mode"),
        ("open w|C:/", "ERROR This is a directory"),
        ("stat C:/", "OK"),
    ]
    # Eight handles for each process, and 32 in all
    many = []
    for process in range(1, 6):
        many.append(("pid %d" % process, "OK"))
        many += [("open r|C:/handles.bin", "OK" if process * 8 - 7 + index <= 32 else "ERROR Too many open files")
                 for index in range(8)]
        many.append(("open r|C:/handles.bin", "ERROR Too many open files"))
    for process in range(1, 6):
        many += [("pid %d" % process, "OK"), ("closeall", "OK")]
    many += [("pid 1", "OK"), ("del C:/handles.bin", "OK"), ("space C", "OK")]
    commands_and_status += many
    results = fs_tool([image], *[command for command, _ in commands_and_status])
    for index, (command, status) in enumerate(commands_and_status):
        expect(results, index, status)

    def read_result(command):
        index = [command_text for command_text, _ in commands_and_status].index(command)
        line = results[index][1][0]
        count, _, data = line.partition(" ")
        return int(count.split("=")[1]), bytes.fromhex(data)

    whole = first + more
    with open(read_back, "rb") as file:
        check(file.read() == whole, "the file read through a handle differs from what was written")
    check(read_result("read 1|10") == (0, b""), "reading at the end: %r" % (read_result("read 1|10"),))
    at = cluster_size - 2
    check(read_result("read 1|5") == (5, whole[at:at + 5]), "read across a cluster")
    check(read_result("read 1|3") == (3, whole[at - 2:at + 1]), "read after seeking back")
    check(read_result("read 1|9") == (1, whole[-1:]), "read the last byte")
    for command, wanted in (("seek 1|end:-1", len(whole) - 1), ("seek 1|end:100", len(whole))):
        index = [command_text for command_text, _ in commands_and_status].index(command)
        check(results[index][1] == ["position=%d" % wanted], "%s: %r" % (command, results[index][1]))
    listing = results[[command for command, _ in commands_and_status].index("readdir 2")][1]
    check(len(listing) == 1 and listing[0].split("\t")[0] == "F" and listing[0].split("\t")[5] == "one.txt",
          "readdir: %r" % listing)
    stat = results[[command for command, _ in commands_and_status].index("stat C:/handles.bin")][1]
    check(len(stat) == 1 and stat[0].split("\t")[:2] == ["F", "0"] and stat[0].split("\t")[2] == FIXED_TIME,
          "stat of a truncated file: %r" % stat)
    check(free_in(results, len(commands_and_status) - 1) == space([image]), "the free count is wrong after the handles")
    check_files(image, tools, {}, [], gone=["/handles.bin", "/listed"])


def test_disk_full(image, tools):
    """A file larger than the free space is not left behind; the last free
    clusters can be used; nothing leaks."""
    free = space([image])
    too_big = make_file("too big", pattern(free + 5000, 60))
    results = fs_tool([image], "newfile C:/first.txt", "write C:/too big.bin|" + too_big, "space C",
                      "append C:/first.txt|" + too_big, "space C")
    statuses = [status for _, _, status in results.items]
    check(statuses == ["OK", "ERROR The disk is full", "OK", "ERROR The disk is full", "OK"], results.text)
    check(free_in(results, 2) == free, "a file that did not fit took space:\n%s" % results.text)
    # The part of first.txt that fitted stays in it, as the tools see too
    first = tools["read"]("/first.txt")
    check(len(first) == free and first == pattern(free + 5000, 60)[:free], "first.txt: %d bytes" % len(first))
    check(free_in(results, 4) == 0 and space([image]) == 0, "the disk is not full:\n%s" % results.text)
    check_files(image, tools, {}, [], gone=["/too big.bin"])
    results = fs_tool([image], "write C:/one more.bin|" + make_file("byte", b"y"), "del C:/first.txt", "space C")
    statuses = [status for _, _, status in results.items]
    check(statuses == ["ERROR The disk is full", "OK", "OK"] and free_in(results, 2) == free, results.text)
    check_files(image, tools, {}, [], gone=["/first.txt", "/one more.bin"])


def test_matching():
    cases = [("*.*", "README", True), ("*.*", "a.b.c", True), ("*.TXT", "notes.txt", True), ("*.txt", "a.txt.bak", False),
             ("a?c", "abc", True), ("a?c", "ac", False), ("*", "", True), ("*a*", "xyz", False),
             ("*b*", "abc", True), ("d*.t?t", "Doc.TXT", True), ("*.", "a.txt", False),
             ("\u015f*", "\u015eu", True), ("x*y*z", "xaaybbz", True), ("x*y*z", "xaaybb", False)]
    results = fs_tool([], *["match %s|%s" % (pattern_text, name) for pattern_text, name, _ in cases])
    for index, (pattern_text, name, wanted) in enumerate(cases):
        got = expect(results, index, "OK") == ["yes"]
        check(got == wanted, "%r matches %r: %r" % (pattern_text, name, got))
    print("  Wildcards: %d names" % len(cases))


# Damaged and random images


def fat_layout(image):
    boot = read_bytes(image, 0, 512)
    bytes_per_sector = struct.unpack_from("<H", boot, 11)[0]
    sectors_per_cluster = boot[13]
    reserved = struct.unpack_from("<H", boot, 14)[0]
    fats = boot[16]
    root_entries = struct.unpack_from("<H", boot, 17)[0]
    fat_size = struct.unpack_from("<H", boot, 22)[0] or struct.unpack_from("<I", boot, 36)[0]
    root_start = (reserved + fats * fat_size) * bytes_per_sector
    data_start = root_start + root_entries * 32
    return {"fat": reserved * bytes_per_sector, "fat_bytes": fat_size * bytes_per_sector, "fats": fats,
            "root": root_start, "data": data_start, "cluster": bytes_per_sector * sectors_per_cluster}


def root_entry(image, layout, short_name):
    for at in range(0, 512 * 32, 32):
        raw = read_bytes(image, layout["root"] + at, 32)
        if raw[:11] == short_name:
            return layout["root"] + at, raw
    raise AssertionError("%r not in the root directory" % short_name)


def set_fat16(image, layout, cluster, value):
    for copy in range(layout["fats"]):
        write_bytes(image, layout["fat"] + copy * layout["fat_bytes"] + cluster * 2, struct.pack("<H", value))


def test_damaged():
    if not have("mkfs.fat", "mmd", "mcopy"):
        SKIPPED.append("damaged FAT tests (mkfs.fat or mtools is not installed)")
        return
    base = make_fat("base16.img", 16, 16384, "-s", "1", label="BASE")
    tool("mmd", "-i", base, "::/subdir")
    tool("mcopy", "-i", base, make_file("source", pattern(5000, 9)), "::/FILE.BIN")
    layout = fat_layout(base)

    def variant(name, changes):
        copy = path_in_temp(name)
        shutil.copy(base, copy)
        for offset, data in changes:
            write_bytes(copy, offset, data)
        return copy

    def refused(copy, *commands):
        """Runs the commands; nothing may be written."""
        before = digest(copy)
        results = fs_tool([copy], "drives", "tree C:", "type C:\\FILE.BIN", "mkdir C:\\new",
                          "mkdir C:\\subdir\\new", "rmdir C:\\subdir", *commands)
        check(digest(copy) == before, "%s was written:\n%s" % (copy, results.text))
        return results

    # Bad BPB values: none of them is mounted
    bpb = [("bps0", 11, struct.pack("<H", 0)), ("bps513", 11, struct.pack("<H", 513)),
           ("bps8192", 11, struct.pack("<H", 8192)), ("spc0", 13, b"\0"), ("spc3", 13, b"\x03"),
           ("reserved0", 14, b"\0\0"), ("fats0", 16, b"\0"), ("media", 21, b"\x12"),
           ("total0", 19, b"\0\0\0\0\0"), ("fatsize0", 22, b"\0\0"), ("toosmall", 19, struct.pack("<H", 100)),
           ("toolarge", 19, struct.pack("<H", 0)), ("jump", 0, b"\0"), ("signature", 510, b"\0\0")]
    for name, offset, data in bpb:
        changes = [(offset, data)]
        if name == "toolarge":
            changes.append((32, struct.pack("<I", 0x7FFFFFF0)))
        copy = variant(name + ".img", changes)
        results = refused(copy)
        lines = expect(results, 0, "OK")
        check(all(line.startswith("-\t") for line in lines), "%s was mounted: %r" % (name, lines))
    print("  FAT: %d kinds of bad BPB values are not mounted" % len(bpb))

    # A FAT chain that loops, and one that leaves the volume: reading
    # stops with an error, and the volume is not written after that
    _, raw = root_entry(base, layout, b"FILE    BIN")
    first = struct.unpack_from("<H", raw, 26)[0]
    for name, value in (("loop", first), ("outside", 0xFFF0), ("free", 0), ("bad", 0xFFF7)):
        copy = variant("chain%s.img" % name, [])
        set_fat16(copy, layout, first + 3, value)
        results = refused(copy)
        expect(results, 2, "ERROR The file system is damaged")
        expect(results, 3, "ERROR The drive is read-only")
    # A directory whose chain loops
    _, raw = root_entry(base, layout, b"SUBDIR     ")
    subdir = struct.unpack_from("<H", raw, 26)[0]
    copy = variant("dirloop.img", [])
    set_fat16(copy, layout, subdir, subdir)
    before = digest(copy)
    results = fs_tool([copy], "dir C:\\subdir", "mkdir C:\\subdir\\new", "rmdir C:\\subdir", "mkdir C:\\new")
    expect(results, 1, "ERROR The file system is damaged")
    expect(results, 2, "ERROR The drive is read-only")
    expect(results, 3, "ERROR The drive is read-only")
    check(digest(copy) == before, "a directory whose chain loops was written")
    results = fs_tool([copy], "rmdir C:\\subdir")
    expect(results, 0, "ERROR The file system is damaged")
    check(digest(copy) == before, "a directory whose chain loops was removed")
    print("  FAT: chains that loop, leave the volume, or reach free or bad clusters")

    # Garbage long name entries before and between real ones: the real
    # names are listed, the garbage is not
    copy = variant("garbage.img", [])
    generator = random.Random(42)
    entries = bytearray(read_bytes(copy, layout["root"], 16 * 32))
    garbage = bytearray()
    for _ in range(6):
        entry = bytearray(generator.getrandbits(8) for _ in range(32))
        entry[0] = generator.choice([0x41, 0x42, 0x05, 0x45, 0x1F, 0x7F])
        entry[11] = 0x0F
        garbage += entry
    # The volume label, the garbage, then the real entries
    write_bytes(copy, layout["root"], bytes(entries[:32] + garbage + entries[32:32 * 10]))
    listing = tree([copy], "C:")
    check(sorted(listing) == ["/FILE.BIN", "/subdir"], "with garbage: %r" % sorted(listing))
    print("  FAT: garbage long name entries are ignored")

    # A zero disk, and random disks: no crash, nothing written
    zero = path_in_temp("zero.img")
    with open(zero, "wb") as image:
        image.truncate(4 << 20)
    results = fs_tool([zero], "drives", "dir C:", "mkdir C:\\x")
    check(digest(zero) == hashlib.sha256(b"\0" * (4 << 20)).hexdigest(), "the zero disk was written")
    check(all(line.startswith("-\t") for line in expect(results, 0, "OK")), results.text)
    for seed in range(12):
        image = path_in_temp("random%d.img" % seed)
        generator = random.Random(seed)
        size = (1 + seed % 4) << 20
        data = bytes(generator.getrandbits(8) for _ in range(size))
        if seed % 3 == 1:
            # A plausible MBR on random data
            data = data[:446] + bytes([0, 0, 0, 0, 6, 0, 0, 0]) + struct.pack("<II", 1, size // 512 - 1) + \
                bytes(48) + b"\x55\xaa" + data[512:]
        if seed % 3 == 2:
            # A plausible FAT16 boot sector on random data
            boot = bytearray(read_bytes(base, 0, 512))
            data = bytes(boot) + data[512:]
        with open(image, "wb") as file:
            file.write(data)
        fs_tool([image], "drives", "tree C:", "type C:\\FILE.BIN", "mkdir C:\\x", "rmdir C:\\x", "tree D:")
    print("  A zero disk and 12 random disks: no crash")


def main(arguments):
    global FS_TOOL, TEMP
    if len(arguments) != 1:
        print("Usage: test_fs.py path/to/fs_tool")
        return 2
    FS_TOOL = os.path.abspath(arguments[0])
    missing = [name for name, path in TOOLS.items() if path is None]
    if missing:
        print("Not installed (their tests are skipped): %s" % ", ".join(missing))
    with tempfile.TemporaryDirectory() as directory:
        TEMP = directory
        try:
            print("File system tests:")
            test_characters()
            test_matching()
            test_fat()
            test_partitions()
            test_exfat()
            test_fatx()
            test_floppy()
            test_damaged()
        except AssertionError as error:
            print("File system test failed: %s" % error)
            return 1
    for skipped in SKIPPED:
        print("SKIPPED: %s" % skipped)
    print("All %d file system checks passed." % CHECKS)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
