"""Offline matrix validation. No installations, external data or browsers."""
import csv
import json
from pathlib import Path
import struct
import tempfile
import unittest

from coverage_inventory import b3d, chunks
import matrix as m


class InventoryTests(unittest.TestCase):
    def test_subtree(self):
        rows = [(0, "A", 0, 0), (0, "A", 2, 4), (1, "N", 5, 8),
                (2, "N", 0, 12), (1, "N", 0, 16), (0, "B", 0, 20)]
        tree = list(m.subtree(rows, 1))
        self.assertEqual([x[:2] for x in tree], [(1, "-"), (2, 1), (3, 2), (4, 1)])
        self.assertEqual(list(m.subtree(rows, 10)), [])
        with self.assertRaises(ValueError):
            list(m.subtree([rows[1], rows[3]], 0))

    def test_bad_way_length(self):
        with self.assertRaises(ValueError):
            list(chunks(struct.pack("<4sI", b"TEST", 1) + b"x"))

    def test_repeated_roots_and_trailer(self):
        # Minimal scene with two identically named type-0 roots.
        root = struct.pack("<I32sI11II", 333, b"thing", 0, *([0]*11), 555)
        body = struct.pack("<I", 111) + root*2 + struct.pack("<I", 222)
        words = len(body)//4
        header = struct.pack("<4s6I", b"b3d\0", words+7, 6, 1, 7, words, 0)
        with tempfile.TemporaryDirectory() as tmp:
            file = Path(tmp, "sample.b3d")
            file.write_bytes(header + body)
            rows, materials = b3d(file)
            self.assertEqual(materials, 0)
            self.assertEqual([r[:3] for r in rows], [(0, "thing", 0)]*2)
            self.assertNotEqual(rows[0][3], rows[1][3])
            file.write_bytes(header + body[:-4] + bytes(4))
            with self.assertRaises(ValueError):
                b3d(file)

    def test_wheel_inventory(self):
        data = json.loads((m.ROOT / "inventory.json").read_text("utf8"))
        rigs = [m.wheel_mounts(data, r[0], r[-1]) for r in data["tech"]]
        self.assertEqual(sum(len(rows) for rows, _ in rigs), 204)
        self.assertEqual(sum(n for _, n in rigs), 182)
        self.assertEqual(rigs[21][0][5], ("ZilRWheel5Space", True))
        self.assertEqual(rigs[25][0][4], ("StormRAddWheel4Space", False))
        original = data["b3d"]["COMMON.TRUCKS"]["roots"]
        for key in ["ZilRWheel0Space", "ZilRAddWheel0Space", "ZilRWheel7Space"]:
            with self.subTest(key=key), self.assertRaises(ValueError):
                data["b3d"]["COMMON.TRUCKS"]["roots"] = original + [[key, 24]]
                m.wheel_mounts(data, "ZilR", 0)

    def test_reference_tables(self):
        data = json.loads((m.ROOT / "inventory.json").read_text("utf8"))
        self.assertEqual(len(data["b3d"]), 45)
        self.assertEqual(sum(sum(f["kinds"].values()) for f in data["b3d"].values()), 196510)
        self.assertEqual(sum(len(f["roots"]) for f in data["b3d"].values()), 9631)
        for file, text in m.reference_tables(data).items():
            self.assertEqual((m.ROOT / file).read_text("utf8"), text, file)


class MatrixTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.groups, cls.tasks, cls.types = m.catalogue()

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.path = self.root / "results.tsv"
        (self.root / "evidence").mkdir()
        for source in ("original", "actual"):
            (self.root / "evidence" / (source + ".md")).write_text(source, encoding="utf8")
        self.row = ["CB-01", "gog", "arcade", "win32", "match",
                    "evidence/original.md", "evidence/actual.md", "run-1", "test"]

    def log(self, *rows):
        with self.path.open("w", encoding="utf8", newline="") as stream:
            csv.writer(stream, delimiter="\t").writerows([m.FIELDS, *rows])
        return m.results(self.tasks, self.path)

    def test_live_matrix(self):
        m.results(self.tasks, m.ROOT / "results.tsv")
        self.assertLessEqual(m.expectations().keys(), self.tasks.keys())
        self.assertIn("доплат", m.expectations()["DEAL-05"])
        for keys, sources, _ in m.table("EXPECTATIONS.md"):
            if keys != "ID":
                for key in keys.split():
                    self.assertLessEqual(set(sources.split()), set(self.tasks[key].sources.split()))
        for group in "HUD CB CUT DEAL HIRE RING LAW WORLD SPORT".split():
            self.assertIn(group+"-01", self.tasks)
        self.assertEqual(len([k for k in self.tasks if k.startswith("PAIR.")]), 182)
        self.assertEqual(len([k for k in self.tasks if k.startswith("TECH.")]), 43)
        self.assertIn("TRUCK.COMMON.TRUCKS.3405", self.tasks["TECH.40"].title)
        self.assertIn("SELL.SEMIPLATFORM", self.tasks)
        self.assertNotIn("VAR.SEMIPLATFORM", self.tasks)

    def test_hitch_combinations(self):
        for key,count in (("LINK.",572),("RIG.",52)):
            items=[v for k,v in self.tasks.items() if k.startswith(key)]
            self.assertEqual(len(items),count)
            self.assertTrue(all(v.group=="HITCH" and len(list(v.cells()))==12 for v in items))
        self.assertIn("RENAULT_TRACTOR1 + SEMITANK1",self.tasks["LINK.095.147"].title)
        self.assertIn("SEMITRAILER_MODULE",self.tasks["RIG.26.39"].title)
        self.assertIn("RIG.37.42",self.tasks)
        self.assertNotIn("RIG.39.26",self.tasks)

    def test_tankers(self):
        items=[v for k,v in self.tasks.items() if k.startswith("BULK.")]
        self.assertEqual(len(items),56)
        self.assertTrue(all(v.group=="OIL" and len(list(v.cells()))==12 for v in items))
        self.assertIn("АЗС № 23",self.tasks["BULK.1201.17"].title)
        self.assertIn("АЗС № 35",self.tasks["BULK.1401.28"].title)
        self.assertFalse(any("№ 34" in v.title for v in items))

    def test_cargo_pairs(self):
        pairs=[k for k in self.tasks if k.startswith("DUO.")]
        self.assertEqual(len(pairs),228)
        self.assertIn("MILK + LIVECHICKEN",self.tasks["DUO.21.043.059"].title)
        self.assertNotIn("DUO.21.059.043",self.tasks)
        self.assertTrue(all(self.tasks[k].group=="ORDER" for k in pairs))

    def test_mode_separation(self):
        self.assertEqual(len(list(self.tasks["CB-01"].cells())), 12)
        self.assertEqual(len(list(self.tasks["SPORT-01"].cells())), 6)
        for case in m.NETWORK_CASES:
            self.assertEqual(self.tasks[case].modes(), ("network",))
        for item in m.select(self.tasks, "check_point1"):
            if item.kind == "NODE":
                self.assertEqual("network" in item.modes(), ".MENV." in item.key)
        self.assertEqual(self.tasks["PACK.MTB.TB.RES"].modes(), ("network",))

    def test_ledger(self):
        records = self.log(self.row)
        self.assertEqual(m.summary(self.tasks["CB-01"], records), {"match": 1, "open": 11})
        with self.assertRaises(ValueError):
            self.log(self.row, self.row)
        for i, bad in [(0, "CB-999999"), (1, "unknown"), (2, "network"), (3, "all"),
                       (4, "done"), (5, "-"), (5, "../outside.md"), (5, self.row[6]),
                       (6, "evidence/no-file.md"), (7, "-"), (8, "")]:
            row = self.row.copy()
            row[i] = bad
            with self.subTest(i=i, bad=bad), self.assertRaises(ValueError):
                self.log(row)

    def test_one_sided_result(self):
        self.row[4:6] = ["internal", "-"]
        records = self.log(self.row)
        self.assertEqual(m.summary(self.tasks["CB-01"], records), {"internal": 1, "open": 11})
        (self.root / "evidence/actual.md").write_text("original", encoding="utf8")
        self.row[4:6] = ["match", "evidence/original.md"]
        with self.assertRaises(ValueError):
            self.log(self.row)

    def test_exports(self):
        records = self.log(self.row)
        target = self.root / "export.tsv"
        for expanded, n in [(False, 1), (True, 12)]:
            m.export(target, [self.tasks["CB-01"]], records, expanded)
            with target.open(encoding="utf-8-sig", newline="") as stream:
                rows = list(csv.DictReader(stream, delimiter="\t"))
            self.assertEqual(len(rows), n)
            self.assertEqual(rows[0]["id"], "CB-01")
            self.assertEqual(rows[0]["verdict"] if expanded else rows[0]["match"],
                             "match" if expanded else "1")
        target = self.root / "report.html"
        m.dashboard(target, self.groups, self.tasks, self.types, records)
        page = target.read_text("utf8")
        payload = json.loads(page.split('id="data">', 1)[1].split("</script>", 1)[0])
        self.assertEqual(len(payload["rows"]), len(self.tasks))
        self.assertEqual(payload["records"][0]["id"], "CB-01")


if __name__ == "__main__":
    unittest.main()
