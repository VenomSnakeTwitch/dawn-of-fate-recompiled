"""Shard PS2Recomp's combined C++ output at generated function boundaries."""
import hashlib
import shutil
from pathlib import Path


def main():
    root = Path(__file__).resolve().parents[1]
    raw = root / "build" / "ee-lift"
    output = root / "generated" / "ee"
    output.mkdir(parents=True, exist_ok=True)
    for name in ("ps2_recompiled_functions.h", "ps2_recompiled_stubs.h", "register_functions.cpp"):
        source, destination = raw / name, output / name
        payload = source.read_bytes()
        if not destination.exists() or destination.read_bytes() != payload:
            shutil.copyfile(source, destination)

    limit = 6 * 1024 * 1024
    preamble = bytearray()
    chunk = bytearray()
    files = []
    function_count = 0

    def write_chunk():
        name = f"functions_{len(files):03}.cpp"
        path = output / name
        body = preamble + chunk
        digest = hashlib.sha256(body).digest()
        if not path.exists():
            path.write_bytes(body)
        else:
            with path.open("rb") as stream:
                unchanged = hashlib.file_digest(stream, "sha256").digest() == digest
            if not unchanged:
                path.write_bytes(body)
        files.append(name)
        chunk.clear()

    with (raw / "ps2_recompiled_functions.cpp").open("rb") as source:
        for line in source:
            if line.startswith(b"// Function: "):
                function_count += 1
                if len(chunk) >= limit:
                    write_chunk()
            if function_count:
                chunk.extend(line)
            else:
                preamble.extend(line)
    if not function_count:
        raise ValueError("PS2Recomp output contains no function boundaries")
    if chunk:
        write_chunk()
    manifest = output / "sources.txt"
    manifest.write_text("\n".join(files) + "\n", encoding="ascii")
    print(f"{function_count} function bodies split across {len(files)} translation units")


if __name__ == "__main__":
    main()

