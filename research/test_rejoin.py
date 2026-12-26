import math
import struct
import unittest

from compare_rejoin import (CONTROL, brackets, cab, compare, compare_path, ref, status,
                            validate, verify_matrix)


class RejoinTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(ref.EVIDENCE/"rejoin-reht2.json")
        self.steam=self.report["results"]["steam"]

    def test_physical(self):
        # Empty marker and licence arrays, one three-byte field, six doubles,
        # three flags, three integers and one double before the body matrix.
        prefix=bytes(122+8+4)+struct.pack("<I",3)+b"AB\0"+bytes(48+3+20)
        block=prefix+struct.pack("<12d",1,0,0,0,-1,0,0,0,-1,100,200,30)
        self.assertEqual(cab(129,block),[100.,200.,30.,-math.pi/2])
        self.assertIsNone(cab(128,block))
        self.assertIsNone(cab(128,b""))
        for flags,data in ((130,block),(129,block[:-1]),(129,prefix+bytes(96)),
                           (129,block[:-8]+struct.pack("<d",math.nan))):
            with self.assertRaises(ValueError):
                cab(flags,data)

    def test_tolerances(self):
        rows=[[1,90,120000,0,0,0]]
        self.assertEqual(compare(rows,[[122000,60,80,0,120000]])["matched"],1)
        for actual in (None,[122001,0,0,0,120000],[122000,60,80,1,120000]):
            self.assertEqual(compare(rows,[actual])["matched"],0)
        for bad in ([],[[10000,0,0,0,0]],[[1,0,0,1.5,120000]]):
            with self.assertRaises(ValueError):
                compare(rows,bad)

    def test_parallel_roads(self):
        # The nearest position in space is on the wrong leg of the loop.
        path=[[0,50000,5000,0,0],[120,40000,0,0,0],[240,30000,0,6000,0],[360,20000,10000,6000,0]]
        rows=[[987,80,25000,5000,0,0]]
        windows=brackets(rows,path)
        self.assertEqual(windows,[path[2:]])
        self.assertEqual(compare_path(rows,windows)["matched"],1)
        windows[0][0][3]+=2
        self.assertEqual(compare_path(rows,windows)["misses"],[[987,6001]])
        self.assertEqual(brackets(rows,path[:2]),[None])

    def test_intervals(self):
        original=[[1,80,8500,0,0,0]]
        good=[[120,9000,0,0,0],[240,8000,0,0,0]]
        for bad in ([],[good[::-1]],[[good[0],good[0]]],[good,good]):
            with self.assertRaises(ValueError):
                compare_path(original,bad)
        self.assertEqual(compare_path(original,[None])["matched"],0)
        with self.assertRaises(ValueError):
            compare_path(original*2,[good,good])

    def test_archive(self):
        groups=ref.load(CONTROL)["runs"]
        self.assertEqual(sum(r["total"] for ed in groups.values() for r in ed.values()),585)
        self.assertEqual(sum(len(r["rows"]) for ed in groups.values() for r in ed.values()),22)
        validate(self.report)
        verify_matrix(self.report,ref.EVIDENCE.parent/"results.tsv")
        for edition,expected in [("steam",11),("gog",6)]:
            record=self.report["results"][edition]
            self.assertEqual(record["verdict"]["matched"],expected)
            self.assertEqual(status(record),{"REF-37":"match","REF-38":"match"})

    def test_wrong_road(self):
        self.steam["drive"]["opposite"]["entry"]=self.steam["drive"]["entry"]
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_incomplete(self):
        self.steam["windows"].pop()
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_adjudication(self):
        self.steam["groups"]["ai02"]["scores"][0][1]+=200
        with self.assertRaises(ValueError):
            validate(self.report)
        self.steam["verdict"]["misses"].append([123,10000])
        with self.assertRaises(ValueError):
            verify_matrix(self.report,ref.EVIDENCE.parent/"results.tsv")


if __name__=="__main__":
    unittest.main()
