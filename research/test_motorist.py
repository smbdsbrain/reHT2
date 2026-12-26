"""Mutation controls for the CB transcript, settlement and perturbed starts."""
import unittest

from compare_motorist import ref, validate, validate_receipt
from probe_convoy import validate as validate_starts


class MotoristTests(unittest.TestCase):
    def setUp(self):
        self.data=ref.load(ref.EVIDENCE/"motorist-reht2.json")
        self.control=ref.load(ref.EVIDENCE/"rescue-reht2.json")
        self.paid=self.data["results"]["steam"]["paid"]

    def test_receipt(self):
        validate(self.data)
        self.assertEqual(self.control["programs"],self.data["programs"])
        for edition,run in self.data["results"].items():
            expected=self.control["results"][edition]["ai02"]["short"]["template"]
            self.assertEqual(run["paid"]["template"],expected)

    def test_tariff(self):
        r=self.paid
        for obj,key in [(r,"after_micro"),(r["offer"],"price_micro"),(r["calls"][0],"paid_micro"),
                        (r,"balance_micro"),(r["calls"][0],"helper"),(r["after"],"brakes_ppm"),
                        (r,"speed_at_stop"),(r,"service_micro")]:
            obj[key]+=1
            with self.assertRaises(ValueError):
                validate_receipt(r)
            obj[key]-=1

    def test_duplicate(self):
        self.paid["calls"].append(self.paid["calls"][0])
        with self.assertRaises(ValueError):
            validate(self.data)

    def test_lost(self):
        self.data["results"]["steam"]["unpaid"]["tests"]["lost"][1]="ok"
        with self.assertRaises(ValueError):
            validate(self.data)

    def test_yard(self):
        data=ref.load(ref.EVIDENCE/"yard-perturbed.json")
        self.assertEqual(data["programs"],self.control["programs"])
        self.assertTrue(data["joint"])
        validate_starts(data["probes"],True)
        with self.assertRaises(ValueError):
            validate_starts(data["probes"])
        r=data["probes"]["ai02"][0]
        self.assertEqual(r["intervals"],5)
        r["gate_mm_s"][2]=0
        with self.assertRaises(ValueError):
            validate_starts(data["probes"],True)


if __name__=="__main__":
    unittest.main()
