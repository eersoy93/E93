#!/usr/bin/env python3
# DESCRIPTION: E93 CD-ROM File System Tests
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.

# Tests of the ISO 9660, Rock Ridge, Joliet and UDF code (src/fs/), which
# fs_tool runs on the host with disc images as CD-ROM drives. The ISO 9660
# images are made with genisoimage and xorriso; the UDF 1.02 image of
# genisoimage too, and the other UDF revisions with udf_image.py.
#
# Usage: test_cd.py path/to/fs_tool

import os
import random
import shutil
import subprocess
import sys
import tempfile

import test_fs
import udf_image
from test_fs import all_ok, check, expect, fs_tool, pattern

SKIPPED = []

UNICODE_NAME = "T\u00fcrk\u00e7e \u011f\u015f\u0131\u0130.txt"
LONG_NAME = "A long file name " + "x" * 180 + ".text"
DEEP = "one/two/three/four/five/six/seven/eight/nine/ten"


def listing(cd, path="D:/"):
    """{name: (kind, size, time)} of a directory; kind is D, F or L."""
    results = fs_tool([], "dir " + path, cds=[cd])
    entries = {}
    for line in expect(results, 0, "OK"):
        kind, size, time, _, name = line.split("\t")
        entries[name.rsplit("/", 1)[-1]] = (kind, int(size), time)
    return entries


def info(cd):
    results = fs_tool([], "cdinfo", cds=[cd])
    return "\n".join(expect(results, 0, "OK"))


def label_and_type(cd):
    row = test_fs.drives([], cds=[cd])[0]
    return row["letter"], row["fs"], row["label"]


def read_file(cd, path):
    results = fs_tool([], "type " + path, cds=[cd])
    return "\n".join(expect(results, 0, "OK"))


def check_file(cd, path, data):
    text = data.decode("utf-8")
    got = read_file(cd, path)
    # fs_tool ends the output with a newline of its own
    check(got == text or got + "\n" == text, "%s of %s: %d characters, not %d" % (path, cd, len(got), len(text)))


def check_error(cd, command, message):
    results = fs_tool([], command, cds=[cd])
    expect(results, 0, "ERROR " + message)


def write_tree(root, tree):
    os.makedirs(root, exist_ok=True)
    for name, value in tree.items():
        path = os.path.join(root, name)
        if isinstance(value, dict):
            write_tree(path, value)
        elif isinstance(value, udf_image.Link):
            os.symlink(value.target, path)
        else:
            with open(path, "wb") as file:
                file.write(value)


