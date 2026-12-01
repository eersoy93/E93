#!/usr/bin/env python3
# DESCRIPTION: E93 FATX and XTAF Image Maker and Checker
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.
#
# There are no standard tools for FATX, the file system of the original
# Xbox, so the tests use this one: it makes FATX volumes, puts directories
# and files on them, lists them and checks them. It is written from the
# description of the format (see src/fs/fatx.c and README.md), not from
# E93's C code, and works differently: it loads the whole FAT into a list
# and walks the tree recursively, so it is a check of the C driver.
#
# XTAF, the FATX of the Xbox 360, has big-endian numbers, the first cluster
# of its root directory in the superblock, the date before the time in its
# time stamps and years from 1980.
#
# Usage:
#   fatx_image.py mkxtaf IMAGE SIZE [OFFSET [SECTORS_PER_CLUSTER [ROOT]]]
#   fatx_image.py mkfs IMAGE SIZE [OFFSET [SECTORS_PER_CLUSTER]]
#   fatx_image.py mkdir IMAGE LOCATION PATH
#   fatx_image.py put IMAGE LOCATION PATH SOURCE_FILE
#   fatx_image.py ls IMAGE LOCATION
#   fatx_image.py cat IMAGE LOCATION PATH
#   fatx_image.py check IMAGE LOCATION
# Sizes and offsets are in bytes. A LOCATION is the offset of the volume,
# or OFFSET:SIZE when the volume does not go on to the end of the image.
# check prints the problems it finds and exits with 1 if there are any.

import struct
import sys

SUPERBLOCK_SIZE = 4096
ENTRY_SIZE = 64
NAME_MAX = 42
DELETED = 0xE5
ATTRIBUTE_DIRECTORY = 0x10
INVALID_NAME_CHARACTERS = set('"*+,/:;<=>?\\|')


