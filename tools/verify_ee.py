"""Record address coverage and VU sections for the generated EE baseline."""
import hashlib
import json
import re
import struct
import tomllib
from pathlib import Path

from inspect_disc import elf_report

INSTRUCTION = re.compile(rb"^\s*// (0x[0-9a-f]+): (0x[0-9a-f]+)\b", re.IGNORECASE)
DIAGNOSTIC = re.compile(rb"// (?:Unhandled|Unimplemented|Unknown jump table target|TODO)\b")
INVALID_VI = re.compile(rb"ctx->vi\[(?:1[6-9]|[2-9][0-9]|[1-9][0-9]{2,})\]")
REGISTER = re.compile(rb"runtime\.registerFunction\((0x[0-9a-f]+),")


def main():
    root = Path(__file__).resolve().parents[1]
    elf = root / "extracted" / "SLES_509.22"
    binary = elf.read_bytes()
    layout = elf_report(elf)
    text = next(section for section in layout["sections"] if section["name"] == ".text")
    start, size, offset = (text[key] for key in ("vaddr", "size", "offset"))
    seen = bytearray(size // 4)
    code = root / "generated" / "ee"
    units = (code / "sources.txt").read_text(encoding="ascii").splitlines()
    diagnostics = []
    function_count = 0

    for unit in units:
        pc = None
        with (code / unit).open("rb") as source:
            for number, line in enumerate(source, 1):
                if line.startswith(b"// Function: "):
                    function_count += 1
                    pc = None
                match = INSTRUCTION.match(line)
                if match:
                    pc, raw = (int(value, 16) for value in match.groups())
                    if start <= pc < start + size and not (pc - start) % 4:
                        if raw == struct.unpack_from("<I", binary, offset + pc - start)[0]:
                            seen[(pc - start) // 4] = 1
                        else:
                            diagnostics.append(dict(unit=unit, line=number, pc=pc, detail="Instruction word differs from ELF"))
                    else:
                        diagnostics.append(dict(unit=unit, line=number, pc=pc, detail="Instruction outside EE .text"))
                if DIAGNOSTIC.search(line) or INVALID_VI.search(line):
                    diagnostics.append(dict(unit=unit, line=number, pc=pc, detail=line.decode().strip()))

    registered = {int(value, 16) for value in REGISTER.findall((code / "register_functions.cpp").read_bytes())}
    with (root / "tools" / "sles-50922.toml").open("rb") as config_file:
        config = tomllib.load(config_file)
    required_entries = {layout["entry"], *config["general"]["additional_function_starts"]}
    missing_entries = required_entries - registered
    if missing_entries:
        addresses = ", ".join(f"0x{address:08X}" for address in sorted(missing_entries))
        raise ValueError(f"Required PAL EE entrypoints are absent from registration: {addresses}")
    vu = []
    for section in layout["sections"]:
        name = section["name"]
        if name == ".vutext" or name.startswith(".DVP."):
            begin = section["offset"]
            payload = binary[begin:begin + section["size"]]
            vu.append(dict(name=name, file_offset=begin, bytes=len(payload),
                           sha256=hashlib.sha256(payload).hexdigest()))
    ranges = []
    for match in re.finditer(rb"\0+", seen):
        ranges.append([start + match.start() * 4, start + match.end() * 4])
    missing_nonzero = [
        pc for first, last in ranges for pc in range(first, last, 4)
        if struct.unpack_from("<I", binary, offset + pc - start)[0]
    ]
    result = dict(entry=layout["entry"], function_bodies=function_count, translation_units=len(units),
                  registered_addresses=len(registered), text_words=len(seen), matching_words=sum(seen),
                  unrepresented_ranges_end_exclusive=ranges, unrepresented_nonzero_words=missing_nonzero,
                  generator_diagnostics=diagnostics,
                  vu_sections=vu)
    (root / "reports" / "ee-coverage.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(f"{function_count} bodies, {sum(seen)}/{len(seen)} .text words matched, {len(missing_nonzero)} unmatched nonzero words, {len(diagnostics)} diagnostics")


if __name__ == "__main__":
    main()