def make_iso(tool, name, source, *options):
    path = test_fs.path_in_temp(name)
    command = [tool] if tool != "xorriso" else ["xorriso", "-as", "mkisofs"]
    result = subprocess.run(command + ["-quiet", "-V", "E93TEST"] + list(options) + ["-o", path, source],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    check(result.returncode == 0, "%s %s failed:\n%s" % (tool, " ".join(options), result.stdout))
    return path


def deep_tree(data):
    tree = data
    for part in reversed(DEEP.split("/")):
        tree = {part: tree}
    return tree


def common_files():
    files = {
        "readme.txt": b"read me\n",
        "MixedCase.Name": b"mixed\n",
        "two words here.txt": b"two words\n",
        UNICODE_NAME: b"turkish\n",
        "big.bin": pattern(40000, 11),
        "empty": b"",
        "docs": {"inside.txt": b"inside docs\n"},
        # Enough entries for a directory of several sectors
        "many": {"file number %03d.txt" % i: b"%d\n" % i for i in range(120)},
    }
    files.update(deep_tree({"deepest.txt": b"deep down\n"}))
    return files


def check_common(cd, long_name):
    root = listing(cd)
    check(root["readme.txt"][:2] == ("F", 8), "readme.txt in %s: %r" % (cd, sorted(root)))
    check(root["MixedCase.Name"][0] == "F" and root["two words here.txt"][0] == "F", "names of %s" % cd)
    check(UNICODE_NAME in root and long_name in root, "long names of %s: %r" % (cd, sorted(root)))
    check(root["docs"][0] == "D", "docs of %s" % cd)

    check_file(cd, "D:/readme.txt", b"read me\n")
    check_file(cd, "d:\\README.TXT", b"read me\n")
    check_file(cd, "D:/" + UNICODE_NAME, b"turkish\n")
    check_file(cd, "D:/" + long_name, b"long\n")
    check_file(cd, "D:/big.bin", pattern(40000, 11))
    check_file(cd, "D:/empty", b"")
    check_file(cd, "D:/docs/inside.txt", b"inside docs\n")

    many = listing(cd, "D:/many")
    check(len(many) == 120 and "file number 119.txt" in many, "many of %s: %d" % (cd, len(many)))
    check_file(cd, "D:/many/file number 100.txt", b"100\n")

    check_file(cd, "D:/%s/deepest.txt" % DEEP, b"deep down\n")
    results = fs_tool([], "cd D:/" + DEEP, "type deepest.txt", "cd ..", "pwd", cds=[cd])
    all_ok(results)
    check(results[3][1] == ["D:\\" + DEEP.rsplit("/", 1)[0].replace("/", "\\")], results.text)

    check_error(cd, "type D:/missing", "File not found")
    check_error(cd, "mkdir D:/new", "The drive is read-only")


def check_links(cd):
    """The links of link_files(), followed as files and directories."""
    root = listing(cd)
    for name in ("to-readme", "to-docs", "absolute", "broken", "loop-a", "chain"):
        check(root[name][0] == "L", "%s of %s: %r" % (name, cd, root.get(name)))
    check_file(cd, "D:/to-readme", b"read me\n")
    check_file(cd, "D:/absolute", b"inside docs\n")
    check_file(cd, "D:/chain", b"read me\n")
    check_file(cd, "D:/to-docs/inside.txt", b"inside docs\n")
    check_file(cd, "D:/docs/up", b"read me\n")
    check_file(cd, "D:/to-deep/deepest.txt", b"deep down\n")
    # ".." in a target is the parent of the directory that the link is in,
    # also after directories that were moved
    check_file(cd, "D:/%s/back" % DEEP, b"read me\n")
    check_error(cd, "type D:/broken", "File not found")
    check_error(cd, "type D:/loop-a", "File not found")


def link_files():
    files = common_files()
    files["to-readme"] = udf_image.Link("readme.txt")
    files["to-docs"] = udf_image.Link("docs")
    files["absolute"] = udf_image.Link("/docs/inside.txt")
    files["chain"] = udf_image.Link("to-docs/up")
    files["broken"] = udf_image.Link("no/such/file")
    files["loop-a"] = udf_image.Link("loop-b")
    files["loop-b"] = udf_image.Link("loop-a")
    files["to-deep"] = udf_image.Link("./docs/../" + DEEP)
    files["docs"]["up"] = udf_image.Link("../readme.txt")
    deepest = files
    for part in DEEP.split("/"):
        deepest = deepest[part]
    deepest["back"] = udf_image.Link("../" * len(DEEP.split("/")) + "readme.txt")
    return files


def test_rock_ridge(tools):
    files = link_files()
    files[LONG_NAME] = b"long\n"
    # A name of 250 bytes, which goes into a continuation area
    files["n" * 246 + ".txt"] = b"very long\n"
    source = test_fs.path_in_temp("rock")
    write_tree(source, files)

    for tool in tools:
        cd = make_iso(tool, "rock-%s.iso" % tool, source, "-R")
        check(info(cd) == "iso=rockridge", info(cd))
        check(label_and_type(cd) == ("D", "ISO 9660", "E93TEST"), repr(label_and_type(cd)))
        check_common(cd, LONG_NAME)
        check_file(cd, "D:/" + "n" * 246 + ".txt", b"very long\n")
        check_links(cd)
        # The directory that genisoimage moves deep ones to may be listed,
        # but not the moved ones in it
        root = listing(cd)
        if "rr_moved" in root:
            check(listing(cd, "D:/rr_moved") == {}, "moved directories are listed twice")
        print("  Rock Ridge (%s): long names, links and deep directories" % tool)

    # Rock Ridge is used rather than Joliet
    cd = make_iso(tools[0], "both.iso", source, "-R", "-J", "-joliet-long")
    check(info(cd) == "iso=rockridge", info(cd))
    check_file(cd, "D:/to-readme", b"read me\n")
    test_copy_from_cd(cd, "Rock Ridge")


def test_copy_from_cd(cd, kind):
    """Files are copied from the CD-ROM drive (D: after hard disk C:) to a
    FAT volume, which the host's tools check; the CD-ROM is not written."""
    if not test_fs.have("mkfs.fat", "fsck.fat", "mcopy", "mdir"):
        SKIPPED.append("copying from the CD-ROM (mkfs.fat or mtools is not installed)")
        return
    disk = test_fs.make_fat("copy.img", 16, 20000)
    files = {"/big.bin": pattern(40000, 11), "/inside.txt": b"inside docs\n", "/" + UNICODE_NAME: b"turkish\n",
             "/empty": b""}
    sources = {"/big.bin": "D:/big.bin", "/inside.txt": "D:/docs/inside.txt", "/" + UNICODE_NAME: "D:/" + UNICODE_NAME,
               "/empty": "d:\\EMPTY"}
    before = test_fs.digest(cd)
    results = fs_tool([disk], *["copy %s|C:%s" % (sources[path], path) for path in files],
                      "del D:/readme.txt", "newfile D:/new.txt", "rename D:/readme.txt|D:/renamed.txt",
                      "copy C:/big.bin|D:/big2.bin", "mkdir D:/new", cds=[cd])
    statuses = [status for _, _, status in results.items]
    check(statuses == ["OK"] * len(files) + ["ERROR The drive is read-only"] * 5, results.text)
    check(test_fs.digest(cd) == before, "the CD-ROM image was written")
    test_fs.check_files(disk, test_fs.fat_tools(disk), files, [])
    print("  %s: files copied from the CD-ROM to a FAT volume" % kind)

    # The file handles of the system calls: the CD-ROM is read, and writing
    # is refused when a file is opened, whether it is there or not
    read_back = test_fs.path_in_temp("read from the CD")
    commands_and_status = [("open w|D:/readme.txt", "ERROR The drive is read-only"),
                           ("open c|D:/new.txt", "ERROR The drive is read-only"),
                           ("open t|D:/big.bin", "ERROR The drive is read-only"),
                           ("open r|D:/big.bin", "OK"), ("open r|D:/big.bin", "OK"),
                           ("readall 1|" + read_back, "OK"), ("seek 2|set:39990", "OK"), ("read 2|20", "OK"),
                           ("del D:/big.bin", "ERROR The drive is read-only"),
                           ("open r|D:/docs", "OK"), ("readdir 3", "OK"), ("stat D:/docs/inside.txt", "OK")]
    results = fs_tool([], *[command for command, _ in commands_and_status], cds=[cd])
    for index, (_, status) in enumerate(commands_and_status):
        expect(results, index, status)
    with open(read_back, "rb") as file:
        check(file.read() == files["/big.bin"], "%s: the file read through a handle differs" % kind)
    check(results[7][1] == ["read=10 " + files["/big.bin"][39990:].hex()], results.text)
    check("inside.txt" in [line.split("\t")[5] for line in results[10][1]], results.text)
    check(results[11][1][0].split("\t")[:2] == ["F", "12"], results.text)
    check(test_fs.digest(cd) == before, "the CD-ROM image was written")
    print("  %s: files read through handles; writing refused" % kind)


def test_joliet(tools):
    files = common_files()
    long_name = "A Joliet name " + "y" * 85 + ".txt"   # 103 characters
    files[long_name] = b"long\n"
    source = test_fs.path_in_temp("joliet")
    write_tree(source, files)

    for tool in tools:
        options = ["-J", "-joliet-long"]
        if tool == "genisoimage":
            options += ["-input-charset", "utf-8", "-D"]
        else:
            # xorriso adds Rock Ridge unless it is told not to
            options += ["--norock"]
        cd = make_iso(tool, "joliet-%s.iso" % tool, source, *options)
        check(info(cd) == "iso=joliet", info(cd))
        check(label_and_type(cd) == ("D", "ISO 9660", "E93TEST"), repr(label_and_type(cd)))
        check_common(cd, long_name)
        print("  Joliet (%s): names of up to 103 characters" % tool)


def test_plain():
    source = test_fs.path_in_temp("plain")
    long_name = "a" * 150 + ".data"
    write_tree(source, {"readme.txt": b"read me\n", long_name: b"long\n", "dir": {"x.y": b"x\n"}})

    cd = make_iso("genisoimage", "level4.iso", source, "-iso-level", "4")
    check(info(cd) == "iso=plain", info(cd))
    check(long_name in listing(cd), "level 4: %r" % sorted(listing(cd)))
    check_file(cd, "D:/" + long_name, b"long\n")

    cd = make_iso("genisoimage", "level1.iso", source)
    check(info(cd) == "iso=plain" and "README.TXT" in listing(cd), "level 1: %r" % sorted(listing(cd)))
    check_file(cd, "D:/dir/x.y", b"x\n")
    print("  ISO 9660 without extensions: levels 1 and 4")


def test_genisoimage_udf():
    files = common_files()
    long_name = "A UDF name " + "z" * 180 + ".txt"
    files[long_name] = b"long\n"
    source = test_fs.path_in_temp("udf102")
    write_tree(source, files)

    # -D: without it genisoimage leaves the deep directories out of both
    # file systems
    cd = make_iso("genisoimage", "genudf.iso", source, "-udf", "-D", "-input-charset", "utf-8")
    check(info(cd) == "udf=0102 iso=yes", info(cd))
    check(label_and_type(cd)[1:] == ("UDF", "E93TEST"), repr(label_and_type(cd)))
    check_common(cd, long_name)
    print("  UDF 1.02 bridge disc of genisoimage")


def udf_tree():
    files = link_files()
    long_latin = "u" * 250 + ".txt"                       # 254 characters of 8 bits
    long_wide = "\u015f" * 123 + ".txt"                   # 127 characters of 16 bits
    files[long_latin] = b"long\n"
    files[long_wide] = b"wide\n"
    files["embedded.txt"] = udf_image.File(b"inside the entry\n", embedded=True)
    files["pieces.bin"] = udf_image.File(pattern(30000, 21), extents=5)
    files["chain.bin"] = udf_image.File(pattern(20000, 22), extents=4, chain=True)
    files["long-ads.bin"] = udf_image.File(pattern(9000, 23), extents=3, long_ads=True)
    files["sparse.bin"] = udf_image.File(pattern(4096, 24) + bytes(5000), sparse=3)
    files["replaced.txt"] = udf_image.File(b"the newer entry\n", replaced=True)
    files["hidden.txt"] = udf_image.File(b"hidden\n", hidden=True)
    return files, long_latin, long_wide


def test_udf_variant(name, revision, kind, **options):
    files, long_latin, long_wide = udf_tree()
    cd = test_fs.path_in_temp(name + ".udf")
    udf_image.make(cd, revision, files, kind=kind, label="E93 " + name, **options)

    check(info(cd) == "udf=%04X iso=no" % revision, "%s: %s" % (name, info(cd)))
    check(label_and_type(cd) == ("D", "UDF", "E93 " + name), repr(label_and_type(cd)))
    check_common(cd, long_latin)
    check_links(cd)

    root = listing(cd)
    check("deleted" not in root, "a deleted entry is listed")
    check(root["readme.txt"][2] == "2026-11-29 12:34:56", root["readme.txt"][2])
    check(root["sparse.bin"][1] == 9096, "sparse.bin: %d" % root["sparse.bin"][1])
    check_file(cd, "D:/" + long_wide, b"wide\n")
    check_file(cd, "D:/embedded.txt", b"inside the entry\n")
    check_file(cd, "D:/pieces.bin", pattern(30000, 21))
    check_file(cd, "D:/chain.bin", pattern(20000, 22))
    check_file(cd, "D:/long-ads.bin", pattern(9000, 23))
    check_file(cd, "D:/sparse.bin", pattern(4096, 24) + bytes(5000))
    check_file(cd, "D:/replaced.txt", b"the newer entry\n")
    check_file(cd, "D:/hidden.txt", b"hidden\n")
    print("  UDF %s" % name)
    return cd


def test_udf():
    cd = test_udf_variant("1.02 physical", 0x0102, "physical")
    test_copy_from_cd(cd, "UDF 1.02")
    test_udf_variant("1.50 virtual", 0x0150, "virtual")
    test_udf_variant("1.50 sparable", 0x0150, "sparable")
    test_udf_variant("2.00 virtual", 0x0200, "virtual", vat_tail=40)
    test_udf_variant("2.01 physical", 0x0201, "physical", damage_main=True)
    test_udf_variant("2.50 metadata", 0x0250, "metadata")
    test_udf_variant("2.60 virtual", 0x0260, "virtual", vat_tail=0)


def test_damaged():
    """Discs with random bytes in them must not crash the reader."""
    files = udf_tree()[0]
    base = test_fs.path_in_temp("base.udf")
    images = []
    for kind, revision in (("physical", 0x0201), ("virtual", 0x0250), ("sparable", 0x0201), ("metadata", 0x0260)):
        udf_image.make(base, revision, files, kind=kind)
        with open(base, "rb") as image:
            images.append(image.read())

    source = test_fs.path_in_temp("damaged-source")
    write_tree(source, link_files())
    with open(make_iso("genisoimage", "base.iso", source, "-R", "-J"), "rb") as image:
        images.append(image.read())

    generator = random.Random(93)
    path = test_fs.path_in_temp("damaged.img")
    runs = 0
    for data in images:
        used = [sector for sector in range(16, len(data) // 2048)
                if data[sector * 2048:(sector + 1) * 2048].count(0) != 2048]
        for _ in range(60):
            broken = bytearray(data)
            for _ in range(generator.choice((1, 3, 10, 40))):
                at = generator.choice(used) * 2048 + generator.choice((generator.randrange(64),
                                                                       generator.randrange(512),
                                                                       generator.randrange(2048)))
                broken[at] = generator.randrange(256)
                # A tag checksum that still fits, so the damage gets past it
                start = at - at % 2048
                broken[start + 4] = (sum(broken[start:start + 16]) - broken[start + 4]) & 0xFF
            with open(path, "wb") as image:
                image.write(broken)
            # fs_tool exits with 0 unless it crashes; a hang times out
            fs_tool([], "tree D:/", "type D:/big.bin", "type D:/to-deep/deepest.txt", cds=[path])
            runs += 1
    print("  %d damaged discs: no crash" % runs)


def main(arguments):
    if len(arguments) != 1:
        print("Usage: test_cd.py path/to/fs_tool")
        return 2
    test_fs.FS_TOOL = os.path.abspath(arguments[0])
    tools = [tool for tool in ("genisoimage", "xorriso") if shutil.which(tool)]
    with tempfile.TemporaryDirectory() as directory:
        test_fs.TEMP = directory
        try:
            print("CD-ROM file system tests:")
            test_udf()
            if "genisoimage" in tools:
                test_genisoimage_udf()
                test_plain()
                test_damaged()
            else:
                SKIPPED.append("UDF 1.02 bridge, plain ISO 9660 and damaged disc tests (genisoimage is missing)")
            if tools:
                test_rock_ridge(tools)
                test_joliet(tools)
            else:
                SKIPPED.append("Rock Ridge and Joliet tests (genisoimage and xorriso are missing)")
        except AssertionError as error:
            print("CD-ROM file system test failed: %s" % str(error)[:4000])
            return 1
    for skipped in SKIPPED:
        print("SKIPPED: %s" % skipped)
    print("All %d CD-ROM file system checks passed." % test_fs.CHECKS)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
