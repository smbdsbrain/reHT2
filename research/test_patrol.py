"""Check the patrol oracle and reject inconsistent route, scene and replay evidence."""
import struct
import unittest

from compare_patrol import CONTROL, REPORT, decision, measure, passed, ref, validate
from probe_patrol import adjacent, patrol, validate as original


class DutyTests(unittest.TestCase):
    def setUp(self):
        self.data=ref.load(CONTROL)
        self.rules=self.data["editions"]["steam"]["rules"]
        self.report=ref.load(REPORT)
        self.group=self.report["results"]["steam"]
        self.scenes=self.group["scenes"]

    def reject(self):
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_baseline(self):
        original(self.data)
        validate(self.report)
        self.assertTrue(all(passed(self.report,k) for k in ("steam","gog")))
        self.assertEqual(len(self.scenes),20)

    def test_role_at_eight(self):
        self.rules["info_offset"]=16
        with self.assertRaises(ValueError):
            original(self.data)

    def test_boundary(self):
        self.assertEqual(decision([1,301,39999,1,999,999,0,0],self.rules),[1,1,1,0,0,18056])
        self.assertEqual(decision([1,301,40000,1,999,999,0,20000],self.rules),[1,0,0,0,0,26000])
        self.assertEqual(decision([1,301,100000,1,999,999,0,0],self.rules),[0,0,0,0,0,18056])

    def test_post(self):
        for v,d,out in [(20000,49999,0),(20001,50000,0),(20001,49999,1)]:
            self.assertEqual(decision([0,301,d,0,0,v,72,0],self.rules)[4],out)

    def test_fleet(self):
        units=[dict(kind=5,_serial=i,vehicle=54,_flags=0,_destinations=bytes(48),xyz=(0,0,0))
               for i in range(100051,100066)]
        self.assertEqual(len(patrol(units)),15)
        units[0]["vehicle"]=49
        with self.assertRaises(ValueError):
            patrol(units)

    def test_two_destinations(self):
        route=struct.pack("<4sIIIiidiiii",b"DSST",40,1,0,208,-1,0.,0,0,0,1)
        def snap(goal,x,local=0):
            return {1:(goal,(x,0.,0.),local)}
        rows,meta=adjacent([(0,snap(bytes(84),1)),(2,snap(route,2)),(3,snap(route,3,1)),
                            (4,snap(bytes(12),4))])
        self.assertEqual(rows,[[2,3,1,54,208,2000,0,0,3000,0,0]])
        self.assertEqual(meta["local"],[0])

    def test_missing_unit(self):
        with self.assertRaises(ValueError):
            adjacent([(0,{1:None}),(3,{})])

    def test_source_has_both_series(self):
        del self.data["editions"]["gog"]["runs"]["ai02"]
        with self.assertRaises(ValueError):
            original(self.data)

    def test_source_grid(self):
        self.group["decisions"]="0"*64
        self.reject()

    def test_false_match(self):
        self.group["paths"]["ai02"]["outside"].pop()
        self.reject()

    def test_duplicated_miss(self):
        path=self.group["paths"]["wave14route"]["outside"]
        path[0]=path[1]
        self.reject()

    def test_wrong_signal(self):
        self.scenes["225-red"]["log"]["crossed_red"]=1
        self.reject()

    def test_cancel(self):
        self.scenes["223-abort"]["log"]["releases"]=0
        self.reject()

    def test_false_call(self):
        self.scenes["legal"]["log"]["calls"]=1
        self.reject()

    def test_still_priority(self):
        self.scenes["escape"]["last"][2]=1
        self.reject()

    def test_neighbor(self):
        self.scenes["priority"]["last"][7]=self.scenes["normal"]["last"][7]
        self.reject()

    def test_missing_build(self):
        del self.report["programs"]["win32"]
        self.reject()

    def test_repeated_fleet(self):
        self.group["runs"]["13"]["fleet"]=self.group["runs"]["42"]["fleet"]
        self.reject()

    def test_trip_collision(self):
        self.group["runs"]["13"]["contacts"]=1
        self.assertFalse(passed(self.report,"steam"))
        self.assertTrue(passed(self.report,"gog"))

    def test_double_ticket(self):
        self.group["runs"]["31"]["tickets"]=2
        self.assertFalse(passed(self.report,"steam"))

    def test_early_activation(self):
        s=dict(profile="patrol-v1",walls=22786,variant=54,mass_g=1950000,goal=208,lights=54,
               contacts=0,player_hits=0,forbidden=0,
               samples=[[0,0,0,0,0,0,0,-1,-1],[12,1,1,0,2,0,0,-1,-1],[24,1,1,0,2,0,0,-1,-1]])
        with self.assertRaisesRegex(ValueError,"impossible priority"):
            measure(s,[734,1,0,45,8,1,24,0,24,0,1000,0,0])


if __name__=="__main__":
    unittest.main()
