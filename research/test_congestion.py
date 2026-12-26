"""Check the evidence and reject invented clearance from truncated traces."""
import copy
import unittest

from compare_congestion import (CONTROL, REPORT, HZ, STEP, SCENES, groups, measure, passed, ref, validate)
from probe_congestion import bound, validate as validate_original


def standstill():
    frames=[]
    for tick in range(0,SCENES["hold"][2]*HZ+1,STEP):
        sample=tick//1104
        horns=3 if tick>=600 else 0
        cars=[[i+1,1,0,0,tick,0,0,22000*i,0] for i in range(3)]
        frames.append([tick,sample,5 if sample else 0,int(sample>0),horns,0,0,0,*cars])
    return frames


class TestCongestion(unittest.TestCase):
    def test_baseline(self):
        validate_original(ref.load(CONTROL))
        validate(ref.load(REPORT))

    def test_three_dimensional(self):
        points=[[1,0,0,0],[8,19999,0,0],[8,22000,0,0]]
        self.assertEqual(bound(points,{"radius_mm":20000}),3)
        points[0][3]=1000
        self.assertEqual(bound(points,{"radius_mm":20000}),2)

    def test_count_once(self):
        bodies=[[8,i,0,0] for i in range(4)]
        self.assertEqual(bound(bodies,{"radius_mm":20000}),4)

    def test_reference_edges(self):
        for ed,record in ref.load(CONTROL)["editions"].items():
            tx,response=groups(record)
            self.assertEqual(int(tx.split()[0]),len(response["groups"]))
            self.assertEqual(response["groups"][-3:],[[0,0],[0,0],[4,1]])

    def test_changed_limits(self):
        data=ref.load(CONTROL)
        data["editions"]["steam"]["limits"]["minimum"]=2
        with self.assertRaises(ValueError):
            validate_original(data)

    def test_persistent_obstruction(self):
        row=measure(standstill(),"hold")
        self.assertTrue(passed("hold",row))
        row["contacts"]=1
        self.assertFalse(passed("hold",row))

    def test_truncated(self):
        with self.assertRaises(ValueError):
            measure(standstill()[:-1],"hold")

    def test_missing_participant(self):
        for index in (0,1):
            trace=standstill()
            trace[-1][8][index]=0
            with self.assertRaises(ValueError):
                measure(trace,"hold")

    def test_teleport(self):
        trace=standstill()
        trace[1][10][-1]=20000
        with self.assertRaises(ValueError):
            measure(trace,"hold")

    def test_early_signal(self):
        trace=standstill()
        trace[2][2]=3
        with self.assertRaises(ValueError):
            measure(trace,"hold")

    def test_left_only(self):
        row=ref.load(REPORT)["results"]["steam"]["cases"]["28-left"]["result"]
        self.assertTrue(passed("left",row))
        for key,value in (("returns",2),("detours",4),("peak",[0]*3),("signals",[[0]]*3),
                          ("clear",[50*HZ+1]*3),("moved",[None]*3)):
            other=copy.deepcopy(row)
            other[key]=value
            self.assertFalse(passed("left",other))

    def test_deadline(self):
        row=ref.load(REPORT)["results"]["steam"]["cases"]["110-free"]["result"]
        row["moved"][2]=10*HZ
        self.assertTrue(passed("free",row))
        row["moved"][2]+=1
        self.assertFalse(passed("free",row))

    def test_changed_verdict(self):
        data=ref.load(REPORT)
        data["results"]["steam"]["cases"]["28-left"]["passed"]=False
        with self.assertRaises(ValueError):
            validate(data)


if __name__=="__main__":
    unittest.main()
