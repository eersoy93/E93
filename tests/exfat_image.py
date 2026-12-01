#!/usr/bin/env python3
# DESCRIPTION: E93 exFAT Image Populator
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.
#
# exfatprogs makes and checks exFAT volumes, but cannot put files on them
# without mounting them, which needs root. This tool puts directories and
# files on a volume that mkfs.exfat made, and lists them, written from the
# exFAT specification and not from E93's C code. The tests check what it
# writes with fsck.exfat before E93 reads it.
#
# Usage:
#   exfat_image.py mkdir IMAGE OFFSET PATH [contiguous]
#   exfat_image.py put IMAGE OFFSET PATH SOURCE_FILE [contiguous|fragmented]
#   exfat_image.py corrupt-checksum IMAGE OFFSET PATH
#   exfat_image.py ls IMAGE OFFSET
#   exfat_image.py cat IMAGE OFFSET PATH
#   exfat_image.py check IMAGE OFFSET
# OFFSET is the byte offset of the volume in the image. "contiguous" sets
# the NoFatChain flag; "fragmented" puts the file's clusters apart, with a
# FAT chain. check prints the clusters that are marked as used in the
# allocation bitmap but used by nothing, or the other way round, shared
# ones, and chains too short or too long for their sizes; it exits with 1
# if it finds any (fsck.exfat does not look for these).

import struct
import sys

END_OF_CHAIN = 0xFFFFFFFF


def checksum16(data):
    value = 0
    for index, byte in enumerate(data):
        if index in (2, 3):
            continue
        value = (((value >> 1) | ((value & 1) << 15)) + byte) & 0xFFFF
    return value


