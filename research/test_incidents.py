"""The offline audit must reject false recovery and contact attribution."""
import copy
import unittest

from compare_incidents import CONTROL, REPORT, measure, ref, trials, validate
from probe_incidents import validate as source_checks, water_cases


def sample():
    """Two stationary observers at a fixed separation for schema and mutation checks."""
    def frame(t):
        return [t,0,0,0,0,0,[1,1,int(t>0),0,0,0,0,80000,0],[2,1,int(t>0),0,0,0,0,53000,0]]
    return dict(profile="incident-v1",walls=22786,goal=208,masses_g=[1000000,1000000],
                observer_hits=0,obstacle_hits=0,contact_ticks=0,samples=[frame(t) for t in (0,12,24)],
                incidents=dict(pairs=0,episodes=0,barriers=0,submerged=0,last=None,
                               stops=0,backouts=0,interrupted=0,resumed=0,withdrawn=0))


SETUP=[28,28,0,0,0,0,0,0,24]


class IncidentTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(REPORT)
        self.rows=self.report["results"]["steam"]["cases"]

    def reject(self,name,key,value):
        self.rows[name]["result"][key]=value
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_baseline(self):
        source_checks(ref.load(CONTROL))
        validate(self.report)
        self.assertEqual(len(dict(trials())),17)
        self.assertTrue(all(c["passed"] for c in self.rows.values()))

    def test_real_gate(self):
        original=ref.load(CONTROL)
        original["editions"]["steam"]["rules"]["player_gate"]=False
        with self.assertRaises(ValueError):
            source_checks(original)

    def test_water_height(self):
        _,expected=water_cases({"s":[(9.,0,None)]},1000)
        self.assertEqual(expected["samples"],[1,0,0,1,0,0])

    def test_water_side(self):
        _,expected=water_cases({"s":[(9.,1,[1.,0.,0.,1])]},1000)
        self.assertEqual(expected["samples"],[1,0,0,1,0,0]+[0]*12)

    def test_missed_flood(self):
        self.report["results"]["gog"]["triggered"]-=1
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_changed_partner(self):
        hit=self.rows["28-free"]["result"]["impact"][:]
        hit[2]=3
        self.reject("28-free","impact",hit)

    def test_impulse_mass(self):
        self.reject("heavy-front","masses_g",self.rows["heavy-rear"]["result"]["masses_g"])

    def test_false_observer(self):
        self.reject("40-return","back",[0,0])

    def test_wrong_gear_duration(self):
        self.reject("110-held","reverse_ticks",359)

    def test_too_early(self):
        self.reject("40-held","reverse_at",600)

    def test_reverse_distance(self):
        self.reject("28-held","reverse_mm",0)

    def test_observer_hit(self):
        row=sample()
        row["observer_hits"]=1
        with self.assertRaises(ValueError):
            measure(row,SETUP)

    def test_missed_resumption(self):
        self.reject("110-return","resumed",1)

    def test_vanished(self):
        self.reject("40-held","ids",[1,3])

    def test_still_present(self):
        self.reject("110-far","ids",[1,2])

    def test_minor_contact(self):
        self.reject("light","stops",2)

    def test_no_impact(self):
        self.reject("28-free","episodes",0)

    def test_claimed_impact(self):
        self.reject("miss","impact",[12,1,2,100,1,1,0,0])

    def test_stale_build(self):
        self.report["programs"].pop("win32")
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_missing_frame(self):
        trace=sample()
        self.assertEqual(measure(trace,SETUP)["ids"],[1,2])
        del trace["samples"][1]
        with self.assertRaises(ValueError):
            measure(trace,SETUP)

    def test_corrupt_movement(self):
        for index,value in [(0,3),(1,0),(3,2900),(4,-100),(5,1),(6,2),(7,0)]:
            trace=sample()
            trace["samples"][1][6][index]=value
            with self.subTest(index=index),self.assertRaises(ValueError):
                measure(trace,SETUP)

    def test_barrier_and_water(self):
        for key in ("barriers","submerged"):
            trace=sample()
            trace["incidents"][key]=1
            with self.assertRaises(ValueError):
                measure(trace,SETUP)

    def test_mirrored_trial(self):
        self.rows["28-return"]=copy.deepcopy(self.rows["28-held"])
        with self.assertRaises(ValueError):
            validate(self.report)


if __name__=="__main__":
    unittest.main()
