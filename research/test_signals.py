"""Fast checks of the independent clock, geometry and replay adjudication."""
import unittest
from probe_signals import REPORT, point, schedule, validate, verdict, ref


class Clock(unittest.TestCase):
    def test_flash(self):
        self.assertEqual(schedule(1259,300,0),([4,0,3],0))
        self.assertEqual(schedule(1260,300,0),([4,1,4],0))
        self.assertEqual(schedule(3060,300,1),([10,4,1],0))

    def test_yellow(self):
        self.assertEqual(schedule(1799,300,10),([5,2,5],1))
        self.assertEqual(schedule(1800,300,10),([6,3,0],0))
        self.assertEqual(schedule(3299,300,11)[1],1)
        self.assertEqual(schedule(3300,300,11),([11,5,2],0))
        self.assertEqual(schedule(3600,300,30),([0,0,3],1))

    def test_cross(self):
        guards=[(1,1,0,0),(1,-1,0,0)]
        self.assertEqual(point(guards,(-1,0,0,18),5),(23,0))
        with self.assertRaises(ValueError):
            point(guards,(1,0,0,18),5)

    def test_swap(self):
        for tick in range(0,7200,10):
            for code in (0,10,20,30):
                self.assertNotEqual(schedule(tick,300,code)[1],schedule(tick,300,code+1)[1])


class Evidence(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(REPORT)
        self.edition=self.report["results"]["steam"]
        self.row=self.edition["runs"]["race0"]

    def test_oracle(self):
        validate(self.report)

    def test_clock(self):
        self.row["signals"]["phase"]+=1
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_edition(self):
        self.edition["scan"]["king"]=self.report["results"]["gog"]["scan"]["king"]
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_dq(self):
        self.edition["scan"]["changed"].pop()
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_missing_replay(self):
        self.row["replay"].pop()
        with self.assertRaises(ValueError):
            verdict("race0",self.row)

    def test_incomplete(self):
        self.row["finishes"][0]=0
        self.assertFalse(verdict("race0",self.row))

    def test_red(self):
        for role in ("player","traffic","rivals"):
            self.row["signals"][role]["forbidden"]=1
            self.assertFalse(verdict("race0",self.row))
            self.row["signals"][role]["forbidden"]=0

    def test_no_cars(self):
        self.row["signals"]["traffic"]["crossed"]=0
        self.assertFalse(verdict("race0",self.row))

    def test_motion(self):
        self.row["replay"][1][-1]=0
        with self.assertRaises(ValueError):
            verdict("race0",self.row)


if __name__=="__main__":
    unittest.main()
