"""Extract VIF MPG payloads referenced by the PAL ELF DVP overlay table."""
import hashlib
import json
import struct
from pathlib import Path

from inspect_disc import elf_report

RECORD = struct.Struct("<III")


def main():
    root = Path(__file__).resolve().parents[1]
    elf = root / "extracted" / "SLES_509.22"
    binary = elf.read_bytes()
    sections = {section["name"]: section for section in elf_report(elf)["sections"]}
    vu, table, names = (sections[name] for name in (".vutext", ".DVP.ovlytab", ".DVP.ovlystrtab"))

    def contents(section):
        begin = section["offset"]
        return binary[begin:begin + section["size"]]

    if table["entsize"] != RECORD.size or table["size"] % RECORD.size:
        raise ValueError("Unexpected DVP overlay record size")
    packets, strings = contents(vu), contents(names)
    output = root / "generated" / "vu"
    records = []
    data = {}
    for index, (name_offset, source_address, destination) in enumerate(RECORD.iter_unpack(contents(table))):
        end = strings.find(b"\0", name_offset)
        if end < 0:
            raise ValueError(f"Unterminated overlay name in record {index}")
        name = strings[name_offset:end].decode("ascii")
        if not name.startswith(".DVP.overlay.") or name not in sections:
            raise ValueError(f"Unknown overlay section in record {index}: {name}")
        start = source_address - vu["vaddr"]
        if not 4 <= start < len(packets):
            raise ValueError(f"Overlay source outside .vutext in record {index}")
        command, = struct.unpack_from("<I", packets, start - 4)
        instruction_pairs = (command >> 16) & 0xFF or 256
        length = instruction_pairs * 8
        if command >> 24 & 0x7F != 0x4A or (command & 0xFFFF) * 8 != destination:
            raise ValueError(f"DVP record {index} disagrees with its VIF MPG command")
        if start + length > len(packets):
            raise ValueError(f"Truncated VIF MPG payload for record {index}")
        filename = f"mpg_{index:03d}.bin"
        payload = packets[start:start + length]
        data[filename] = payload
        records.append(dict(record=index, overlay_section=name, source_ee_address=source_address,
                            mpg_command_file_offset=vu["offset"] + start - 4,
                            destination_byte_offset=destination, instruction_pairs=instruction_pairs,
                            bytes=length, overlay_section_bytes=sections[name]["size"],
                            file=filename, sha256=hashlib.sha256(payload).hexdigest()))
    output.mkdir(parents=True, exist_ok=True)
    for filename, payload in data.items():
        path = output / filename
        if not path.exists() or path.read_bytes() != payload:
            path.write_bytes(payload)
    report = dict(overlay_names=len({record["overlay_section"] for record in records}), packets=records)
    (root / "reports" / "vu-mpg.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"{len(records)} VIF MPG payloads extracted from {report['overlay_names']} overlay names")


if __name__ == "__main__":
    main()

