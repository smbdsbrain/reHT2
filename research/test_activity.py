import itertools
import unittest

from compare_activity import (CONTROL, JOINT, SOURCE, compare, reconstruct, request,
                              validate as audit, verify_matrix)
from probe_pace import ROADS, describe, validate as pace, window
from probe_rival_use import match, vehicles, validate as gauges
from probe_activity import best_radius, ref, validate


class ActivityTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(ref.EVIDENCE/"activity-original.json")

    def test_tied_distances(self):
        self.assertEqual(best_radius([(5,1),(5,0)]),{"minimum_errors":1,"starts_mm":[-1,5]})
        for labels in itertools.product((0,1),repeat=5):
            data=list(zip((2,2,4,7,9),labels))
            exhaustive={r:sum((d<=r)!=a for d,a in data) for r in (-1,2,4,7,9)}
            best=min(exhaustive.values())
            self.assertEqual(best_radius(data),{"minimum_errors":best,
                             "starts_mm":[r for r,n in exhaustive.items() if n==best]})

    def test_overlap(self):
        validate(self.report)
        for ed,errors,changed in (("steam",1,2),("gog",7,4)):
            s=self.report["summary"][ed]
            self.assertGreater(s["farthest_active_mm"],s["nearest_distant_mm"])
            self.assertEqual(s["radius"]["minimum_errors"],errors)
            self.assertEqual(len(s["changed_while_distant"]),changed)
            self.assertEqual(s["far_active"]+s["close_distant"],0)
            self.assertGreater(min(s["close"],s["far"]),0)

    def test_shifted_flag(self):
        self.report["runs"]["steam"]["ai02"][0][2]^=1
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_hidden_changes(self):
        self.report["summary"]["steam"]["changed_while_distant"]=[]
        with self.assertRaises(ValueError):
            validate(self.report)


class ReplayTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(ref.EVIDENCE/"activity-reht2.json")
        self.grid=ref.load(SOURCE)["runs"]["steam"]["wave14route"]["grid"]
        self.rows=ref.load(CONTROL)["runs"]["steam"]["wave14route"]
        self.group=self.report["results"]["steam"]["wave14route"]
        self.drive=self.group["drive"]

    def test_isolated_input(self):
        masked=[[t+10,v,1-a,d,1-c] for t,v,a,d,c in self.rows]
        self.assertEqual(request(self.rows,self.grid),request(masked,self.grid))
        self.assertEqual(len(request(self.rows,self.grid).split()),1+2*len(self.rows))

    def test_no_inflation(self):
        active=self.rows[:1]+[next(r for r in self.rows if r[2])]
        value=compare(active,[None,0],allow_missing=True)
        self.assertEqual((value["matched"],value["missing"],value["false_negatives"]),(0,1,1))
        for bad in ([0],[0,None],[0,2],[True,1]):
            with self.assertRaises(ValueError):
                compare(active,bad)

    def test_steering(self):
        self.drive["steering"].pop()
        with self.assertRaises(ValueError):
            audit(self.report)

    def test_teleport(self):
        self.drive["events"][0]["step"]["delta_mm"]=501
        with self.assertRaises(ValueError):
            audit(self.report)

    def test_missing_visit(self):
        del self.drive["events"][:2]
        with self.assertRaises(ValueError):
            audit(self.report)

    def test_abandoned(self):
        self.drive["events"][-1]["tick"]+=1
        with self.assertRaises(ValueError):
            audit(self.report)

    def test_reversed_threshold(self):
        self.drive["events"][0]["range_mm"]=80001
        with self.assertRaises(ValueError):
            audit(self.report)

    def test_odometer(self):
        self.drive["drivers"][-1]["local_mm"]=0
        with self.assertRaises(ValueError):
            audit(self.report)

    def test_activity_is_not_a_replay_input(self):
        modes=reconstruct(self.grid,self.rows,self.drive)
        self.assertNotEqual(modes,self.group["scan"])
        self.assertFalse(self.group["verdicts"]["REF-39"]["differences"])
        self.group["scan"]=modes
        with self.assertRaises(ValueError):
            audit(self.report)

    def test_full_controls(self):
        audit(self.report)
        matrix=ref.EVIDENCE.parent/"results.tsv"
        verify_matrix(self.report,matrix,JOINT)
        self.drive["controls"]="other"
        with self.assertRaises(ValueError):
            verify_matrix(self.report,matrix,JOINT)


class ApproachTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(ref.EVIDENCE/"pace-reht2.json")
        self.record=self.report["results"]["steam"]["wave14route"]
        self.rows=window(ref.load(ROADS)["runs"]["steam"]["wave14route"]["rows"])

    def test_difference_identity(self):
        pace(self.report)
        pairs=self.record["summary"]["reversed"]
        self.assertTrue(pairs)
        for t,actor,observed,native,player,rival in pairs:
            self.assertNotEqual(observed>0,native>0)
            self.assertEqual(native-observed,rival-player)

    def test_missing_frame(self):
        with self.assertRaises(ValueError):
            describe(self.rows,self.record["points"][1:])

    def test_changed_lead(self):
        self.record["summary"]["reversed"][0][2]*=-1
        with self.assertRaises(ValueError):
            pace(self.report)

    def test_changed_traffic(self):
        self.record["traffic"][0]["cruise_mm_s"]+=1
        with self.assertRaises(ValueError):
            pace(self.report)

    def test_detached_station(self):
        sample=next(t for t in self.record["traffic"][0]["samples"] if t[4] is not None)
        sample[4]=0
        with self.assertRaises(ValueError):
            pace(self.report)

    def test_different_pilot(self):
        self.record["traffic"][0]["controls"]="changed"
        with self.assertRaises(ValueError):
            pace(self.report)

    def test_no_return_after_fork(self):
        rows=[[0,64,9000000],[1,64,8800000],[2,64,8700000],[3,64,9300000]]
        self.assertEqual(window(rows),rows[:2])


class GaugeTests(unittest.TestCase):
    def test_vehicle_id(self):
        car=(21,1022,(10,0,0),[6,.5,1,.75,.9,1,1,1])
        self.assertEqual(match([car],1022,(0,0,0)),[21,10000,6000,1000000,750000,900000])
        for roster,code in (([car,car],1022),([car],2022),([],1022)):
            with self.assertRaises(ValueError):
                match(roster,code,(0,0,0))
        with self.assertRaises(ValueError):
            match([car],1022,(-.001,0,0))

    def test_truncated_vehicles(self):
        with self.assertRaises(ValueError):
            list(vehicles(b"bad"))

    def test_counter_anomalies(self):
        report=ref.load(ref.EVIDENCE/"rival-use-original.json")
        gauges(report)
        self.assertEqual(len(report["summary"]["gog"]["ai02"]["rewinds"]),2)
        report["runs"]["steam"]["wave14route"][0][5]-=1
        with self.assertRaises(ValueError):
            gauges(report)


if __name__=="__main__":
    unittest.main()
