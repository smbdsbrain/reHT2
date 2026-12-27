"""Проверки импортёра v3 на собственных коротких примерах."""
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import import_game as game
from resource_codec import Bundle, compile_asset
from scene_codec import scene


def unpack(data):
    magic, size = struct.unpack_from("<4sI", data)
    if magic != b"RHP3" or size % 4:
        raise ValueError("header")
    return json.loads(data[8:8+size]), data[8+size:]


class ImportTests(unittest.TestCase):
    def test_graph(self):
        def label(name):
            return name.encode("ascii").ljust(32, b"\0")
        def words(*numbers):
            return struct.pack(f"<{len(numbers)}I", *numbers)
        src = (b"B3D\0" + words(0, 6, 0, 15, 0, 1) + label("ceramic") +
               words(111, 333) + label("yard") + words(19, 1, 333) +
               label("red") + words(3) + struct.pack("<4f", 1, -3, 5, 2) + words(0, 555, 555, 222))
        index, body = unpack(scene(src))
        self.assertEqual(index, dict(schema="reht2.scene/1", materials=["ceramic"], roots=1,
                                     names=["yard", "red"], kinds=["room", "group"], nodes=[0,72]))
        self.assertEqual(struct.unpack("<13I4fI", body),
                         (0,0,0,0,0,1,1, 1,1,0,0,4,1, 1,-3,5,2, 0))
        with self.assertRaises(ValueError):
            scene(src[:-8] + words(0, 222))
        with self.assertRaises(ValueError):
            scene(bytes(24))

    def test_palette_and_layer(self):
        # A two-row palette texture with bottom-up storage and two opaque colours.
        tex = (struct.pack("<BBBHHBHHHHBB", 0,1,1,0,256,24,0,0,2,2,8,0) +
               bytes((9,13,17, 1,2,3)) + bytes(762) + bytes((1,1,0,1)))
        mask = b"MASK" + struct.pack("<HH", 4,1) + bytes(768) + bytes((129,2,5,0,129))
        lib = (b"TEXTUREFILES 1\0plank.txr noload\0" + struct.pack("<I", len(tex)) + tex +
               b"MASKFILES 1\0bolt.msk noload\0" + struct.pack("<I", len(mask)) + mask)
        index, body = unpack(compile_asset(".res", lib))
        def get(span):
            return body[span[0]:sum(span)]
        pic, = index["images"]
        self.assertEqual(pic["format"], "index8")
        self.assertEqual(get(pic["rgb"])[:6], bytes((17,13,9,3,2,1)))
        self.assertEqual(get(pic["pixels"]), bytes((0,1,1,1)))
        m, = index["masks"]
        self.assertEqual(m["usage"], "layer")
        self.assertEqual(get(m["spans"]), struct.pack("<3HBB", 0,1,2,5,0))
        layer = json.loads(compile_asset(".ovl", b"CLUSTER deck\nplank.txr\nbolt.msk\nEND\n"))
        self.assertEqual([x["kind"] for x in layer["layers"][0]["items"]], ["image", "mask"])
        with self.assertRaises(ValueError):
            compile_asset(".res", lib[:-1])

    def test_heightfield(self):
        raw = bytes(257*257*2-2) + b"\xff\xff"
        index, body = unpack(compile_asset(".raw", raw))
        self.assertEqual(index["metres"], [0,257*257*4])
        self.assertAlmostEqual(struct.unpack_from("<f", body)[0], 424.9, places=4)
        self.assertAlmostEqual(struct.unpack_from("<f", body, len(body)-4)[0], 524.9, places=4)
        with self.assertRaises(ValueError):
            compile_asset(".raw", raw[2:])

    def test_font_and_strings(self):
        glyph = bytearray(346)
        glyph[16:21] = bytes((1, 0, 0, 8, 2))
        glyph[250] = 4
        glyph[-2:] = b"\x40\xc0"
        index, body = unpack(compile_asset(".sft", glyph))
        self.assertEqual(body, b"\x40\xc0")
        self.assertEqual((index["first"], index["advances"], index["height"]), (32,[4],2))
        strings = json.loads(compile_asset(".txt", '"Порт\\040А"'.encode("cp1251")))
        self.assertEqual(strings["strings"], ["Порт А"])

    def test_settings_remove_installation(self):
        ini = b"[INSTALL]\nbase=X:\\old\nmovie=games\n[game]\nfirst=one\nlast=two\n"
        raw = compile_asset(".ini", ini)
        self.assertNotIn(b"old", raw)
        self.assertEqual(json.loads(raw)["sections"][-1]["entries"], [["first","one"],["last","two"]])

    def test_registry_and_invalid_data(self):
        self.assertEqual(set(game.FORMATS), game.EXTENSIONS | game.TRACK_FORMATS |
                         {".tech",".ini",".txt",".sft",".fon",".avi",".bne"})
        for alias in ("common/port.b3d","lights.sch","deck.res","env/hill.raw","music/track0001.wav"):
            key = game.logical_id(alias)
            self.assertNotIn(".", key)
            self.assertEqual(game.source_alias(key), alias)
        with tempfile.TemporaryDirectory() as d:
            obj = Path(d)/"demo.rpk"
            for bad in (b"opaque!!", Bundle("reht2.font/1").pack(), b"RHP3\x80\0\0\0{}"):
                obj.write_bytes(bad)
                with self.assertRaises(ValueError):
                    game.verify_object(obj, "reht2.scene/1")
            obj.write_bytes(Bundle("reht2.scene/1").pack())
            game.verify_object(obj, "reht2.scene/1")
        with self.assertRaises(ValueError):
            compile_asset(".bne", b"not AVI")

    def test_legacy_script_stands_alone(self):
        # Archive P7 ships just the script. Its --legacy path needs no v3 compiler or registry.
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            script = Path(shutil.copyfile(game.__file__, root/"import_game.py"))
            for key in game.REQUIRED:
                f = root/"source"/key
                f.parent.mkdir(parents=True, exist_ok=True)
                f.write_bytes(key.encode())
            subprocess.run([sys.executable,script,"steam",root/"source","--out",root/"out","--legacy"],
                           cwd=root,check=True,capture_output=True)
            self.assertEqual(game.verify(root/"out", "steam")[0],len(game.REQUIRED))
