"""Synthetic fixtures only. Does not require the checkouts or an installed game."""
import struct
import unittest

from audit import MASK, VAR
from compare import b3d_profile, tech, way


def chunk(tag, payload):
    return struct.pack("<4sI", tag, len(payload)) + payload + bytes(-len(payload) % 4)


class Checks(unittest.TestCase):
    def test_literal_and_comment(self):
        src = '''/* KING_VAR(X, a, 666001) */ "http://example"
                 KING_VAR(int, n, 66c010) // KING_VAR(int, n, 66c011)'''
        self.assertEqual(VAR.findall(MASK.sub(" ", src)), [("int", "66c010")])

    def test_way(self):
        data = chunk(b"WTWR", chunk(b"MNAM", b"xx\0") + chunk(b"GDAT", chunk(b"GROM", b"")))
        self.assertEqual(way(data), {"MNAM": 1, "GDAT": 1, "GROM": 1})
        for i in range(len(data)):
            with self.assertRaises(ValueError):
                way(data[:i])

    def test_way_child_bounds(self):
        for bad in (b"xx", b"RNOD\xff\xff\xff\xff", b"RSEG\x04\0\0\0"):
            with self.assertRaises(ValueError):
                way(chunk(b"WTWR", bad))
        nested = b""
        for _ in range(18):
            nested = chunk(b"GROM", nested)
        with self.assertRaises(ValueError):
            way(chunk(b"WTWR", nested))

    def test_tech(self):
        data = bytearray(57 + 2416 * 80)
        struct.pack_into("<I", data, 0, 13)
        struct.pack_into("<II", data, 21, 2416, 1)
        struct.pack_into("<f", data, 57 + 96, 123.5)
        struct.pack_into("<I", data, 57 + 144, 7)
        stats, mass = tech(data)
        self.assertEqual(mass, [123.5])
        self.assertEqual(stats["gears_u32"], {7: 1})
        self.assertTrue(stats["zero_unused"])
        with self.assertRaises(ValueError):
            tech(data[:-1])
        struct.pack_into("<I", data, 25, 81)
        with self.assertRaises(ValueError):
            tech(data)

    def test_b3d_words(self):
        data = struct.pack("<4s5I", b"b3d\0", 8, 6, 1, 7, 1) + bytes(8)
        self.assertTrue(b3d_profile(data))
        self.assertFalse(b3d_profile(data[:-1]))
        self.assertFalse(b3d_profile(bytes(8)))


if __name__ == "__main__":
    unittest.main()
