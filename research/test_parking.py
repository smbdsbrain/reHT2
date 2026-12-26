"""Offline checks for false positives in the stand and career evidence."""
import unittest
from compare_parking import REPORT, SOURCE, compare, passed, ref, validate


class StandTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(REPORT)
        self.ed=self.report["results"]["steam"]
        self.series=self.ed["series"]["wave13route"]
        control=ref.load(SOURCE)["results"]["steam"]
        self.case=control["series"]["wave13route"]
        self.stores=dict(control["stores"])
        self.index=next(i for i,row in enumerate(self.case["initial"]) if row[0]==333)
        self.driver=self.series["output"][-1][self.index]

    def score(self):
        return compare(self.case,self.stores,self.series["output"],self.series["departures"])["summary"]

    def reject(self):
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_controls(self):
        validate(self.report)
        self.assertTrue(passed(self.report,"steam"))
        self.assertFalse(passed(self.report,"gog"))
        self.assertEqual(self.score()["states"],132)
        self.assertEqual(self.series["score"]["moving"],[["again",333,55]])

    def test_timer_boundary(self):
        for frame in self.case["frames"]:
            r=frame["rows"][self.index]
            if r[3] is not None:
                r[3]=self.driver[2]+2402
                self.assertTrue(self.score()["passed"])
                r[3]+=1
                self.assertFalse(self.score()["passed"])
                return
        self.fail("no active timer")

    def test_state_swap(self):
        self.driver[3]="offer"
        self.assertFalse(self.score()["passed"])
        self.reject()

    def test_hold_position(self):
        self.series["output"][0][0][8]+=2
        self.assertFalse(self.score()["passed"])

    def test_position_tolerance(self):
        self.driver[8:]=self.case["frames"][-1]["rows"][self.index][4:]
        self.driver[10]+=2000
        self.assertTrue(self.score()["passed"])
        self.driver[10]+=1
        self.assertFalse(self.score()["passed"])

    def test_town_and_door(self):
        self.assertEqual(self.score()["door"],0)
        self.driver[4]=351
        self.assertEqual(self.score()["door"],1)
        self.assertTrue(self.score()["passed"])
        self.driver[4]=548
        self.assertFalse(self.score()["passed"])

    def test_missing_frame(self):
        self.series["output"].pop()
        self.reject()

    def test_missing_release(self):
        self.driver[5]=0
        self.reject()

    def test_time_origin(self):
        self.series["departures"][0][1]+=1
        self.reject()

    def test_reused_identity(self):
        self.driver[1]+=1
        self.reject()

    def test_lost_lease(self):
        self.ed["career"][1]["remaining"].pop()
        self.reject()

    def test_ghost_driver(self):
        self.ed["career"][2]["parking"].append(self.ed["career"][1]["parking"][0])
        self.reject()

    def test_disconnected(self):
        entry=next(r for r in self.ed["career"][2]["parking"] if r[0]==552)
        entry[5]=entry[2]+2400
        self.reject()

    def test_do_not_settle_after_payment(self):
        second=self.ed["career"][1]
        second["world"]=320000
        # The observed movement of the driver on stand 150 belongs to
        # the simulation tail. The lease still exists in the receipt.
        car=next(r for r in second["parking"] if r[0]==150)
        car[3:8]=["driving",53,317760,0,5000]
        validate(self.report)
        second["remaining"].remove(150)
        self.reject()


if __name__=="__main__":
    unittest.main()
