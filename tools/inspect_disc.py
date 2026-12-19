"""Inspect a PS2 ISO9660 image and extract its files without writing to it."""
import argparse
import hashlib
import json
import os
import re
import struct
from collections import Counter
from pathlib import Path

SECTOR = 2048


def read_at(stream, offset, size):
    stream.seek(offset)
    data = stream.read(size)
    if len(data) != size:
        raise ValueError(f"Short read at {offset:#x}: {len(data)} of {size}")
    return data


def record(data):
    lba, size = struct.unpack_from("<I4xI", data, 2)
    if (lba, size) != struct.unpack_from(">I4xI", data, 6):
        raise ValueError("ISO9660 record has inconsistent endian fields")
    if data[26] or data[27]:
        raise ValueError("Interleaved ISO9660 files are unsupported")
    name = data[33:33 + data[32]]
    return lba + data[1], size, data[25], name


def inventory(stream, image_bytes):
    primary = None
    for sector in range(16, 128):
        descriptor = read_at(stream, sector * SECTOR, SECTOR)
        if descriptor[1:7] != b"CD001\x01":
            raise ValueError("Invalid ISO9660 volume descriptor")
        if descriptor[0] == 1 and primary is None:
            primary = descriptor
        if descriptor[0] == 255:
            break
    if primary is None or struct.unpack_from("<H", primary, 128)[0] != SECTOR:
        raise ValueError("Missing or unsupported ISO9660 primary volume")
    stack = [(Path(), record(primary[156:]))]
    seen_dirs, seen_files, files = set(), set(), []
    while stack:
        path, (lba, size, flags, _) = stack.pop()
        if (lba, size) in seen_dirs:
            raise ValueError(f"Duplicate directory extent: {path}")
        seen_dirs.add((lba, size))
        directory = read_at(stream, lba * SECTOR, size)
        pos = 0
        while pos < size:
            length = directory[pos]
            if not length:
                pos = (pos // SECTOR + 1) * SECTOR
                continue
            if length < 34 or pos + length > size:
                raise ValueError(f"Malformed directory record: {path}")
            entry = record(directory[pos:pos + length])
            pos += length
            start, count, bits, name = entry
            if name in (b"\0", b"\1"):
                continue
            if bits & 128 or start * SECTOR + count > image_bytes:
                raise ValueError(f"Unsupported or out-of-range extent: {name!r}")
            leaf = name.decode("ascii").split(";")[0].removesuffix(".")
            if not re.fullmatch(r"[A-Za-z0-9_.-]+", leaf) or leaf.endswith(".") or os.path.isreserved(leaf):
                raise ValueError(f"Unsafe ISO9660 name: {name!r}")
            child = path / leaf
            key = child.as_posix().casefold()
            if key in seen_files:
                raise ValueError(f"Duplicate ISO9660 path: {child}")
            seen_files.add(key)
            if bits & 2:
                stack.append((child, entry))
            else:
                files.append(dict(path=child.as_posix(), iso_name=name.decode("ascii"), lba=start, bytes=count))
    return primary[40:72].decode("ascii").strip(), sorted(files, key=lambda x: x["path"])


def extract(stream, root, entry):
    target = root / entry["path"]
    target.parent.mkdir(parents=True, exist_ok=True)
    stream.seek(entry["lba"] * SECTOR)
    digest = hashlib.sha256()
    remaining = entry["bytes"]
    if target.exists():
        with target.open("rb") as existing:
            while remaining:
                chunk = stream.read(min(remaining, 1024 * 1024))
                if not chunk or existing.read(len(chunk)) != chunk:
                    raise ValueError(f"Existing extraction differs: {target}")
                digest.update(chunk)
                remaining -= len(chunk)
            if existing.read(1):
                raise ValueError(f"Existing extraction differs: {target}")
    else:
        temp = target.with_name(target.name + ".partial")
        with temp.open("xb") as output:
            try:
                while remaining:
                    chunk = stream.read(min(remaining, 1024 * 1024))
                    if not chunk:
                        raise ValueError(f"Truncated extent: {target}")
                    output.write(chunk)
                    digest.update(chunk)
                    remaining -= len(chunk)
            except Exception:
                output.close()
                temp.unlink()
                raise
        temp.rename(target)
    entry["sha256"] = digest.hexdigest()
    with target.open("rb") as extracted:
        entry["header_hex"] = extracted.read(32).hex(" ")


def elf_report(path):
    data = path.read_bytes()
    if data[:7] != b"\x7fELF\x01\x01\x01":
        raise ValueError(f"Expected ELF32 little endian: {path}")
    _, kind, machine, _, entry, phoff, shoff, flags, _, phsize, phnum, shsize, shnum, names = struct.unpack_from("<16sHHIIIIIHHHHHH", data)
    segments = []
    for index in range(phnum):
        fields = struct.unpack_from("<8I", data, phoff + index * phsize)
        segments.append(dict(zip(("type", "offset", "vaddr", "paddr", "filesz", "memsz", "flags", "align"), fields)))
    headers = [struct.unpack_from("<10I", data, shoff + i * shsize) for i in range(shnum)]
    sections, symbols = [], {}
    strings = data[headers[names][4]:sum(headers[names][4:6])] if headers else b""
    for fields in headers:
        start, section_type, _, _, offset, size, link, _, _, entsize = fields
        name = strings[start:].split(b"\0", 1)[0].decode("ascii", "replace")
        sections.append(dict(zip(("name", "type", "flags", "vaddr", "offset", "size", "link", "info", "align", "entsize"), (name, *fields[1:]))))
        if section_type in (2, 11) and entsize >= 16:
            table = headers[link]
            strtab = data[table[4]:sum(table[4:6])]
            symbols[name] = [
                dict(name=strtab[n:].split(b"\0", 1)[0].decode("ascii", "replace"),
                     addr=address, size=length, info=info, section=section)
                for n, address, length, info, _, section in
                (struct.unpack_from("<IIIBBH", data, pos) for pos in range(offset, offset + size, entsize))
            ]
    return dict(type=kind, machine=machine, entry=entry, flags=flags, segments=segments, sections=sections, symbols=symbols)


def disc_boot(stream, files):
    paths = {item["path"].casefold(): item for item in files}
    cnf_entry = paths.get("system.cnf")
    if cnf_entry is None or cnf_entry["bytes"] > 65536:
        raise ValueError("Missing or oversized SYSTEM.CNF")
    cnf = read_at(stream, cnf_entry["lba"] * SECTOR, cnf_entry["bytes"]).decode("ascii")
    fields = {}
    for line in cnf.splitlines():
        key, separator, value = line.partition("=")
        if separator:
            fields[key.strip().upper()] = value.strip()
    boot = re.fullmatch(r"cdrom0:\\([A-Za-z0-9_]+[.][A-Za-z0-9]+);1",
                        fields.get("BOOT2", ""), re.IGNORECASE)
    if boot is None or boot[1].casefold() not in paths:
        raise ValueError("SYSTEM.CNF does not point to an existing root boot file")
    return boot[1].upper(), fields, cnf


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    parser.add_argument("--identify-only", action="store_true",
                        help="report the boot file and disc edition without extracting")
    args = parser.parse_args()
    project = Path(__file__).resolve().parents[1]
    root = project / "extracted"
    report = project / "reports"
    before = args.iso.stat()
    with args.iso.open("rb") as stream:
        volume, files = inventory(stream, before.st_size)
        executable, fields, cnf = disc_boot(stream, files)
        edition = {"SLES_509.22": "PAL SLES-50922", "SLUS_203.91": "NTSC-U SLUS-20391"}.get(
            executable, "Unknown edition")
        if args.identify_only:
            print(json.dumps(dict(edition=edition, executable=executable, volume=volume,
                                  revision=fields.get("VER"), video_mode=fields.get("VMODE"),
                                  pal_build_input=executable == "SLES_509.22"), indent=2))
            return
        if executable != "SLES_509.22" or not any(item["path"] == executable for item in files):
            parser.error(f"{edition}: extraction for the current build requires PAL SLES-50922")
        for item in files:
            extract(stream, root, item)
        stream.seek(0)
        sha256 = hashlib.file_digest(stream, "sha256").hexdigest()
    after = args.iso.stat()
    if (before.st_size, before.st_mtime_ns) != (after.st_size, after.st_mtime_ns):
        raise ValueError("Source ISO changed during inspection")
    report.mkdir(exist_ok=True)
    (report / "disc.json").write_text(json.dumps(dict(source=str(args.iso), size=before.st_size, sha256=sha256, volume=volume, system_cnf=cnf, files=files), indent=2) + "\n", encoding="utf-8")
    (report / "elf.json").write_text(json.dumps(elf_report(root / "SLES_509.22"), indent=2) + "\n", encoding="utf-8")
    print(volume, sha256, len(files), dict(Counter(Path(f["path"]).suffix for f in files)))
    print(cnf)


if __name__ == "__main__":
    main()

