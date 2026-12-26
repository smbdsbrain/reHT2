"""Regression gates for independent panel controls. No installation or image codec needed."""
import unittest
from copy import deepcopy
from unittest.mock import patch

import compare_hud as hud


class HudTests(unittest.TestCase):
    def setUp(self):
        self.reference=hud.ref.load(hud.HUD)["runs"]["steam"]["ai02"]
        self.row=deepcopy(hud.ref.load(hud.ref.EVIDENCE/"hud-reht2.json")["results"]["steam"]["ai02"])

    def test_clock(self):
        self.assertEqual(hud.clock(7200),"01:00")
        self.assertEqual(hud.clock(7199),"00:59")
        self.assertEqual(hud.clock(864000),"120:00")

    def test_pixels(self):
        def pixel(x,y):
            red=(255,0,0)
            if y==260 and 17<=x<83:
                return red
            if y==331 and (17<=x<33 or 96<=x<160):
                return red
            if y==291 and 17<=x<118:
                return red
            if y==291 and 119<=x<175:
                return (255,255,0)
            return (90,90,90)
        class Image:
            def __getitem__(self,key):
                return pixel(*key)
        class Hole(Image):
            def __getitem__(self,key):
                return (0,0,0) if key==(44,260) else super().__getitem__(key)
        with patch.object(hud,"read_hud",return_value={}):
            self.assertEqual(hud.picture(Image())["bars"],dict(estimate=66,mass=16,volume=64,cash=101,vehicle=56))
            with self.assertRaises(ValueError):
                hud.picture(Hole())

    def test_rank(self):
        self.assertTrue(hud.verdict(self.row,self.reference)["ref25"])
        self.row["before"]["place"]-=1
        self.assertFalse(hud.verdict(self.row,self.reference)["ref25"])

    def test_order(self):
        for key in ("estimate","mass","volume"):
            row=deepcopy(self.row)
            row["before"]["bars"][key]-=1
            self.assertFalse(hud.verdict(row,self.reference)["ref25"])

    def test_empty(self):
        self.row["paid"]["bars"]["volume"]=1
        self.assertFalse(hud.verdict(self.row,self.reference)["clear"])
        self.row["paid"]["bars"]["volume"]=0
        self.row["paid"]["time"]="00:01"
        self.assertFalse(hud.verdict(self.row,self.reference)["clear"])

    def test_clock_does_not_decide_rank(self):
        self.row["before"]["time"]="00:01"
        self.assertTrue(hud.verdict(self.row,self.reference)["ref25"])

    def test_start_idle(self):
        self.row["accepted"]["rpm100"]+=1
        self.assertFalse(hud.verdict(self.row,self.reference)["ref25"])

    def test_finance_independent(self):
        for key,frame,label in (("load","accepted","pass0-accepted"),("before","before","before"),
                                ("paid","paid","receipt")):
            self.row[frame]["cash_micro"]=self.reference["cash"][key]
            self.row[frame]["bars"]=deepcopy(self.reference["images"][label]["bars"])
        self.assertTrue(hud.verdict(self.row,self.reference)["ref26"])
        self.row["paid"]["cash_micro"]+=10000
        result=hud.verdict(self.row,self.reference)
        self.assertFalse(result["ref26"])
        self.assertTrue(result["ref25"])

    def test_moving(self):
        speeds=[[3,"1",9,10],[4,"1",8,5],[6,"1",8,1]]
        trip=[dict(speed=3,gear="1",rpm100=9),dict(speed=4,gear="2",rpm100=8)]
        self.assertEqual(hud.rolling(speeds,trip),dict(observed=3,same_speed=2,same_all=1))


if __name__=="__main__":
    unittest.main()
