"""Audit PAL EE control flow using the extracted ELF and generated C++."""
import json
import re
import struct
from collections import Counter
from pathlib import Path

from inspect_disc import elf_report

REGISTRATION = re.compile(rb"runtime\.registerFunction\((0x[0-9a-f]+),\s*(\w+)\);")
FUNCTION = re.compile(rb"^void (\w+)\(")
DISPATCH = re.compile(rb"runtime->(?:hasFunction|lookupFunction)\((0x[0-9a-f]+)u?\)")
LABEL = re.compile(rb"^label_([0-9a-f]+):")
GOTO = re.compile(rb"\bgoto label_([0-9a-f]+);")


def audit_generated(code):
    entries = {}
    duplicates = []
    for address, name in REGISTRATION.findall((code / "register_functions.cpp").read_bytes()):
        address = int(address, 16)
        name = name.decode("ascii")
        if address in entries:
            duplicates.append(dict(address=address, first=entries[address], second=name))
        entries[address] = name
    functions, labels, dispatch = set(), set(), set()
    absent_labels = []
    for name in (code / "sources.txt").read_text(encoding="ascii").splitlines():
        current, local_labels, local_gotos = None, set(), set()
        with (code / name).open("rb") as stream:
            for line in stream:
                match = FUNCTION.match(line)
                if match:
                    absent_labels.extend(dict(function=current, address=pc)
                                         for pc in sorted(local_gotos - local_labels))
                    labels.update(local_labels)
                    current = match[1].decode("ascii")
                    functions.add(current)
                    local_labels, local_gotos = set(), set()
                match = LABEL.match(line)
                if match:
                    local_labels.add(int(match[1], 16))
                local_gotos.update(int(pc, 16) for pc in GOTO.findall(line))
                dispatch.update(int(pc, 16) for pc in DISPATCH.findall(line))
        absent_labels.extend(dict(function=current, address=pc)
                             for pc in sorted(local_gotos - local_labels))
        labels.update(local_labels)
    return entries, labels, dict(
        duplicate_registrations=duplicates,
        registered_without_generated_body=sorted(set(entries.values()) - functions),
        missing_local_goto_labels=absent_labels,
        constant_dispatch_without_registration=sorted(dispatch - entries.keys()),
    )


def main():
    root = Path(__file__).resolve().parents[1]
    elf = root / "extracted" / "SLES_509.22"
    binary = elf.read_bytes()
    layout = elf_report(elf)
    text = next(section for section in layout["sections"] if section["name"] == ".text")
    start, size, offset = (text[key] for key in ("vaddr", "size", "offset"))
    entries, labels, generated = audit_generated(root / "generated" / "ee")
    kinds = Counter()
    indirect, suspicious = [], []
    for index, (word,) in enumerate(struct.iter_unpack("<I", binary[offset:offset + size])):
        pc = start + 4 * index
        opcode, rs, rt, funct = word >> 26, (word >> 21) & 31, (word >> 16) & 31, word & 63
        if opcode == 0 and funct in (8, 9):
            kind = "jalr" if funct == 9 else "jr_ra" if rs == 31 else "jr"
            indirect.append(dict(pc=pc, kind=kind, source_gpr=rs))
            continue
        if opcode in (2, 3):
            kind = "jal" if opcode == 3 else "j"
            target = ((pc + 4) & 0xF0000000) | ((word & 0x03FFFFFF) << 2)
        elif (opcode in (4, 5, 6, 7, 20, 21, 22, 23)
              or opcode == 1 and rt in (0, 1, 2, 3, 16, 17, 18, 19)
              or opcode in (16, 17, 18) and rs == 8):
            kind = "branch"
            relative = ((word & 0xFFFF) ^ 0x8000) - 0x8000
            target = (pc + 4 + 4 * relative) & 0xFFFFFFFF
        else:
            continue
        kinds[kind] += 1
        if not start <= target < start + size:
            suspicious.append(dict(pc=pc, kind=kind, target=target, issue="outside_text"))
        elif target not in entries and target not in labels:
            suspicious.append(dict(pc=pc, kind=kind, target=target, issue="no_registration_or_label"))
    report = dict(direct_instruction_counts=dict(kinds), direct_candidates_for_review=suspicious,
                  indirect_counts=dict(Counter(item["kind"] for item in indirect)),
                  indirect_sites=indirect, generated_checks=generated)
    (root / "reports" / "ee-control-flow.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"{sum(kinds.values())} direct transfers, {len(suspicious)} review candidates, {len(indirect)} indirect sites")
    print(f"Generated findings: { {name: len(items) for name, items in generated.items()} }")
    if any(generated[name] for name in ("registered_without_generated_body", "missing_local_goto_labels")):
        raise SystemExit(1)


if __name__ == "__main__":
    main()

