"""Проверки сборщика без установки игры или сторонних пакетов."""
import io
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import build_harbor as pack
from resource_codec import Bundle


class Artwork:
    @staticmethod
    def sprite_spans(*args):
        return struct.pack("<HHHH", 0, 0, 1, 123)

    @staticmethod
    def paint(role, ident, fmt, width, height, mips, palette, key):
        assert key == 7
        return {"pixels": b"Y"*8, "mips": b"Z"*2}


class Generator(unittest.TestCase):
    def setUp(self):
        self.src = Bundle(pack.LIBRARY)
        # Deliberately unreadable image data. Even a failed read would abort the test.
        self.src.index.update(images=[dict(id="island", width=2, height=2, format="rgb565",
                                           pixels=[900, 8], mips=[908, 2])],
                              materials=[dict(image=0, sampling="transparent", color=1)],
                              masks=[dict(id="pointer", width=1, height=1, format="rgb555", spans=[999, 8])],
                              clips=[dict(wav=self.src.add(b"audio"))])
        self.src.add(b"discarded data")

    def rewrite(self, artist=Artwork):
        result = pack.repaint(io.BytesIO(self.src.pack()), "libraries/test", artist, [0, 7])
        self.assertNotIn(b"discarded data", result)
        stream = io.BytesIO(result)
        doc, start = pack.read_library(stream)
        self.assertEqual(pack.read_blob(stream, start, doc["clips"][0]["wav"]), b"audio")
        return {key: pack.read_blob(stream, start, doc["images"][0][key]) for key in ("pixels", "mips")}

    def test_new_storage(self):
        self.assertEqual(self.rewrite(), dict(pixels=b"Y"*8, mips=b"Z"*2))

    def test_wrong_chain_length(self):
        self.src.index["images"][0]["mips"][1] = 4
        with self.assertRaises(ValueError):
            self.rewrite()

    def test_artwork(self):
        try:
            import harbor_art
        except ModuleNotFoundError as e:
            if e.name not in ("numpy", "PIL"):
                raise
            self.skipTest("Генератору нужны NumPy и Pillow")
        self.assertEqual(self.rewrite(harbor_art), self.rewrite(harbor_art))
        self.assertEqual(len(harbor_art.menu_palette()), 768)
        for fmt in ("rgb565", "rgb555", "argb4444", "rg8"):
            raw = harbor_art.paint("libraries/env/sample", "tree0", fmt, 32, 32, False, None, 7)
            self.assertEqual(len(raw["pixels"]), 2048)
            if fmt == "rgb565":
                self.assertEqual(raw["pixels"][:2], b"\x07\x00")
        spans = harbor_art.sprite_spans("pause", "rgb555", 300, 24, None)
        pos = 0
        while pos < len(spans):
            y, x, n = struct.unpack_from("<HHH", spans, pos)
            self.assertTrue(y < 24 and x+n <= 300 and 0 < n <= 127)
            pos += 6+2*n
        self.assertEqual(pos, len(spans))


if __name__ == "__main__":
    unittest.main()
