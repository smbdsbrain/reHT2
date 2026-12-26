"""Independent mutations of F8, service charges, consumption and tyre measurements."""
import json
import struct
import unittest

import compare_rescue as rescue


class RescueTests(unittest.TestCase):
    def setUp(self):
        self.known=rescue.ref.load(rescue.OBSERVED)["runs"]["steam"]["ai02"]
        self.item=rescue.ref.load(rescue.ref.EVIDENCE/"rescue-reht2.json")["results"]["steam"]["ai02"]

    @staticmethod
    def car():
        record=bytearray(323)
        struct.pack_into("<II3sII",record,0,100000,3,b"ab\0",300,1021)
        record[31:42]=b"room_ab_002"
        struct.pack_into("<8f",record,227,1500,1,.25,.95,.8,1,1,1)
        struct.pack_into("<3f",record,299,2,3,4)
        struct.pack_into("<II",record,315,100001,3)
        return record

    def test_driver_association(self):
        data=self.car()
        self.assertEqual(rescue.read_car(data,[2,3,4])["fuel"],.25)
        with self.assertRaises(ValueError):
            rescue.read_car(data,[9,3,4])
        for bad in (data+data,data[:-1],data[1:]):
            with self.assertRaises(ValueError):
                rescue.read_car(bad,[2,3,4])

    def test_invalid_component(self):
        for offset in (0,8,11,15,31,227,235,239,243,299,315):
            data=self.car()
            struct.pack_into("<f",data,offset,float("nan"))
            with self.assertRaises(ValueError):
                rescue.read_car(data,[2,3,4])

    def test_price(self):
        self.assertTrue(rescue.checks(self.item,self.known)["ref27"])
        self.item["short"]["call"]["paid_micro"]+=1
        self.assertFalse(rescue.checks(self.item,self.known)["ref27"])

    def test_refill(self):
        self.item["short"]["call"]["after_ppm"]+=1
        self.assertFalse(rescue.checks(self.item,self.known)["ref27"])

    def test_f9(self):
        self.known["attempts"].append(17000)
        self.assertFalse(rescue.checks(self.item,self.known)["ref27"])

    def test_fuel_inferred_from_ledger(self):
        self.known["rows"][self.known["service_index"]-1]["fuel"]=.001
        self.assertFalse(rescue.checks(self.item,self.known)["ref27"])

    def test_natural_depletion(self):
        lo,hi=self.item["checks"]["empty_window_mm"]
        full=self.item["full"]
        full["service_micro"]=self.known["cost_micro"]
        for mm,expected in [(lo,False),(lo+1,True),(hi,True),(hi+1,False)]:
            full["calls"]=[dict(mm=mm,before_ppm=0,paid_micro=self.known["cost_micro"])]
            self.assertEqual(rescue.checks(self.item,self.known)["ref28"],expected)
        full["calls"]*=2
        self.assertFalse(rescue.checks(self.item,self.known)["ref28"])

    def test_checkpoint_bounds(self):
        full=self.item["full"]
        observations=self.known["rows"]
        full["stations"]=[[s[0],s[1],round(row["fuel"]*1e6),round(row["brakes"]*1e6)]
                          for row,s in zip(observations,full["stations"])]
        full["calls"]=[]
        full["end_ppm"]=round(observations[-1]["fuel"]*1e6)+20000
        full["stations"][0][2]-=60000
        full["stations"][0][3]-=100000
        def matches():
            c=rescue.comparison(self.known,full)
            return c["ref31"],c["ref32"]
        self.assertEqual(matches(),(True,True))
        full["end_ppm"]+=1
        self.assertEqual(matches(),(False,True))
        full["end_ppm"]-=1
        full["stations"][0][2]-=1
        full["stations"][0][3]-=1
        self.assertEqual(matches(),(False,False))
        full["stations"][0][1]+=10001
        with self.assertRaises(ValueError):
            matches()
        full["stations"].pop()
        with self.assertRaises(ValueError):
            matches()

    def test_service_before_window(self):
        full=self.item["full"]
        full["calls"]=[dict(mm=full["stations"][-1][1])]
        self.assertFalse(rescue.comparison(self.known,full)["ref31"])

    def test_wear(self):
        expected=rescue.intervals(self.known)
        self.assertEqual(len(expected),len(self.known["rows"])-2)
        for error,ok in [(5,True),(6,False),(-6,False)]:
            self.item["tyres_ppm"][0]=expected[0][2]+error
            self.assertEqual(rescue.checks(self.item,self.known)["ref29"],ok)
        self.item["tyres_ppm"].pop()
        with self.assertRaises(ValueError):
            rescue.checks(self.item,self.known)

    def test_template(self):
        front,tail=rescue.race_template()
        replay=dict(road_calls=[self.item["short"]["call"]],hud_track=[],hud={})
        rendered=front+json.dumps(replay)+tail
        recent=rescue.ref.load(rescue.ref.EVIDENCE/"lamps-reht2.json")["results"]["steam"]
        self.assertEqual(rescue.report_control(rendered,replay),recent["rigs"]["depot"]["template"])
        with self.assertRaises(ValueError):
            rescue.report_control(rendered.replace("fuelBar","unused"),replay)
        with self.assertRaises(ValueError):
            rescue.report_control(rendered,dict(replay,road_calls=[]))

    def test_joint(self):
        report=rescue.ref.load(rescue.ref.EVIDENCE/"rescue-reht2.json")
        entry=report["results"]["steam"]["ai02"]
        entry["joint"]["ref34"]=not entry["joint"]["ref34"]
        with self.assertRaises(ValueError):
            rescue.validate(report)

    def test_reference(self):
        report=rescue.ref.load(rescue.ref.EVIDENCE/"rescue-reht2.json")
        rescue.validate(report)
        flags=report["results"]["steam"]["ai02"]["checks"]
        flags["ref28"]=not flags["ref28"]
        with self.assertRaises(ValueError):
            rescue.validate(report)


if __name__=="__main__":
    unittest.main()
