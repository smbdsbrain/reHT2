import copy
import unittest

from compare_negotiation import merge, price, ref, validate


class NegotiationTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(ref.EVIDENCE/"negotiation-reht2.json")
        self.results=self.report["results"]
        self.row=self.results["steam"]

    def test_rounding(self):
        self.assertEqual(price(6590.540896,"yield"),1647635224)
        self.assertEqual(price(6590.540896,"dump"),1700000000)
        self.assertEqual([price(x*4,"dump")//10**6 for x in (19.9,20.9,21,200.8,201,2001)],
                         [19,20,30,200,300,2100])

    def test_evidence(self):
        validate(self.results)
        self.assertEqual(self.report["programs"],
                         ref.load(ref.EVIDENCE/"radio-reht2.json")["programs"])

    def test_balance(self):
        self.row["paid"]["yield"]["reload"]+=1
        with self.assertRaises(ValueError):
            validate(self.results)

    def test_stale(self):
        for i in range(2):
            pair=self.row["unpaid"]["lost"]["lost"][i]
            pair[0],pair[2]=pair[2],pair[0]
            with self.assertRaises(ValueError):
                validate(self.results)
            pair[0],pair[2]=pair[2],pair[0]

    def test_refusal(self):
        self.row["unpaid"]["refusal"]["balance"]-=1
        with self.assertRaises(ValueError):
            validate(self.results)

    def test_speed(self):
        self.row["contact"]["peak"][0]=110.31167
        with self.assertRaises(ValueError):
            validate(self.results)

    def test_retired(self):
        self.row["paid"]["dump"]["target"]["finish"]=120000
        with self.assertRaises(ValueError):
            validate(self.results)

    def test_interop(self):
        reports=[dict(platform=k,program=h,inputs=self.report["inputs"],
                      results=copy.deepcopy(self.results)) for k,h in self.report["programs"].items()]
        self.assertEqual(merge(reports),self.report)
        with self.assertRaises(ValueError):
            merge(reports[:2]+[reports[1]])
        reports[-1]["results"]["gog"]["paid"]["dump"]["target"]["transaction_micro"]+=1
        with self.assertRaises(ValueError):
            merge(reports)


if __name__=="__main__":
    unittest.main()
