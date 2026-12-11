"""Record linked-library, IOP, and engine leads from the extracted game."""
import json
import re
import struct
from collections import Counter
from pathlib import Path

from inspect_disc import elf_report

STRING_RE = re.compile(rb"[\x20-\x7e]{5,}")
SIGNATURE = re.compile(
    r"paradigm|terminator|renderware|gamebryo|netimmerse|havok|bink|miles|"
    r"\blib(?:dma|graph|gif|vu0|vif|ipu|sif|cdvd|pad|mc|scf|sd|snd|mpeg|"
    r"c|gcc|kernel|dev|pc|net)[\w.]*|sce(?:cd|sif|gs|vu|pad|mc|sd|ipu|"
    r"mpeg|dma|open|read|write|close)[A-Za-z0-9_]*|"
    r"\.(?:cpp|cxx|v[u]?p|vsm|mpk|pck|vpj)\b",
    re.IGNORECASE,
)


def iop_tables(data):
    tables = []
    signatures = {0x41E00000: "import", 0x41C00000: "export"}
    for offset in range(0, len(data) - 19, 4):
        word, zero, version, flags, name = struct.unpack_from("<IIHH8s", data, offset)
        if word in signatures and not zero and re.fullmatch(rb"[A-Za-z][A-Za-z0-9_]{0,7}\x00*", name):
            tables.append(dict(kind=signatures[word], name=name.rstrip(b"\0").decode(),
                               offset=offset, version=version, flags=flags))
    return tables


def iop_text_report(data, elf, tables):
    text = next(section for section in elf["sections"] if section["name"] == ".text")
    start = text["offset"]
    end = start + text["size"]
    base = text["vaddr"]
    imports = {}
    for table in tables:
        offset = table["offset"]
        if table["kind"] != "import" or not start <= offset < end:
            continue
        slot = offset + 20
        ordinals = []
        while slot + 8 <= end:
            jump, immediate = struct.unpack_from("<II", data, slot)
            if jump != 0x03E00008 or immediate >> 16 != 0x2400:
                break
            address = base + slot - start
            ordinal = immediate & 0xFFFF
            ordinals.append(dict(address=address, ordinal=ordinal))
            imports[address] = (table["name"], ordinal)
            slot += 8
        table["functions"] = ordinals

    calls = []
    for index, (word,) in enumerate(struct.iter_unpack("<I", data[start:end])):
        if word >> 26 != 3:
            continue
        address = base + index * 4
        target = ((address + 4) & 0xF0000000) | ((word & 0x03FFFFFF) << 2)
        if target in imports:
            library, ordinal = imports[target]
            calls.append(dict(address=address, target=target, library=library, ordinal=ordinal))
    return dict(entry=elf["entry"], text_vaddr=base, direct_import_calls=calls)


def iop_rom_directory(data):
    entries = []
    for offset in range(0, len(data) - 15, 16):
        name, extinfo_bytes, size = struct.unpack_from("<10sHI", data, offset)
        if not name[0]:
            break
        entries.append(dict(name=name.rstrip(b"\0").decode("ascii"),
                            extinfo_bytes=extinfo_bytes, bytes=size))
    if [entry["name"] for entry in entries[:3]] != ["RESET", "ROMDIR", "EXTINFO"]:
        raise ValueError("Unexpected IOPRP ROMDIR layout")
    file_offset = 0
    for entry in entries:
        entry["offset"] = file_offset
        end = file_offset + entry["bytes"]
        if end > len(data):
            raise ValueError(f"IOPRP entry outside image: {entry['name']}")
        entry["is_elf"] = data[file_offset:file_offset + 4] == b"\x7fELF"
        if entry["is_elf"]:
            entry["module_tables"] = iop_tables(data[file_offset:end])
        file_offset = (end + 15) & ~15
    return entries


def main():
    project = Path(__file__).resolve().parents[1]
    root = project / "extracted"
    report_dir = project / "reports"
    disc = json.loads((report_dir / "disc.json").read_text(encoding="utf-8"))
    data = (root / "SLES_509.22").read_bytes()
    strings = []
    for match in STRING_RE.finditer(data):
        value = match.group().decode("ascii").strip()
        if SIGNATURE.search(value):
            strings.append(dict(offset=match.start(), value=value))
    modules = []
    types = Counter()
    for entry in disc["files"]:
        path = root / entry["path"]
        extension = path.suffix.upper() or "(none)"
        types[extension] += 1
        if extension == ".IRX":
            module = elf_report(path)
            module_data = path.read_bytes()
            tables = iop_tables(module_data)
            text_report = iop_text_report(module_data, module, tables)
            modules.append(dict(path=entry["path"], module_tables=tables,
                                type=module["type"], machine=module["machine"],
                                sections=[section["name"] for section in module["sections"]],
                                **text_report))
    romdir = iop_rom_directory((root / "IOPRP243.IMG").read_bytes())
    findings = dict(extension_counts=dict(types.most_common()), iop_modules=modules,
                    iop_reboot_image=romdir, ee_strings=strings)
    (report_dir / "game.json").write_text(json.dumps(findings, indent=2) + "\n", encoding="utf-8")
    print(f"{len(modules)} IOP modules, {len(strings)} matching EE strings")


if __name__ == "__main__":
    main()

