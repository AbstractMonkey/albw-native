"""Validate the embedded translation against its index without a ROM.

recipes.bin / index.inc: the European ROM's archives (and Archive/ files, the same in both ROMs).
recipes_usa.bin / index_usa.inc: the American ROM's US/ and US_English/ archives; their copies from
0x80000000 | k read the European recipe of the same archive (archive.c), so both sets are rebuilt together:
index_usa.inc's first line names the recipes.bin it was made from.

The font of both RegionBoot.szs is checked too: its characters are the ones in FONT_LIST, which the player's name box
goes by (platform/name_chars.c)."""
import csv
from pathlib import Path
import struct
import zlib

FROM_EU = 0x80000000
LITERAL = 0xFFFFFFFF
# one U+XXXX per line, sorted: the Arabic font's characters (SPEC-player-names-i18n 2.3)
FONT_LIST = Path(__file__).parent.parent / "platform/test/data/messagefont_ar.txt"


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


def known_bytes(ops, pool=None):
    """An archive's bytes as far as the recipes hold them, and a mask of the ones they do (the rest is the ROM's)."""
    out, known = bytearray(), bytearray()
    pos = 0
    while pos < len(ops):
        count, source = struct.unpack_from("<II", ops, pos)
        pos += 8
        if source == LITERAL:
            piece = ops[pos:pos + count]
            pos += count
        elif pool is not None and source & FROM_EU:
            piece = pool[source & ~FROM_EU:][:count]
        else:
            piece = None
        out += piece if piece is not None else bytes(count)
        known += bytes([piece is not None]) * count
    return bytes(out), bytes(known)


def blocks(data, known, magic):
    """Where each font block <magic> starts whose 4-byte name the recipes hold."""
    at = data.find(magic)
    while at >= 0:
        if all(known[at:at + 4]):
            yield at
        at = data.find(magic, at + 1)


def font_map(path, ops, pool=None):
    """The archive's one font character map: code point -> glyph index."""
    data, known = known_bytes(ops, pool)
    at, = blocks(data, known, b"CMAP")
    size, first, last, method, _, following, count = struct.unpack_from("<IHHHHIH", data, at + 4)
    assert all(known[at:at + size]), f"{path}: part of the font's character map is the ROM's"
    assert method == 2 and following == 0 and size >= 22 + 4 * count, path
    pairs = [struct.unpack_from("<HH", data, at + 22 + 4 * k) for k in range(count)]
    # the game finds a character by a binary search over these
    assert all(a[0] < b[0] for a, b in zip(pairs, pairs[1:])), f"{path}: the font's character map is not in order"
    chars = dict(pairs)
    assert all(first <= c <= last for c in chars) and 0xFFFF not in chars.values(), path
    return chars


def check_fonts(eu, usa):
    """Both RegionBoot.szs hold the same font characters, exactly those of FONT_LIST."""
    pool = eu["EU/RegionBoot.szs"]
    chars = font_map("EU/RegionBoot.szs", pool)
    assert font_map("US/RegionBoot.szs", usa["US/RegionBoot.szs"], pool) == chars, "the two Arabic fonts differ"
    lines = FONT_LIST.read_text().splitlines()
    listed = [int(line[2:], 16) for line in lines]
    assert lines == [f"U+{c:04X}" for c in listed] and listed == sorted(set(listed)), f"{FONT_LIST.name}: not a sorted list"
    odd = sorted(set(listed) ^ set(chars))
    assert not odd, f"{FONT_LIST.name} and the Arabic font differ: " + " ".join(f"U+{c:04X}" for c in odd)
    # a character the font lacks draws its alternate glyph (FINF): glyph 0, the space, and no other character's
    assert [c for c, glyph in chars.items() if glyph == 0] == [0x20], "glyph 0 is not the space alone"
    data, known = known_bytes(usa["US/RegionBoot.szs"], pool)
    at, = blocks(data, known, b"FINF")
    assert all(known[at:at + 16]) and struct.unpack_from("<H", data, at + 14)[0] == 0, "the alternate glyph is not 0"
    missing = [c for c in range(0xFE80, 0xFEF5) if c not in chars]   # every form the game's text shaping makes
    assert not missing, "the Arabic font lacks " + " ".join(f"U+{c:04X}" for c in missing)
    print(f"Arabic font: {len(chars)} characters, the same for both ROMs, as {FONT_LIST.name} lists them")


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
    check_fonts(eu, usa)


if __name__ == "__main__":
    check()
