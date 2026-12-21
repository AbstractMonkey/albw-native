"""Validate the embedded translation against its index without a ROM.

recipes.bin / index.inc: the European ROM's archives (and Archive/ files, the same in both ROMs).
recipes_usa.bin / index_usa.inc: the American ROM's US/ and US_English/ archives; their copies from
0x80000000 | k read the European recipe of the same archive (archive.c), so both sets are rebuilt together:
index_usa.inc's first line names the recipes.bin it was made from."""
import csv
from pathlib import Path
import struct
import zlib

FROM_EU = 0x80000000
LITERAL = 0xFFFFFFFF


def rows(path):
    for line in path.read_text().splitlines():
        if line.startswith("/*"):
            continue
        name, *fields = next(csv.reader([line.strip().strip("{},")], skipinitialspace=True))
        yield name, [int(x.rstrip("u"), 0) for x in fields]


def check_set(blob, index, pools=None):
    """Every recipe of index in blob: name -> its instructions. pools: the European set's, for a USA set."""
    offset = 0
    found = {}
    for path, fields in index:
        start, size, length, packed, raw, output, crc = fields
        assert path not in found and packed > 0 and crc <= 0xffffffff, path
        assert start == offset and size > 0, path
        offset += size
        stream = zlib.decompressobj()
        ops = stream.decompress(blob[start:offset])
        assert stream.eof and not stream.unused_data and len(ops) == length, path
        pool = pools["EU" + path[2:]] if pools is not None else None
        pos = written = 0
        while pos < length:
            count, source = struct.unpack_from("<II", ops, pos)
            pos += 8
            if source == LITERAL:
                pos += count
            elif pool is not None and source & FROM_EU:
                assert (source & ~FROM_EU) + count <= len(pool), path
            else:
                assert source + count <= raw, path
            written += count
        assert pos == length and written == output, path
        found[path] = ops
    assert offset == len(blob)
    return found


def check():
    root = Path(__file__).parent
    blob = (root / "recipes.bin").read_bytes()
    eu = check_set(blob, rows(root / "index.inc"))
    assert len(eu) == 29
    shared = [p for p in eu if not p.startswith(("EU/", "EU_"))]
    print(f"Arabic recipes: {len(eu)} archives, {len(blob)} bytes validated")

    guard = (root / "index_usa.inc").read_text().splitlines()[0]
    want = f"/* from recipes.bin of {len(blob)} bytes, CRC-32 0x{zlib.crc32(blob):08x}:"
    assert guard.startswith(want), "index_usa.inc / recipes_usa.bin were made from another recipes.bin: rebuild them"
    usa_blob = (root / "recipes_usa.bin").read_bytes()
    index = list(rows(root / "index_usa.inc"))
    # US/ and US_English/ only, each with its European recipe (the copies' source); with the shared ones, the
    # American ROM gets an Arabic archive wherever the European one does
    assert all(p.startswith(("US/", "US_English/")) and "EU" + p[2:] in eu for p, _ in index)
    usa = check_set(usa_blob, index, eu)
    assert sorted("EU" + p[2:] for p in usa) == sorted(p for p in eu if p not in shared)
    print(f"Arabic USA recipes: {len(usa)} archives (+{len(shared)} shared), {len(usa_blob)} bytes validated")


if __name__ == "__main__":
    check()
