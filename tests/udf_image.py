#!/usr/bin/env python3
# DESCRIPTION: E93 UDF Test Image Maker
# AUTHOR: Erdem Ersoy (eersoy93)
# COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
# LICENSE: Licensed with MIT License. See LICENSE file for details.

# Makes UDF disc images for the tests of src/fs/udf.c, from the ECMA-167 and
# OSTA UDF specifications: revisions 1.02 to 2.60, with physical, virtual
# (VAT), sparable and metadata partitions. A tree is a dict of names; its
# values are bytes (a file), dicts (directories), Link or File objects.

import struct

BLOCK = 2048
PARTITION_START = 320
PACKET = 32
SPARING_TABLE = 64
SPARE_AREA = 80
META_EXTENT = 120     # Blocks of each of the two extents of the metadata file

STAMP = struct.pack("<HhBBBBBBBB", 0x1000, 2026, 11, 29, 12, 34, 56, 0, 0, 0)


class Link:
    """A symbolic link."""

    def __init__(self, target):
        self.target = target


class File:
    """A file with a choice of how its data is described."""

    def __init__(self, data, extents=1, chain=False, embedded=False, long_ads=False, sparse=0,
                 replaced=False, hidden=False):
        self.data = data
        self.extents = extents      # Pieces that do not follow each other
        self.chain = chain          # One descriptor in the entry, the rest in AEDs
        self.embedded = embedded    # The data is in the File Entry
        self.long_ads = long_ads
        self.sparse = sparse        # Blocks of zeros at the end that are not recorded
        self.replaced = replaced    # Strategy 4096: an older entry, then an Indirect Entry
        self.hidden = hidden


def crc16(data):
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    return crc


def tagged(identifier, location, body, version=2):
    """A descriptor: its tag and then the body."""
    tag = bytearray(struct.pack("<HHBBHHHI", identifier, version, 0, 0, 1, crc16(body), len(body), location))
    tag[4] = sum(tag) & 0xFF
    return bytes(tag) + body


def compressed(name):
    """OSTA Compressed Unicode."""
    if all(ord(character) < 256 for character in name):
        return b"\x08" + name.encode("latin-1")
    return b"\x10" + name.encode("utf-16-be")


def dstring(text, size):
    data = compressed(text)[:size - 1] if text else b""
    return data + bytes(size - 1 - len(data)) + bytes([len(data)])


def regid(identifier, suffix=b""):
    return b"\x00" + identifier.encode("ascii").ljust(23, b"\x00") + suffix.ljust(8, b"\x00")


CS0 = b"\x00" + b"OSTA Compressed Unicode".ljust(63, b"\x00")


