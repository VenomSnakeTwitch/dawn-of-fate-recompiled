import argparse
import struct
from pathlib import Path


def extract_romver(image: bytes) -> bytes:
    entry = struct.Struct("<10sHI")
    for directory in range(0, len(image) - 2 * entry.size + 1, entry.size):
        first, _, reset_size = entry.unpack_from(image, directory)
        second, _, directory_size = entry.unpack_from(image, directory + entry.size)
        if first.rstrip(b"\0") != b"RESET" or second.rstrip(b"\0") != b"ROMDIR":
            continue
        if (reset_size + 15) & ~15 != directory or directory_size < 3 * entry.size:
            continue
        end = directory + directory_size
        if end > len(image):
            continue
        offset = 0
        for cursor in range(directory, end - entry.size + 1, entry.size):
            name, _, size = entry.unpack_from(image, cursor)
            if not name[0] or offset + size > len(image):
                break
            if name.rstrip(b"\0") == b"ROMVER" and size == 16:
                return image[offset:offset + size]
            offset += (size + 15) & ~15
    raise ValueError("No 16-byte ROMVER file found in the BIOS ROM directory")


def main():
    parser = argparse.ArgumentParser(description="Extract ROMVER from a local PS2 BIOS dump")
    parser.add_argument("bios", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    version = extract_romver(args.bios.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as output:
        output.write(version)
    print(version.rstrip(b"\0\n").decode("ascii"))


if __name__ == "__main__":
    main()
