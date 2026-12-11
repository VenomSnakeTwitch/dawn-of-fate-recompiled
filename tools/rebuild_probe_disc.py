"""Build a diagnostic ISO or a compact sector index for extracted PAL files."""
import argparse
import hashlib
import io
import json
import shutil
import struct
from collections import defaultdict
from pathlib import Path, PurePosixPath

from inspect_disc import SECTOR, inventory


def both(value, width):
    return value.to_bytes(width, "little") + value.to_bytes(width, "big")


def directory_record(name, lba, size, is_directory):
    result = bytearray(33 + len(name) + (len(name) % 2 == 0))
    result[0] = len(result)
    result[2:10] = both(lba, 4)
    result[10:18] = both(size, 4)
    result[18:25] = bytes((102, 1, 1, 0, 0, 0, 0))
    result[25] = 2 if is_directory else 0
    result[28:32] = both(1, 2)
    result[32] = len(name)
    result[33:33 + len(name)] = name
    return result


def pack_directory(records):
    buffer = bytearray()
    for entry in records:
        if len(buffer) % SECTOR + len(entry) > SECTOR:
            buffer.extend(bytes(-len(buffer) % SECTOR))
        buffer.extend(entry)
    buffer.extend(bytes(-len(buffer) % SECTOR))
    return buffer


def build(manifest, root, output, compact=False):
    files = manifest["files"]
    parents = {PurePosixPath(".")}
    children = defaultdict(list)
    for entry in files:
        path = PurePosixPath(entry["path"])
        if (path.is_absolute() or ".." in path.parts or
                any(c in entry["path"] for c in "\\:\r\n\t") or not path.parts):
            raise ValueError(f"Invalid file path: {path}")
        parents.update(path.parents)
        children[path.parent].append((entry["iso_name"].encode("ascii"), entry["lba"], entry["bytes"]))
        source = root / path
        with source.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        if source.stat().st_size != entry["bytes"] or digest != entry["sha256"]:
            raise ValueError(f"Extracted file differs from the original inventory: {path}")

    directories = sorted(parents, key=lambda p: (len(p.parts), p.parts))
    subdirs = defaultdict(list)
    for directory in directories[1:]:
        subdirs[directory.parent].append(directory)
    numbers = {directory: i for i, directory in enumerate(directories, 1)}
    extents = {directory: (0, 0) for directory in directories}

    def render_directory(directory):
        items = [directory_record(b"\0", *extents[directory], True),
                 directory_record(b"\1", *extents[directory.parent], True)]
        relatives = [(p.name.encode("ascii"), *extents[p], True) for p in subdirs[directory]]
        relatives.extend((name, lba, size, False) for name, lba, size in children[directory])
        items.extend(directory_record(*entry) for entry in sorted(relatives))
        return pack_directory(items)

    def path_table(endian):
        buffer = bytearray()
        for directory in directories:
            name = directory.name.encode("ascii") if directory.parts else b"\0"
            buffer.extend(struct.pack(f"{endian}BBIH", len(name), 0,
                                      extents[directory][0], numbers[directory.parent]))
            buffer.extend(name)
            buffer.extend(bytes(len(name) % 2))
        return buffer

    table_size = len(path_table("<"))
    table_sectors = (table_size + SECTOR - 1) // SECTOR
    little_table = 18
    big_table = little_table + table_sectors
    next_lba = big_table + table_sectors
    for directory in directories:
        size = len(render_directory(directory))
        extents[directory] = (next_lba, size)
        next_lba += size // SECTOR
    if next_lba > min(entry["lba"] for entry in files):
        raise ValueError("ISO metadata would overlap the original file extents")

    primary = bytearray(SECTOR)
    primary[:7] = b"\x01CD001\x01"
    primary[8:40] = b"PLAYSTATION".ljust(32)
    primary[40:72] = manifest["volume"].encode("ascii").ljust(32)
    primary[80:88] = both(manifest["size"] // SECTOR, 4)
    primary[120:132] = both(1, 2) + both(1, 2) + both(SECTOR, 2)
    primary[132:140] = both(table_size, 4)
    struct.pack_into("<I", primary, 140, little_table)
    struct.pack_into(">I", primary, 148, big_table)
    primary[156:190] = directory_record(b"\0", *extents[directories[0]], True)
    primary[881] = 1

    metadata = io.BytesIO()
    metadata.seek(16 * SECTOR)
    metadata.write(primary)
    metadata.write(b"\xffCD001\x01".ljust(SECTOR, b"\0"))
    for lba, endian in [(little_table, "<"), (big_table, ">")]:
        metadata.seek(lba * SECTOR)
        metadata.write(path_table(endian))
    for directory, (lba, _) in extents.items():
        metadata.seek(lba * SECTOR)
        metadata.write(render_directory(directory))
    volume, found = inventory(metadata, manifest["size"])
    keys = ("path", "lba", "bytes")
    expected = {tuple(entry[key] for key in keys) for entry in files}
    actual = {tuple(entry[key] for key in keys) for entry in found}
    if volume != manifest["volume"] or actual != expected:
        raise ValueError("Reconstructed directory differs from the original inventory")

    sorted_files = sorted(files, key=lambda item: item["lba"])
    with output.open("xb") as stream:
        if compact:
            header = f"DAWNOFFATE-DISC-1\n{manifest['size'] // SECTOR} {next_lba} {len(files)}\n"
            stream.write(header.encode("ascii"))
            for entry in sorted_files:
                row = f"{entry['lba']} {entry['bytes']} {entry['path']}\n"
                stream.write(row.encode("ascii"))
            stream.write(metadata.getbuffer())
        else:
            stream.truncate(manifest["size"])
            stream.write(metadata.getbuffer())
            for entry in sorted_files:
                stream.seek(entry["lba"] * SECTOR)
                with (root / entry["path"]).open("rb") as source:
                    shutil.copyfileobj(source, stream, 1024 * 1024)
    print(f"{volume}: {len(files)} verified file extents")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("extracted", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--compact", action="store_true", help="Write dawn-disc.index beside the extracted files")
    args = parser.parse_args()
    build(json.loads(args.manifest.read_text(encoding="utf-8")), args.extracted, args.output, args.compact)