class Builder:
    def __init__(self, revision, kind="physical", label="E93UDF", blocks=1400):
        self.revision = revision
        self.kind = kind            # physical, virtual, sparable or metadata
        self.label = label
        self.image = bytearray(blocks * BLOCK)
        self.next = 0               # The next free block of the partition
        self.vat = []               # Virtual block -> partition block
        self.meta = []              # Metadata block -> partition block
        self.version = 3 if revision >= 0x200 else 2
        self.extended = revision >= 0x200
        self.files = 0
        if kind == "metadata":
            # The metadata file: two extents with a gap between them
            first = self.alloc(META_EXTENT)
            self.alloc(5)
            second = self.alloc(META_EXTENT)
            self.meta_extents = [(first, META_EXTENT), (second, META_EXTENT)]
            self.meta_free = [start + i for start, count in self.meta_extents for i in range(count)]

    def put(self, sector, data):
        assert len(data) <= BLOCK
        self.image[sector * BLOCK:sector * BLOCK + len(data)] = data

    def put_block(self, block, data):
        self.put(PARTITION_START + block, data)

    def alloc(self, count):
        block = self.next
        self.next += count
        return block

    def structure(self, count):
        """Blocks for descriptors and directories: returns (partition
        reference, block number, partition blocks)."""
        if self.kind == "virtual":
            # Every other block, so that virtual and real order differ
            start = len(self.vat)
            places = [self.alloc(2) for _ in range(count)]
            self.vat.extend(places)
            return 1, start, places
        if self.kind == "metadata":
            start = len(self.meta)
            places = self.meta_free[start:start + count]
            assert len(places) == count
            self.meta.extend(places)
            return 1, start, places
        start = self.alloc(count)
        return 0, start, [start + i for i in range(count)]

    # File entries

    def entry(self, partition, block, place, file_type, size, ad_type, area, strategy=4):
        icbtag = struct.pack("<IHHHBB6sH", 0, strategy, 0, 1 if strategy == 4 else 2, 0, file_type,
                             bytes(6), ad_type)
        head = icbtag + struct.pack("<IIIHBBIQ", 0, 0, 0x7FFF, 1, 0, 0, 0, size)
        if self.extended:
            body = head + struct.pack("<QQ", size, 0) + STAMP * 4 + struct.pack("<II", 1, 0)
            body += bytes(16) + bytes(16) + regid("*E93 test") + struct.pack("<QII", 1, 0, len(area))
            identifier = 266
            header = 216
        else:
            body = head + struct.pack("<Q", 0) + STAMP * 3 + struct.pack("<I", 1)
            body += bytes(16) + regid("*E93 test") + struct.pack("<QII", 1, 0, len(area))
            identifier = 261
            header = 176
        assert 16 + len(body) == header
        self.put_block(place, tagged(identifier, block, body + area, self.version))

    def data_extents(self, data, pieces, sparse):
        """Writes data into the physical partition and returns
        [(type, length, block)]."""
        extents = []
        blocks = (len(data) + BLOCK - 1) // BLOCK
        recorded = blocks - sparse
        per_piece = max(1, (recorded + pieces - 1) // pieces)
        at = 0
        while at < recorded:
            count = min(per_piece, recorded - at)
            start = self.alloc(count)
            self.alloc(1)
            for i in range(count):
                self.put_block(start + i, data[(at + i) * BLOCK:(at + i + 1) * BLOCK])
            length = min(count * BLOCK, len(data) - at * BLOCK)
            extents.append((0, length, start))
            at += count
        if sparse:
            assert data[recorded * BLOCK:].count(0) == len(data) - recorded * BLOCK
            extents.append((2, len(data) - recorded * BLOCK, 0))
        return extents

    def descriptors(self, extents, long_ads):
        area = b""
        for kind, length, block in extents:
            if long_ads:
                area += struct.pack("<IIH6s", length | (kind << 30), block, 0, bytes(6))
            else:
                area += struct.pack("<II", length | (kind << 30), block)
        return area

    def make_file(self, file, file_type, data):
        """Writes a file or a link and returns (partition, block) of its entry."""
        if file.replaced:
            partition, block, places = self.structure(2)
            # The older entry says that the file is empty
            self.entry(partition, block, places[0], file_type, 0, 0, b"", strategy=4096)
            newer_partition, newer_block, newer_places = self.structure(1)
            indirect = struct.pack("<IHHHBB6sH", 0, 4096, 0, 2, 0, 3, bytes(6), 0)
            indirect += struct.pack("<IIH6s", BLOCK, newer_block, newer_partition, bytes(6))
            self.put_block(places[1], tagged(259, block + 1, indirect, self.version))
            result = (partition, block)
            partition, block, place = newer_partition, newer_block, newer_places[0]
        else:
            partition, block, places = self.structure(1)
            place = places[0]
            result = (partition, block)

        if file.embedded:
            self.entry(partition, block, place, file_type, len(data), 3, data)
            return result

        extents = self.data_extents(data, file.extents, file.sparse)
        # Data is in the physical partition; an entry in another partition
        # needs long descriptors, which name it
        long_ads = file.long_ads or partition != 0
        area_type = 1 if long_ads else 0

        if file.chain:
            # Each AED holds one descriptor and the place of the next AED
            assert partition == 0 or long_ads
            rest = extents[1:]
            link = b""
            for extent in reversed(rest):
                aed_partition, aed_block, aed_places = self.structure(1)
                content = self.descriptors([extent], long_ads) + link
                self.put_block(aed_places[0], tagged(258, aed_block, struct.pack("<II", 0, len(content)) + content,
                                                     self.version))
                if long_ads:
                    link = struct.pack("<IIH6s", BLOCK | (3 << 30), aed_block, aed_partition, bytes(6))
                else:
                    link = struct.pack("<II", BLOCK | (3 << 30), aed_block)
            area = self.descriptors(extents[:1], long_ads) + link
        else:
            area = self.descriptors(extents, long_ads)

        self.entry(partition, block, place, file_type, len(data), area_type, area,
                   strategy=4096 if file.replaced else 4)
        return result

    # Directories

    def identifier(self, location, name, icb, characteristics):
        name_bytes = compressed(name) if name else b""
        body = struct.pack("<HBBIIH6sH", 1, characteristics, len(name_bytes), BLOCK, icb[1], icb[0], bytes(6), 0)
        body += name_bytes
        body += bytes((4 - (16 + len(body)) % 4) % 4)
        return tagged(257, location, body, self.version)

    def make_directory(self, tree, parent):
        partition, block, places = self.structure(1)
        here = (partition, block)
        parent = parent or here
        children = []
        for name, value in tree.items():
            self.files += 1
            if isinstance(value, dict):
                children.append((name, self.make_directory(value, here), 0x02))
            elif isinstance(value, Link):
                children.append((name, self.make_file(File(b""), 12, link_data(value.target)), 0))
            else:
                file = value if isinstance(value, File) else File(value)
                children.append((name, self.make_file(file, 5, file.data), 0x01 if file.hidden else 0))

        stream = self.identifier(block, "", parent, 0x0A)
        # A deleted entry, which must not be listed
        stream += self.identifier(block, "deleted", here, 0x04)
        for name, icb, characteristics in children:
            stream += self.identifier(block, name, icb, characteristics)

        count = (len(stream) + BLOCK - 1) // BLOCK
        data_partition, data_block, data_places = self.structure(count)
        for i in range(count):
            self.put_block(data_places[i], stream[i * BLOCK:(i + 1) * BLOCK])
        if data_partition == 0:
            area = struct.pack("<II", len(stream), data_block)
            self.entry(partition, block, places[0], 4, len(stream), 0, area)
        else:
            area = struct.pack("<IIH6s", len(stream), data_block, data_partition, bytes(6))
            self.entry(partition, block, places[0], 4, len(stream), 1, area)
        return here

    # The volume

    def partition_maps(self):
        physical = struct.pack("<BBHH", 1, 6, 1, 0)
        if self.kind == "physical":
            return [physical]

        def typed(name, rest):
            body = struct.pack("<BBH", 2, 64, 0) + regid(name, struct.pack("<H", self.revision))
            body += struct.pack("<HH", 1, 0) + rest
            return body.ljust(64, b"\x00")

        if self.kind == "virtual":
            return [physical, typed("*UDF Virtual Partition", b"")]
        if self.kind == "sparable":
            rest = struct.pack("<HBBI4I", PACKET, 2, 0, BLOCK, SPARING_TABLE, SPARING_TABLE + 1, 0, 0)
            return [typed("*UDF Sparable Partition", rest)]
        rest = struct.pack("<IIIIHB", self.meta_entry, self.meta_mirror, 0xFFFFFFFF, 32, 1, 0)
        return [physical, typed("*UDF Metadata Partition", rest)]

    def descriptor_sequence(self, start, file_set):
        length = len(self.image) // BLOCK - PARTITION_START
        version = self.version
        primary = struct.pack("<II", 0, 0) + dstring(self.label, 32)
        primary += struct.pack("<HHHHII", 1, 1, 2, 2, 1, 1) + dstring(self.label, 128) + CS0 + CS0
        primary += bytes(8) + bytes(8) + regid("*E93 test") + STAMP + regid("*E93 test") + bytes(64)
        primary += struct.pack("<IH", 0, 0) + bytes(22)
        self.put(start, tagged(1, start, primary, version))

        partition = struct.pack("<IHH", 1, 1, 0) + regid("+NSR03" if version == 3 else "+NSR02") + bytes(128)
        partition += struct.pack("<III", 1, PARTITION_START, length)
        partition += regid("*E93 test") + bytes(128) + bytes(156)
        self.put(start + 1, tagged(5, start + 1, partition, version))

        maps = self.partition_maps()
        table = b"".join(maps)
        logical = struct.pack("<I", 2) + CS0 + dstring(self.label, 128) + struct.pack("<I", BLOCK)
        logical += regid("*OSTA UDF Compliant", struct.pack("<H", self.revision))
        logical += struct.pack("<IIH6s", BLOCK, file_set[1], file_set[0], bytes(6))
        logical += struct.pack("<II", len(table), len(maps)) + regid("*E93 test") + bytes(128) + bytes(8) + table
        self.put(start + 2, tagged(6, start + 2, logical, version))

        # The sequence goes on elsewhere, with a Volume Descriptor Pointer
        pointer = struct.pack("<III", 3, BLOCK, start + 8) + bytes(484)
        self.put(start + 3, tagged(3, start + 3, pointer, version))
        self.put(start + 8, tagged(8, start + 8, bytes(496), version))

    def anchor(self, sector, main, reserve):
        body = struct.pack("<IIII", 16 * BLOCK, main, 16 * BLOCK, reserve) + bytes(480)
        self.put(sector, tagged(2, sector, body, self.version))

    def build(self, tree, path, damage_main=False, vat_tail=2):
        nsr = b"NSR03" if self.version == 3 else b"NSR02"
        for i, identifier in enumerate((b"BEA01", nsr, b"TEA01")):
            self.put(16 + i, b"\x00" + identifier + b"\x01")

        if self.kind == "metadata":
            # The metadata file and its mirror, outside the metadata file
            self.meta_entry = self.alloc(1)
            self.meta_mirror = self.alloc(1)
            area = b"".join(struct.pack("<II", count * BLOCK, start) for start, count in self.meta_extents)
            for block, file_type in ((self.meta_entry, 250), (self.meta_mirror, 251)):
                self.entry(0, block, block, file_type, 2 * META_EXTENT * BLOCK, 0, area)

        set_partition, set_block, set_places = self.structure(1)
        root = self.make_directory(tree, None)
        file_set = STAMP + struct.pack("<HHIIII", 3, 3, 1, 1, 0, 0) + CS0 + dstring(self.label, 128)
        file_set += CS0 + dstring("E93", 32) + bytes(32) + bytes(32)
        file_set += struct.pack("<IIH6s", BLOCK, root[1], root[0], bytes(6))
        file_set += regid("*OSTA UDF Compliant") + bytes(16 + 16 + 32)
        self.put_block(set_places[0], tagged(256, set_block, file_set, self.version))

        self.descriptor_sequence(32, (set_partition, set_block))
        self.descriptor_sequence(48, (set_partition, set_block))
        self.anchor(256, 32, 48)
        if damage_main:
            self.image[32 * BLOCK:41 * BLOCK] = bytes(9 * BLOCK)

        end = len(self.image) // BLOCK

        if self.kind == "sparable":
            self.spare_packets()

        if self.kind == "virtual":
            end = self.write_vat(vat_tail)

        assert PARTITION_START + self.next < len(self.image) // BLOCK
        with open(path, "wb") as image:
            image.write(self.image[:end * BLOCK])

    def spare_packets(self):
        """Moves every other used packet to the spare area and fills its old
        place with garbage."""
        entries = []
        moved = 0
        for packet in range(0, self.next, PACKET * 2):
            if moved == 5:
                break
            old = (PARTITION_START + packet) * BLOCK
            new = SPARE_AREA + moved * PACKET
            self.image[new * BLOCK:(new + PACKET) * BLOCK] = self.image[old:old + PACKET * BLOCK]
            self.image[old:old + PACKET * BLOCK] = b"\xA5" * (PACKET * BLOCK)
            entries.append((packet, new))
            moved += 1
        entries.append((0xFFFFFFFF, SPARE_AREA + moved * PACKET))
        body = regid("*UDF Sparing Table") + struct.pack("<HHI", len(entries), 0, 1)
        body += b"".join(struct.pack("<II", original, mapped) for original, mapped in entries)
        # The first copy is damaged, so the second one is read
        self.put(SPARING_TABLE + 1, tagged(0, SPARING_TABLE + 1, body, self.version))

    def write_vat(self, tail):
        """The Virtual Allocation Table: its File Entry is the last block of
        the disc, but for some run-out blocks."""
        entries = b"".join(struct.pack("<I", block) for block in self.vat)
        if self.revision >= 0x200:
            header = struct.pack("<HH", 152, 0) + dstring(self.label, 128)
            header += struct.pack("<IIIHHHH", 0xFFFFFFFF, self.files, 1, self.revision, self.revision,
                                  self.revision, 0)
            data = header + entries
            file_type = 248
        else:
            data = entries + regid("*UDF Virtual Alloc Tbl") + struct.pack("<I", 0xFFFFFFFF)
            file_type = 0

        if len(data) <= BLOCK - 216:
            block = self.alloc(1)
            self.entry(0, block, block, file_type, len(data), 3, data)
        else:
            count = (len(data) + BLOCK - 1) // BLOCK
            start = self.alloc(count)
            for i in range(count):
                self.put_block(start + i, data[i * BLOCK:(i + 1) * BLOCK])
            block = self.alloc(1)
            self.entry(0, block, block, file_type, len(data), 0, struct.pack("<II", len(data), start))

        return PARTITION_START + block + 1 + tail


def link_data(target):
    """The path components of a symbolic link."""
    data = b""
    if target.startswith("/"):
        data += bytes([2, 0, 0, 0])
    for part in target.split("/"):
        if part == "":
            continue
        if part == "..":
            data += bytes([3, 0, 0, 0])
        elif part == ".":
            data += bytes([4, 0, 0, 0])
        else:
            name = compressed(part)
            data += bytes([5, len(name), 0, 0]) + name
    return data


def make(path, revision, tree, kind="physical", label="E93UDF", **options):
    blocks = options.pop("blocks", 1400)
    Builder(revision, kind, label, blocks).build(tree, path, **options)
