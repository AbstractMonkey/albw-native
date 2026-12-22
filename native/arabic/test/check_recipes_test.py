"""check_recipes.py font_map on made-up archives: the game looks a character up by a binary search over the font's map,
so a map out of order must fail, not only one with other characters."""
from pathlib import Path
import struct
import sys
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import check_recipes  # noqa: E402

PAIRS = [(0x20, 0), (0x41, 1), (0x627, 2), (0xFE80, 3)]


def archive(pairs):
    """A recipe that is one literal piece: a CMAP block (method 2) of these code point / glyph pairs."""
    body = struct.pack("<HHHHIH", 0x20, 0xFFFF, 2, 0, 0, len(pairs)) + b"".join(struct.pack("<HH", *p) for p in pairs)
    block = b"CMAP" + struct.pack("<I", 8 + len(body)) + body
    return struct.pack("<II", len(block), check_recipes.LITERAL) + block


class FontMap(unittest.TestCase):
    def test_in_order(self):
        self.assertEqual(check_recipes.font_map("made-up", archive(PAIRS)), dict(PAIRS))

    def test_two_records_swapped(self):
        for i in range(len(PAIRS) - 1):
            swapped = PAIRS[:i] + [PAIRS[i + 1], PAIRS[i]] + PAIRS[i + 2:]
            with self.subTest(i), self.assertRaisesRegex(AssertionError, "not in order"):
                check_recipes.font_map("made-up", archive(swapped))

    def test_one_character_twice(self):
        with self.assertRaisesRegex(AssertionError, "not in order"):
            check_recipes.font_map("made-up", archive(PAIRS[:2] + PAIRS[1:]))


if __name__ == "__main__":
    unittest.main()
