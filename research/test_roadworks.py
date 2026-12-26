"""Negative checks for the original event records and the independent trials."""
import struct
import unittest

from compare_roadworks import CONTROL, REPORT, passed, ref, validate
from probe_roadworks import ORDER, active, validate as original


def events(*ids):
    result=bytearray()
    for i,name in enumerate(ORDER,1):
        result+=struct.pack("<4sII10sBx",b"OBST",15,10,name.encode(),i in ids)
    return struct.pack("<4sI",b"OBSS",len(result))+result


class WorkTests(unittest.TestCase):
    def setUp(self):
        self.data=ref.load(CONTROL)
        self.source=self.data["editions"]["steam"]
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
        self.assertEqual(len(self.scenes),11)

    def test_selection(self):
        for i in range(18):
            self.assertEqual(active(events(i)),i)

    def test_multiple(self):
        with self.assertRaises(ValueError):
            active(events(13,14))

    def test_order(self):
        with self.assertRaises(ValueError):
            active(events(0).replace(b"OBST_BD_1",b"OBST_BD_2"))

    def test_truncated(self):
        with self.assertRaises(ValueError):
            active(events(12)[:-1])

    def test_record_length(self):
        with self.assertRaises(ValueError):
            active(events(0).replace(b"OBST\x0f",b"OBST\x10",1))

    def test_world_clock(self):
        self.source["saves"]["series"]["wave14route"]["changes"][0][0]=72000
        with self.assertRaises(ValueError):
            original(self.data)

    def test_distance(self):
        self.source["rules"]["prior_m"]=499.
        with self.assertRaises(ValueError):
            original(self.data)

    def test_people(self):
        self.source["markers"]["sites"]["12"]["workers"].pop()
        with self.assertRaises(ValueError):
            original(self.data)

    def test_barriers(self):
        self.source["markers"]["sites"]["14"]["barriers"]=31
        with self.assertRaises(ValueError):
            original(self.data)

    def test_program(self):
        del self.report["programs"]["win32"]
        self.reject()

    def test_machine(self):
        self.group["timing"]["restored"]["14"][-1]=539
        self.reject()

    def test_expires(self):
        self.group["timing"]["maximum"]=900
        self.reject()

    def test_attempts(self):
        self.group["timing"]["retry"]=6
        self.reject()

    def test_hold(self):
        self.group["timing"]["held"]=0
        self.reject()

    def test_approaches(self):
        self.scenes["bridge13"]["cars"].pop()
        self.reject()

    def test_contact(self):
        self.scenes["bridge14"]["touches"]=1
        self.assertFalse(passed(self.report,"steam"))

    def test_median(self):
        self.scenes["bridge13"]["cars"][1]["at_gate"][1]=3500
        self.assertFalse(passed(self.report,"steam"))

    def test_jump(self):
        self.scenes["remove14"]["cars"][0]["max_step"]=3501
        self.assertFalse(passed(self.report,"steam"))

    def test_late(self):
        self.scenes["late14"]["cars"][0]["stopped"]=0
        self.assertFalse(passed(self.report,"steam"))

    def test_approach(self):
        self.scenes["yard1401_12"]["cars"][0]["travel"]=5000
        self.assertFalse(passed(self.report,"steam"))

    def test_ordinary(self):
        self.scenes["yard1394_0"]["cars"][0]["stopped"]=30
        self.assertFalse(passed(self.report,"steam"))

    def test_replay(self):
        self.group["runs"]["5"]["replay"]=""
        self.reject()

    def test_delivery(self):
        self.group["runs"]["9"]["paid"]-=1
        self.assertFalse(passed(self.report,"steam"))

    def test_editions(self):
        self.report["results"]["gog"]["runs"]["17"]["event"]["workers"]=0
        self.assertTrue(passed(self.report,"steam"))
        self.assertFalse(passed(self.report,"gog"))


if __name__=="__main__":
    unittest.main()
