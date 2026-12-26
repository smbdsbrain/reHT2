import struct
import unittest

from compare_rank import (CONTROL, NAVIGATION, ROADS, SOURCE, compare, display, ref, request, validate,
                          verify_matrix)


class RankTests(unittest.TestCase):
    def setUp(self):
        self.rows=[[1,64],[1,88],[2,64],[2,88],[2,72],[3,64],[3,72]]
        self.pts=[(i,0,1) for i in range(len(self.rows))]
        self.report=ref.load(ref.EVIDENCE/"rank-reht2.json")

    def test_display(self):
        # One marker, two licences, a name and a null string before the flags.
        prefix=bytes(98)+struct.pack("<I",1)+bytes(30)+struct.pack("<I",2)+bytes(20)
        block=prefix+struct.pack("<II",1,3)+b"Ab\0"+bytes(55)
        self.assertEqual(display(block+struct.pack("<ii",5,0)),[6,1])
        self.assertEqual(display(block+struct.pack("<ii",5,4)),[6,5])
        for bad in (block,block+struct.pack("<ii",5,6),prefix+struct.pack("<I",2**30),
                    block+struct.pack("<ii",13,9),block+struct.pack("<ii",4,-1)):
            with self.assertRaises(ValueError):
                display(bad)

    def test_input(self):
        text=request(self.rows,self.pts).splitlines()
        self.assertEqual(text,[b"3",b"0 1 0 0 1 1 0 1",b"0 2 2 0 1 3 0 1 4 0 1",b"1 1 5 0 1 6 0 1"])
        for pts in (self.pts[:-1],self.pts+[(1,2,3)]):
            with self.assertRaises(ValueError):
                request(self.rows,pts)
        self.rows[1][1]=64
        with self.assertRaises(ValueError):
            request(self.rows,self.pts)

    def test_partial(self):
        poses=[[1,2,1],[2,3,2],[3,3,3]]
        samples=[[2,1],None,[3,2]]
        scores=[10000,30000,20000,None,30000,40000,80000]
        result=compare(poses,samples,self.rows,scores)
        self.assertEqual(result["differences"],[[2,[3,2],None],[3,[3,3],[3,2]]])
        self.assertEqual(result["matched"],1)
        for incomplete in (samples[:-1],[[2,1],None,[3,3]],[[2,1],[3,2],[3,2]]):
            with self.assertRaises(ValueError):
                compare(poses,incomplete,self.rows,scores)

    def test_series(self):
        validate(self.report,NAVIGATION)
        verify_matrix(self.report,ref.EVIDENCE.parent/"results.tsv")
        observed=ref.load(CONTROL)["runs"]
        self.assertEqual(sum(len(rows) for runs in observed.values() for rows in runs.values()),133)
        groups=self.report["results"]["steam"]
        self.assertTrue(all(not r["verdict"]["differences"] for r in groups.values()))
        self.assertEqual([groups[s]["samples"][-1] for s in ("wave14route","ai02")],[[6,5],[6,6]])
        groups["ai02"]["samples"][0][1]=1
        with self.assertRaises(ValueError):
            validate(self.report,NAVIGATION)

    def test_observed_rank_and_raw_gaps(self):
        observations=ref.load(CONTROL)["runs"]
        roads=ref.load(ROADS)["runs"]
        race=ref.load(SOURCE)["runs"]
        gaps=[]
        for ed,groups in observations.items():
            for name,records in groups.items():
                grid=race[ed][name]["grid"]
                for t,n,r in records:
                    active={actor:mm for time,actor,mm,*_ in roads[ed][name]["rows"] if time==t}
                    player=active.pop(64)
                    gaps.extend(abs(x-player) for x in active.values())
                    done=sum(1 for v in grid if v["first_absent"] and t>=v["first_absent"])
                    self.assertEqual(n,1+done+len(active))
                    self.assertEqual(r,1+done+sum(x<=player for x in active.values()))
        self.assertEqual((len(gaps),min(gaps)),(585,14928))

    def test_control(self):
        self.report["results"]["gog"]["ai02"]["verdict"]["differences"]=[]
        with self.assertRaises(ValueError):
            validate(self.report,NAVIGATION)
        # A second failure keeps the per-edition verdict unchanged.
        self.report["results"]["gog"]["wave14route"]["verdict"]["differences"]=[]
        path=ref.EVIDENCE.parent/"results.tsv"
        with self.assertRaises(ValueError):
            verify_matrix(self.report,path)


if __name__=="__main__":
    unittest.main()
