"""Validate the embedded translation against its index without a ROM."""
import csv
from pathlib import Path
import struct
import zlib


def check():
    root = Path(__file__).parent
    blob = (root / "recipes.bin").read_bytes()
    offset = 0
    paths = set()
    for line in (root / "index.inc").read_text().splitlines():
        path, *fields = next(csv.reader([line.strip().strip("{},")], skipinitialspace=True))
        start, size, length, packed, raw, output, crc = (int(x.rstrip("u"), 0) for x in fields)
        assert path not in paths and packed > 0 and crc <= 0xffffffff, path
        paths.add(path)
        assert start == offset and size > 0, path
        offset += size
        stream = zlib.decompressobj()
        ops = stream.decompress(blob[start:offset])
        assert stream.eof and not stream.unused_data and len(ops) == length, path
        pos = written = 0
        while pos < length:
            count, source = struct.unpack_from("<II", ops, pos)
            pos += 8
            if source == 0xffffffff:
                pos += count
            else:
                assert source + count <= raw, path
            written += count
        assert pos == length and written == output, path
    assert offset == len(blob) and len(paths) == 29
    print(f"Arabic recipes: {len(paths)} archives, {offset} bytes validated")


if __name__ == "__main__":
    check()
