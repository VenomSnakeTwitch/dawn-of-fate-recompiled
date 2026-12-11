"""Extract bounded VisKit resource records from the local PAL menu archives."""
import gzip
import hashlib
import re
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parents[1] / "extracted"
RECORD = re.compile(rb"B(.{4})(\.\./[a-zA-Z0-9_/. \\-]+\0)(?=e2w\xba)", re.S)
ARCHIVES = ("MENU.PCK", "DATA/FIRST.PCK")
SIGNATURE = b"e2w\xba"


def texture_shape(path, payload):
    if path.suffix.lower() != ".rgb":
        return None
    name = path.name.encode("ascii") + b"\0"
    start = payload.find(name)
    if start < 0:
        return None
    body = payload[start + len(name):]
    header = body[:39]
    return (header, len(body)) if len(header) == 39 else None


def extract_menu_assets():
    extracted = set()
    texture_sizes = {}
    for archive in ARCHIVES:
        data = gzip.decompress((ROOT / archive).read_bytes())
        records = [match for match in RECORD.finditer(data)
                   if int.from_bytes(match[1], "little") == len(match[2])]
        if (not data.startswith(SIGNATURE) or not records or records[0].start() != 16
                or len(records) != int.from_bytes(data[12:16], "little")):
            raise ValueError(f"Unexpected VisKit directory in {archive}")

        for index, record in enumerate(records):
            guest_path = PurePosixPath(record[2][3:-1].decode("ascii").replace("\\", "/"))
            key = guest_path.as_posix().casefold()
            if guest_path.parts[0] != "rom" or ".." in guest_path.parts or key in extracted:
                raise ValueError(f"Unexpected or duplicate asset path: {guest_path}")
            extracted.add(key)
            last = index + 1 == len(records)
            end = len(data) if last else records[index + 1].start()
            payload = data[record.end():end]
            shape = texture_shape(guest_path, payload)
            if last:
                # Match the EOF-delimited record to independently bounded peers.
                if shape is None or texture_sizes.get(shape[0]) != {shape[1]}:
                    raise ValueError(f"Unverified final texture boundary in {archive}: {guest_path}")
            elif shape is not None:
                texture_sizes.setdefault(shape[0], set()).add(shape[1])
            output = ROOT / guest_path
            if output.exists():
                if output.read_bytes() != payload:
                    raise FileExistsError(output)
            else:
                output.parent.mkdir(parents=True, exist_ok=True)
                with output.open("xb") as stream:
                    stream.write(payload)
            print(f"{archive} {guest_path} {len(payload)} {hashlib.sha256(payload).hexdigest()}")



if __name__ == "__main__":
    extract_menu_assets()
