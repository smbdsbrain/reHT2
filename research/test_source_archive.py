from io import BytesIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

from make_source import contents, extract_verified, pack, ROOT, FOLDER, PROFILE


class SourceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.entries=contents(ROOT)
        cls.raw=pack(cls.entries)

    def test_inventory(self):
        names={k.split("/",1)[1] for k in self.entries}
        self.assertTrue({"CMakeLists.txt","tests/CMakeLists.txt","examples/flat.drive","README.txt",
                         "tools/import_game.py","LICENSE",
                         "src/sim/race.cpp","include/reht2/sim/radio.hpp","tests/check_package.py"}<=names)
        self.assertFalse(any(n.startswith((".","build/","coverage/")) for n in names))
        self.assertEqual({n for n in names if n.startswith("research/")},{PROFILE,"research/input_profile.py"})
        self.assertFalse({Path(n).suffix.lower() for n in names} &
                         {".pl1",".sch",".tech",".b3d",".way",".raw",".exe",".dll",".res"})
        data=json.loads(self.entries[FOLDER+"/"+PROFILE])
        for ed in ("gog","steam"):
            self.assertEqual(set(data[ed]),{"tech","way_chunks"})

    def test_stable(self):
        self.assertEqual(self.raw,pack(dict(reversed(list(self.entries.items())))))
        with ZipFile(BytesIO(self.raw)) as archive:
            self.assertFalse(archive.testzip())
            self.assertEqual(archive.namelist(),sorted(self.entries))
            self.assertTrue(all(i.date_time==(1980,1,1,0,0,0) for i in archive.infolist()))

    def test_refuse_substitution(self):
        with TemporaryDirectory() as work:
            folder=Path(work)
            for bad in ({"../outside":b"bad"}, {FOLDER+"/CMakeLists.txt":b"invalid"}):
                with self.assertRaises(ValueError):
                    extract_verified(pack(dict(self.entries,**bad)),self.entries,folder)
            self.assertFalse((folder/"outside").exists())
            self.assertFalse((folder/FOLDER/"CMakeLists.txt").exists())

    def test_extracted_local_tree(self):
        with TemporaryDirectory() as work:
            root=extract_verified(self.raw,self.entries,Path(work))
            (root/"src/hidden.bin").write_bytes(b"fixture")
            (root/"src/.private").mkdir()
            (root/"src/.private/notes.hpp").write_bytes(b"private")
            (root/"examples/unlisted.drive").write_bytes(b"test")
            (root/"packaging/SOURCE.txt").write_bytes((root/"README.txt").read_bytes())
            self.assertEqual(self.entries,contents(root))


if __name__=="__main__":
    unittest.main()