class ExfatVolume:
    def __init__(self, path, offset):
        self.path = path
        self.offset = offset
        self.image = open(path, "r+b")
        boot = self.read(0, 512)
        if boot[3:11] != b"EXFAT   ":
            raise ValueError("not an exFAT volume")
        (self.fat_offset, self.fat_length, self.heap_offset, self.cluster_count,
         self.root_cluster) = struct.unpack_from("<IIIII", boot, 80)
        self.sector_size = 1 << boot[108]
        self.cluster_size = self.sector_size << boot[109]
        self.fat = list(struct.unpack_from("<%dI" % (self.cluster_count + 2),
                                           self.read(self.fat_offset * self.sector_size,
                                                     (self.cluster_count + 2) * 4)))
        self.bitmap_cluster = None
        self.upcase = {}
        root = self.read_chain(self.root_cluster)
        for at in range(0, len(root), 32):
            kind = root[at]
            if kind == 0x81:
                self.bitmap_cluster, self.bitmap_length = struct.unpack_from("<IQ", root, at + 20)
            elif kind == 0x82:
                first, length = struct.unpack_from("<IQ", root, at + 20)
                self.upcase_first, self.upcase_length = first, length
                self.load_upcase(self.read_chain(first)[:length])
        bitmap = self.read_chain(self.bitmap_cluster)[:self.bitmap_length]
        self.bitmap = bytearray(bitmap)

    def read(self, offset, length):
        self.image.seek(self.offset + offset)
        return self.image.read(length)

    def write(self, offset, data):
        self.image.seek(self.offset + offset)
        self.image.write(data)

    def cluster_offset(self, cluster):
        return self.heap_offset * self.sector_size + (cluster - 2) * self.cluster_size

    def chain(self, first, contiguous=False, size=None):
        if contiguous:
            return list(range(first, first + -(-size // self.cluster_size)))
        clusters = []
        cluster = first
        while cluster != END_OF_CHAIN:
            if not 2 <= cluster < self.cluster_count + 2 or cluster in clusters:
                raise ValueError("broken chain from %d" % first)
            clusters.append(cluster)
            cluster = self.fat[cluster]
        return clusters

    def read_chain(self, first, contiguous=False, size=None):
        return b"".join(self.read(self.cluster_offset(cluster), self.cluster_size)
                        for cluster in self.chain(first, contiguous, size))

    def load_upcase(self, table):
        units = struct.unpack("<%dH" % (len(table) // 2), table)
        character = 0
        index = 0
        while index < len(units):
            if units[index] == 0xFFFF and index + 1 < len(units):
                character += units[index + 1]
                index += 2
                continue
            if units[index] != character:
                self.upcase[character] = units[index]
            character += 1
            index += 1

    def name_hash(self, name):
        value = 0
        for unit in struct.unpack("<%dH" % len(name), name.encode("utf-16-le")):
            unit = self.upcase.get(unit, unit)
            for byte in (unit & 0xFF, unit >> 8):
                value = (((value >> 1) | ((value & 1) << 15)) + byte) & 0xFFFF
        return value

    def save(self):
        self.write(self.fat_offset * self.sector_size, struct.pack("<%dI" % len(self.fat), *self.fat))
        bitmap_offset = self.cluster_offset(self.bitmap_cluster)
        self.write(bitmap_offset, bytes(self.bitmap))
        self.image.flush()

    def is_free(self, cluster):
        index = cluster - 2
        return not self.bitmap[index // 8] & (1 << (index % 8))

    def mark(self, cluster):
        index = cluster - 2
        self.bitmap[index // 8] |= 1 << (index % 8)

    def allocate(self, count, contiguous, spread=False):
        """count clusters: a run of free ones, or with spread, every other
        free cluster, so that they are not contiguous."""
        if contiguous:
            for start in range(2, self.cluster_count + 2 - count + 1):
                if all(self.is_free(c) for c in range(start, start + count)):
                    clusters = list(range(start, start + count))
                    break
            else:
                raise ValueError("no room")
        else:
            clusters = []
            cluster = 2
            while len(clusters) < count:
                if cluster >= self.cluster_count + 2:
                    raise ValueError("no room")
                if self.is_free(cluster):
                    clusters.append(cluster)
                    if spread:
                        cluster += 1
                cluster += 1
        for index, cluster in enumerate(clusters):
            self.mark(cluster)
            if not contiguous:
                self.fat[cluster] = clusters[index + 1] if index + 1 < len(clusters) else END_OF_CHAIN
        return clusters

    def directory(self, path):
        """(first cluster, contiguous, size, location of the set) of a directory."""
        first, contiguous, size = self.root_cluster, False, None
        for name in [part for part in path.split("/") if part]:
            for entry in self.sets(first, contiguous, size):
                if entry["name"].lower() == name.lower():
                    first, contiguous, size = entry["first"], entry["contiguous"], entry["size"]
                    break
            else:
                raise ValueError("%s not found" % path)
        return first, contiguous, size

    def sets(self, first, contiguous=False, size=None):
        data = self.read_chain(first, contiguous, size)
        if size is not None:
            data = data[:size]
        at = 0
        while at < len(data):
            kind = data[at]
            if kind == 0x00:
                return
            if kind != 0x85:
                at += 32
                continue
            count = data[at + 1] + 1
            raw = data[at:at + 32 * count]
            stream = raw[32:64]
            length = stream[3]
            name = b"".join(raw[64 + 32 * i + 2:64 + 32 * i + 32] for i in range(count - 2))
            name = name.decode("utf-16-le")[:length]
            flags = stream[1]
            valid, first_cluster, data_length = struct.unpack_from("<Q4xIQ", stream, 8)
            yield {"name": name, "attributes": struct.unpack_from("<H", raw, 4)[0],
                   "first": first_cluster, "size": data_length, "valid": valid,
                   "contiguous": bool(flags & 2), "checksum_ok": checksum16(raw) == struct.unpack_from("<H", raw, 2)[0],
                   "offset": at}
            at += 32 * count

    def add_set(self, parent_path, name, attributes, first, size, contiguous):
        parent_first, parent_contiguous, parent_size = self.directory(parent_path)
        units = name.encode("utf-16-le")
        name_entries = -(-len(name) // 15)
        count = 2 + name_entries
        entries = bytearray(32 * count)
        entries[0] = 0x85
        entries[1] = count - 1
        struct.pack_into("<H", entries, 4, attributes)
        timestamp = ((2026 - 1980) << 25) | (11 << 21) | (29 << 16) | (12 << 11) | (34 << 5) | (56 // 2)
        struct.pack_into("<III", entries, 8, timestamp, timestamp, timestamp)
        entries[32] = 0xC0
        entries[33] = 0x01 | (0x02 if contiguous else 0)
        entries[35] = len(name)
        struct.pack_into("<H", entries, 36, self.name_hash(name))
        struct.pack_into("<Q4xIQ", entries, 40, size, first, size)
        for i in range(name_entries):
            entries[64 + 32 * i] = 0xC1
            part = units[30 * i:30 * i + 30]
            entries[64 + 32 * i + 2:64 + 32 * i + 2 + len(part)] = part
        struct.pack_into("<H", entries, 2, checksum16(entries))
        while True:
            clusters = self.chain(parent_first, parent_contiguous, parent_size)
            data = bytearray(self.read_chain(parent_first, parent_contiguous, parent_size))
            run = 0
            for at in range(0, len(data), 32):
                run = run + 1 if not data[at] & 0x80 else 0
                if run == count:
                    start = at - 32 * (count - 1)
                    data[start:start + 32 * count] = entries
                    for index, cluster in enumerate(clusters):
                        self.write(self.cluster_offset(cluster), bytes(data[index * self.cluster_size:
                                                                           (index + 1) * self.cluster_size]))
                    return
            # Only the root directory, which has no size of its own, grows
            if parent_first != self.root_cluster:
                raise ValueError("directory %s is full" % parent_path)
            new = self.allocate(1, False)[0]
            self.fat[clusters[-1]] = new
            self.write(self.cluster_offset(new), b"\0" * self.cluster_size)

    def mkdir(self, path, contiguous=False):
        parent, _, name = path.rstrip("/").rpartition("/")
        cluster = self.allocate(1, contiguous)[0]
        self.write(self.cluster_offset(cluster), b"\0" * self.cluster_size)
        self.add_set(parent, name, 0x10, cluster, self.cluster_size, contiguous)
        self.save()

    def put(self, path, data, mode=""):
        parent, _, name = path.rstrip("/").rpartition("/")
        count = -(-len(data) // self.cluster_size)
        contiguous = mode == "contiguous"
        clusters = self.allocate(count, contiguous, spread=(mode == "fragmented")) if count else []
        for index, cluster in enumerate(clusters):
            part = data[index * self.cluster_size:(index + 1) * self.cluster_size]
            self.write(self.cluster_offset(cluster), part + b"\0" * (self.cluster_size - len(part)))
        self.add_set(parent, name, 0x20, clusters[0] if clusters else 0, len(data), contiguous)
        self.save()

    def corrupt_checksum(self, path):
        parent, _, name = path.rstrip("/").rpartition("/")
        first, contiguous, size = self.directory(parent)
        for entry in self.sets(first, contiguous, size):
            if entry["name"].lower() == name.lower():
                clusters = self.chain(first, contiguous, size)
                cluster = clusters[entry["offset"] // self.cluster_size]
                at = self.cluster_offset(cluster) + entry["offset"] % self.cluster_size + 2
                old = struct.unpack("<H", self.read(at, 2))[0]
                self.write(at, struct.pack("<H", old ^ 0x5A5A))
                self.image.flush()
                return
        raise ValueError("%s not found" % path)

    def tree(self, first=None, contiguous=False, size=None, prefix=""):
        result = {}
        for entry in self.sets(self.root_cluster if first is None else first, contiguous, size):
            path = prefix + "/" + entry["name"]
            is_directory = bool(entry["attributes"] & 0x10)
            result[path] = (is_directory, 0 if is_directory else entry["size"], entry["checksum_ok"])
            if is_directory:
                result.update(self.tree(entry["first"], entry["contiguous"], entry["size"], path))
        return result

    def check(self):
        """The problems of the allocation, as the comment at the top says."""
        problems = []
        owner = {}

        def claim(first, contiguous, size, what):
            try:
                clusters = self.chain(first, contiguous, size)
            except ValueError as error:
                problems.append("%s: %s" % (what, error))
                return
            if size is not None and len(clusters) != -(-size // self.cluster_size):
                problems.append("%s: %d clusters for %d bytes" % (what, len(clusters), size))
            for cluster in clusters:
                if cluster in owner:
                    problems.append("cluster %d of %s is also in %s" % (cluster, what, owner[cluster]))
                owner[cluster] = what

        def walk(first, contiguous, size, path):
            for entry in self.sets(first, contiguous, size):
                child = path + "/" + entry["name"]
                if entry["size"] > 0 or entry["first"] != 0:
                    claim(entry["first"], entry["contiguous"], entry["size"], child)
                if entry["attributes"] & 0x10:
                    walk(entry["first"], entry["contiguous"], entry["size"], child)

        claim(self.root_cluster, False, None, "the root directory")
        claim(self.bitmap_cluster, False, self.bitmap_length, "the allocation bitmap")
        claim(self.upcase_first, False, self.upcase_length, "the up-case table")
        walk(self.root_cluster, False, None, "")
        for cluster in range(2, self.cluster_count + 2):
            if not self.is_free(cluster) and cluster not in owner:
                problems.append("cluster %d is marked as used but is not" % cluster)
            elif self.is_free(cluster) and cluster in owner:
                problems.append("cluster %d of %s is marked as free" % (cluster, owner[cluster]))
        return problems

    def read_file(self, path):
        parent, _, name = path.rstrip("/").rpartition("/")
        first, contiguous, size = self.directory(parent)
        for entry in self.sets(first, contiguous, size):
            if entry["name"].lower() == name.lower():
                if entry["size"] == 0:
                    return b""
                return self.read_chain(entry["first"], entry["contiguous"], entry["size"])[:entry["size"]]
        raise ValueError("%s not found" % path)


def main(arguments):
    if len(arguments) < 3:
        print("Usage: see the comment at the top of exfat_image.py")
        return 2
    command, path, offset = arguments[0], arguments[1], int(arguments[2], 0)
    volume = ExfatVolume(path, offset)
    if command == "mkdir":
        volume.mkdir(arguments[3], len(arguments) > 4 and arguments[4] == "contiguous")
    elif command == "put":
        with open(arguments[4], "rb") as source:
            volume.put(arguments[3], source.read(), arguments[5] if len(arguments) > 5 else "")
    elif command == "corrupt-checksum":
        volume.corrupt_checksum(arguments[3])
    elif command == "cat":
        sys.stdout.buffer.write(volume.read_file(arguments[3]))
    elif command == "check":
        problems = volume.check()
        for problem in problems:
            print(problem)
        print("%s: %s" % (path, "clean" if not problems else "%d problems" % len(problems)))
        return 1 if problems else 0
    elif command == "ls":
        for name, (is_directory, size, checksum_ok) in sorted(volume.tree().items()):
            print("%s\t%s\t%d%s" % ("D" if is_directory else "F", name, size, "" if checksum_ok else "\tBAD"))
    else:
        print("Unknown command: %s" % command)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
