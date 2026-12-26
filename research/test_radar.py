"""Independent mutations of the radar result and its source."""
import unittest
from copy import deepcopy

import compare_radar as radar


class RadarTests(unittest.TestCase):
    def setUp(self):
        self.known=radar.ref.load(radar.OBSERVED)["runs"]["steam"]["ai02"]
        self.item=radar.ref.load(radar.PANEL)["results"]["steam"]["ai02"]

    def ok(self,item):
        return radar.verdict(item,self.known)["ref33"]

    def test_device(self):
        self.assertTrue(self.ok(self.item))
        for field in ("camera","cost_micro","limit_kmh"):
            altered=deepcopy(self.item)
            altered["tickets"][0][field]+=1
            self.assertFalse(self.ok(altered))

    def test_speed(self):
        reading=self.item["tickets"][0]
        reading["speed_milli_kmh"]=65000
        self.assertFalse(self.ok(self.item))
        reading["speed_milli_kmh"]=65001
        self.assertTrue(self.ok(self.item))
        reading["speed_milli_kmh"]=(max(self.known["hud_kmh"])+1)*1000-1+radar.SPEED_TOLERANCE
        self.assertTrue(self.ok(self.item))
        reading["speed_milli_kmh"]+=1
        self.assertFalse(self.ok(self.item))

    def test_wallet(self):
        self.item["at_fine"][0]["balance"]+=1
        self.assertFalse(self.ok(self.item))

    def test_warning(self):
        self.item["at_fine"][0]["visible"]=False
        self.assertFalse(self.ok(self.item))

    def test_repeated(self):
        self.item["tickets"]*=2
        self.assertFalse(self.ok(self.item))
        self.item["tickets"].clear()
        self.assertFalse(self.ok(self.item))

    def test_three_platforms(self):
        self.assertEqual(radar.compare(radar.PANEL),radar.ref.load(radar.ref.EVIDENCE/"radar-reht2.json"))


if __name__=="__main__":
    unittest.main()
