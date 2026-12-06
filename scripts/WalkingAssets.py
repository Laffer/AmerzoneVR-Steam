"""Read UnityFS scene metadata and selected geometry without unpacking texture streams."""

from bisect import bisect_right
from functools import lru_cache
from io import IOBase
from pathlib import Path
import base64
import json
import struct
import sys

import UnityPy
import lz4.block


class UnityBundle:
    def __init__(self, path):
        self.path = path
        with path.open("rb") as source:
            header = source.read(64)
            if header[:12] != b"UnityFS\x00\x00\x00\x00\x08":
                raise ValueError(f"Unknown UnityFS header in {path.name}")
            version_end = header.index(b"\0", header.index(b"\0", 12) + 1) + 1
            length, compressed, unpacked, flags = struct.unpack_from(">QIII", header, version_end)
            if length != path.stat().st_size or flags & 0x80:
                raise ValueError(f"Unexpected archive layout in {path.name}")
            source.seek((version_end + 20 + 15) & ~15)
            data = self.unpack(source.read(compressed), unpacked, flags)
            packed_offset = (source.tell() + 15) & ~15 if flags & 0x200 else source.tell()
        self.blocks = []
        self.offsets = [0]
        count, = struct.unpack_from(">I", data, 16)
        cursor = 20
        for _ in range(count):
            raw_size, packed_size, kind = struct.unpack_from(">IIH", data, cursor)
            self.blocks.append((packed_offset, packed_size, raw_size, kind))
            self.offsets.append(self.offsets[-1] + raw_size)
            packed_offset += packed_size
            cursor += 10
        self.members = {}
        count, = struct.unpack_from(">I", data, cursor)
        cursor += 4
        for _ in range(count):
            offset, size, _ = struct.unpack_from(">QQI", data, cursor)
            cursor += 20
            end = data.index(b"\0", cursor)
            self.members[data[cursor:end].decode()] = (offset, size)
            cursor = end + 1

    @staticmethod
    def unpack(data, size, flags):
        codec = flags & 63
        if codec == 0:
            return data
        if codec in (2, 3):
            return lz4.block.decompress(data, uncompressed_size=size)
        raise ValueError(f"Unsupported compression {codec}")

    @lru_cache(maxsize=96)
    def block(self, index):
        offset, packed, size, flags = self.blocks[index]
        with self.path.open("rb") as source:
            source.seek(offset)
            return self.unpack(source.read(packed), size, flags)

    def open(self, member):
        return Member(self, *self.members[member])


class Member(IOBase):
    def __init__(self, bundle, offset, size):
        self.bundle = bundle
        self.offset = offset
        self.size = size
        self.position = 0

    def tell(self):
        return self.position

    def seek(self, offset, whence=0):
        base = (0, self.position, self.size)[whence]
        self.position = base + offset
        return self.position

    def read(self, size=-1):
        if size is None or size < 0:
            size = self.size - self.position
        size = min(size, self.size - self.position)
        parts = []
        while size > 0:
            cursor = self.offset + self.position
            index = bisect_right(self.bundle.offsets, cursor) - 1
            block = self.bundle.block(index)
            start = cursor - self.bundle.offsets[index]
            count = min(size, len(block) - start)
            if count <= 0:
                raise ValueError("Unexpected UnityFS block length")
            parts.append(block[start:start + count])
            self.position += count
            size -= count
        return b"".join(parts)


def scene_bundles(data_path, chapter):
    catalog = json.loads((data_path / "catalog.json").read_bytes())
    ids = catalog["m_InternalIds"]
    entries = list(struct.iter_unpack("<7i", base64.b64decode(catalog["m_EntryDataString"])[4:]))
    dependency = next(row[2] for row in entries if ids[row[0]].endswith("/" + chapter + ".unity"))
    table = base64.b64decode(catalog["m_BucketDataString"])
    offset = 4
    for index in range(dependency + 1):
        _, count = struct.unpack_from("<2i", table, offset)
        offset += 8
        if index == dependency:
            for entry in struct.unpack_from(f"<{count}i", table, offset):
                name = ids[entries[entry][0]].replace("\\", "/").rsplit("/", 1)[-1]
                yield data_path / "StandaloneWindows64" / name
        offset += 4 * count


def load_scene(data_path, chapter):
    for path in scene_bundles(data_path, chapter):
        bundle = UnityBundle(path)
        scene = [name for name in bundle.members if name.endswith(".sharedAssets")]
        if not scene:
            continue
        print("Scene bundle:", path.name, flush=True)
        env = UnityPy.Environment()
        for name in bundle.members:
            if name.endswith((".resS", ".resource")):
                from UnityPy.streams import EndianBinaryReader
                env.register_cab(name, EndianBinaryReader(bundle.open(name)))
            else:
                env.load_file(bundle.open(name), name=name)
        return env, env.files[scene[0].removesuffix(".sharedAssets")]
    raise ValueError(f"No scene bundle for {chapter}")