class FatxVolume:
    def __init__(self, path, offset):
        self.path = path
        self.offset = offset
        with open(path, "rb") as image:
            image.seek(offset)
            self.superblock = image.read(SUPERBLOCK_SIZE)
            image.seek(0, 2)
            image_size = image.tell()
        if self.superblock[:4] not in (b"FATX", b"XTAF"):
            raise ValueError("no FATX superblock at offset %d" % offset)
        self.set_kind(self.superblock[:4] == b"XTAF")
        self.volume_id, self.sectors_per_cluster = struct.unpack_from(self.order + "II", self.superblock, 4)
        if self.xtaf:
            self.root = struct.unpack_from(">I", self.superblock, 12)[0]
            self.fat_copies = 1
        else:
            self.root = 1
            self.fat_copies = struct.unpack_from("<H", self.superblock, 12)[0]
        self.cluster_size = self.sectors_per_cluster * 512
        self.size = image_size - offset if not hasattr(self, "size_hint") else self.size_hint
        self.layout()
        with open(path, "rb") as image:
            image.seek(offset + SUPERBLOCK_SIZE)
            raw = image.read(self.fat_size)
        fmt = "%s%d%s" % (self.order, len(raw) // self.entry_size, "H" if self.entry_size == 2 else "I")
        self.fat = list(struct.unpack(fmt, raw))

    def set_kind(self, xtaf):
        self.xtaf = xtaf
        self.order = ">" if xtaf else "<"

    def layout(self):
        all_clusters = self.size // self.cluster_size
        small = all_clusters + 1 < 0xFFF0 if self.xtaf else all_clusters < 65525
        self.entry_size = 2 if small else 4
        fat_bytes = (all_clusters + 1) * self.entry_size
        self.fat_size = -(-fat_bytes // 4096) * 4096
        self.data_offset = SUPERBLOCK_SIZE + self.fat_size
        self.clusters = (self.size - self.data_offset) // self.cluster_size
        self.end = 0xFFFF if self.entry_size == 2 else 0xFFFFFFFF
        self.end_min = 0xFFF8 if self.entry_size == 2 else 0xFFFFFFF8

    def cluster_offset(self, cluster):
        return self.offset + self.data_offset + (cluster - 1) * self.cluster_size

    def read_cluster(self, cluster):
        with open(self.path, "rb") as image:
            image.seek(self.cluster_offset(cluster))
            return image.read(self.cluster_size)

    def write_cluster(self, cluster, data):
        assert len(data) == self.cluster_size
        with open(self.path, "r+b") as image:
            image.seek(self.cluster_offset(cluster))
            image.write(data)

    def write_fat(self):
        fmt = "%s%d%s" % (self.order, len(self.fat), "H" if self.entry_size == 2 else "I")
        with open(self.path, "r+b") as image:
            image.seek(self.offset + SUPERBLOCK_SIZE)
            image.write(struct.pack(fmt, *self.fat))

    def chain(self, first):
        """The clusters of a chain; raises ValueError for a broken one."""
        clusters = []
        cluster = first
        while True:
            if not 1 <= cluster <= self.clusters:
                raise ValueError("chain from %d goes to cluster %d" % (first, cluster))
            if cluster in clusters:
                raise ValueError("chain from %d loops at %d" % (first, cluster))
            clusters.append(cluster)
            value = self.fat[cluster]
            if value >= self.end_min:
                return clusters
            cluster = value

    def entries(self, first):
        """The entries of a directory: (slot index, raw entry) until the end marker."""
        index = 0
        for cluster in self.chain(first):
            data = self.read_cluster(cluster)
            for at in range(0, self.cluster_size, ENTRY_SIZE):
                raw = data[at:at + ENTRY_SIZE]
                if raw[0] in (0x00, 0xFF):
                    return
                yield index, raw
                index += 1

    def tree(self, first=None, prefix=""):
        """{path: (is_directory, size, first_cluster)} of the whole volume."""
        first = self.root if first is None else first
        result = {}
        for _, raw in self.entries(first):
            if raw[0] == DELETED:
                continue
            name = raw[2:2 + raw[0]].decode("latin-1")
            is_directory = bool(raw[1] & ATTRIBUTE_DIRECTORY)
            first_cluster, size = struct.unpack_from(self.order + "II", raw, 44)
            path = prefix + "/" + name
            result[path] = (is_directory, 0 if is_directory else size, first_cluster)
            if is_directory:
                result.update(self.tree(first_cluster, path))
        return result

    def read_file(self, path):
        """The data of a file, as its entry and its chain give it."""
        parent_path, _, name = path.rstrip("/").rpartition("/")
        for _, raw in self.entries(self.find(parent_path)):
            if raw[0] != DELETED and raw[2:2 + raw[0]].decode("latin-1").lower() == name.lower():
                first_cluster, size = struct.unpack_from(self.order + "II", raw, 44)
                if size == 0:
                    return b""
                return b"".join(self.read_cluster(cluster) for cluster in self.chain(first_cluster))[:size]
        raise ValueError("%s not found" % path)

    def allocate(self):
        for cluster in range(1, self.clusters + 1):
            if self.fat[cluster] == 0:
                self.fat[cluster] = self.end
                return cluster
        raise ValueError("volume full")

    def find(self, path):
        """The first cluster of a directory path."""
        cluster = self.root
        for name in [part for part in path.split("/") if part]:
            for _, raw in self.entries(cluster):
                if raw[0] != DELETED and raw[2:2 + raw[0]].decode("latin-1").lower() == name.lower():
                    cluster = struct.unpack_from(self.order + "I", raw, 44)[0]
                    break
            else:
                raise ValueError("%s not found" % path)
        return cluster

    def add_entry(self, parent, name, attributes, first_cluster, size):
        assert 1 <= len(name) <= NAME_MAX
        entry = bytearray(b"\xff" * ENTRY_SIZE)
        entry[0] = len(name)
        entry[1] = attributes
        entry[2:2 + len(name)] = name.encode("ascii")
        # 2026-11-29 12:34:56 with years from 2000, or 1980 in XTAF
        date = ((2026 - (1980 if self.xtaf else 2000)) << 9) | (11 << 5) | 29
        time = (12 << 11) | (34 << 5) | (56 // 2)
        stamp = (date, time) if self.xtaf else (time, date)
        struct.pack_into(self.order + "IIHHHHHH", entry, 44, first_cluster, size, *(stamp * 3))
        clusters = self.chain(parent)
        for cluster in clusters:
            data = bytearray(self.read_cluster(cluster))
            for at in range(0, self.cluster_size, ENTRY_SIZE):
                if data[at] in (0x00, 0xFF, DELETED):
                    data[at:at + ENTRY_SIZE] = entry
                    self.write_cluster(cluster, bytes(data))
                    return
        new = self.allocate()
        self.fat[clusters[-1]] = new
        data = bytearray(b"\xff" * self.cluster_size)
        data[0:ENTRY_SIZE] = entry
        self.write_cluster(new, bytes(data))

    def mkdir(self, path):
        parent_path, _, name = path.rstrip("/").rpartition("/")
        parent = self.find(parent_path)
        cluster = self.allocate()
        self.write_cluster(cluster, b"\xff" * self.cluster_size)
        self.add_entry(parent, name, ATTRIBUTE_DIRECTORY, cluster, 0)
        self.write_fat()

    def put(self, path, data):
        parent_path, _, name = path.rstrip("/").rpartition("/")
        parent = self.find(parent_path)
        first = 0
        previous = None
        for at in range(0, len(data), self.cluster_size):
            cluster = self.allocate()
            if previous is None:
                first = cluster
            else:
                self.fat[previous] = cluster
            part = data[at:at + self.cluster_size]
            self.write_cluster(cluster, part + b"\0" * (self.cluster_size - len(part)))
            previous = cluster
        self.add_entry(parent, name, 0, first, len(data))
        self.write_fat()

    def check(self):
        """Returns the problems of the volume: broken or shared chains,
        lost clusters, bad entries, and directories without end markers
        in their last cluster that are followed by garbage."""
        problems = []
        owner = {}

        def claim(clusters, what):
            for cluster in clusters:
                if cluster in owner:
                    problems.append("cluster %d of %s is also in %s" % (cluster, what, owner[cluster]))
                owner[cluster] = what

        def walk(first, path, depth):
            if depth > 64:
                problems.append("%s is too deep" % path)
                return
            try:
                claim(self.chain(first), path or "/")
                entries = list(self.entries(first))
            except ValueError as error:
                problems.append("%s: %s" % (path or "/", error))
                return
            names = set()
            for _, raw in entries:
                if raw[0] == DELETED:
                    continue
                if not 1 <= raw[0] <= NAME_MAX:
                    problems.append("%s: entry with name length %d" % (path or "/", raw[0]))
                    continue
                name = raw[2:2 + raw[0]].decode("latin-1")
                if any(ord(c) < 0x20 or ord(c) > 0x7E or c in INVALID_NAME_CHARACTERS for c in name):
                    problems.append("%s: invalid name %r" % (path or "/", name))
                if any(b != 0xFF for b in raw[2 + raw[0]:2 + NAME_MAX]):
                    problems.append("%s/%s: name padding is not FFh" % (path, name))
                if name.lower() in names:
                    problems.append("%s: two entries named %r" % (path or "/", name))
                names.add(name.lower())
                first_cluster, size = struct.unpack_from(self.order + "II", raw, 44)
                if raw[1] & ATTRIBUTE_DIRECTORY:
                    walk(first_cluster, path + "/" + name, depth + 1)
                elif size > 0:
                    try:
                        clusters = self.chain(first_cluster)
                    except ValueError as error:
                        problems.append("%s/%s: %s" % (path, name, error))
                        continue
                    if len(clusters) != -(-size // self.cluster_size):
                        problems.append("%s/%s: %d clusters for %d bytes" % (path, name, len(clusters), size))
                    claim(clusters, path + "/" + name)

        if self.fat_copies != 1:
            problems.append("the superblock says %d FATs" % self.fat_copies)
        walk(self.root, "", 0)
        for cluster in range(1, self.clusters + 1):
            if self.fat[cluster] != 0 and cluster not in owner and self.fat[cluster] != (self.end_min - 1):
                problems.append("cluster %d is used but lost" % cluster)
        for cluster in range(self.clusters + 1, len(self.fat)):
            if self.fat[cluster] != 0:
                problems.append("FAT entry %d is past the last cluster" % cluster)
        return problems


def mkfs(path, size, offset=0, sectors_per_cluster=32, volume_id=0xE93E93, xtaf=False, root=1):
    """Makes an empty FATX or XTAF volume of size bytes at offset in the file."""
    with open(path, "r+b" if offset else "wb") as image:
        if not offset:
            image.truncate(size)
        superblock = bytearray(b"\xff" * SUPERBLOCK_SIZE)
        if xtaf:
            superblock[0:4] = b"XTAF"
            struct.pack_into(">III", superblock, 4, volume_id, sectors_per_cluster, root)
        else:
            superblock[0:4] = b"FATX"
            struct.pack_into("<IIH", superblock, 4, volume_id, sectors_per_cluster, 1)
            struct.pack_into("<I", superblock, 14, 0)
        image.seek(offset)
        image.write(superblock)
    volume = FatxVolume.__new__(FatxVolume)
    volume.path, volume.offset, volume.size = path, offset, size
    volume.sectors_per_cluster = sectors_per_cluster
    volume.cluster_size = sectors_per_cluster * 512
    volume.fat_copies = 1
    volume.set_kind(xtaf)
    volume.root = root
    volume.layout()
    volume.fat = [0] * (volume.fat_size // volume.entry_size)
    volume.fat[0] = 0xFFF8 if volume.entry_size == 2 else 0xFFFFFFF8
    volume.fat[root] = volume.end
    volume.write_fat()
    volume.write_cluster(root, b"\xff" * volume.cluster_size)


def open_volume(path, offset, size=None):
    volume = FatxVolume.__new__(FatxVolume)
    if size is not None:
        volume.size_hint = size
    FatxVolume.__init__(volume, path, offset)
    return volume


def main(arguments):
    if len(arguments) < 3:
        print("Usage: see the comment at the top of fatx_image.py")
        return 2
    command, path = arguments[0], arguments[1]
    if command in ("mkfs", "mkxtaf"):
        size = int(arguments[2], 0)
        offset = int(arguments[3], 0) if len(arguments) > 3 else 0
        spc = int(arguments[4], 0) if len(arguments) > 4 else 32
        root = int(arguments[5], 0) if len(arguments) > 5 else 1
        mkfs(path, size, offset, spc, xtaf=command == "mkxtaf", root=root)
        return 0
    offset, _, size = arguments[2].partition(":")
    volume = open_volume(path, int(offset, 0), int(size, 0) if size else None)
    if command == "mkdir":
        volume.mkdir(arguments[3])
    elif command == "put":
        with open(arguments[4], "rb") as source:
            volume.put(arguments[3], source.read())
    elif command == "ls":
        for name, (is_directory, size, _) in sorted(volume.tree().items()):
            print("%s\t%s\t%d" % ("D" if is_directory else "F", name, size))
    elif command == "cat":
        sys.stdout.buffer.write(volume.read_file(arguments[3]))
    elif command == "check":
        problems = volume.check()
        for problem in problems:
            print(problem)
        print("%s: %s" % (path, "clean" if not problems else "%d problems" % len(problems)))
        return 1 if problems else 0
    else:
        print("Unknown command: %s" % command)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
