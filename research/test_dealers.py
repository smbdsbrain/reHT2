import copy
import unittest
from unittest.mock import patch

from compare_dealers import merge, ref, validate, verify_card


class DealerTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(ref.EVIDENCE/"dealer-reht2.json")
        self.result=self.report["results"]["steam"]

    def test_inventory(self):
        validate(self.result)
        for key in ("models","sold","refused","rows"):
            with self.subTest(key=key),self.assertRaises(ValueError):
                bad=copy.deepcopy(self.result)
                bad["stock"][key].pop()
                validate(bad)

    def test_paint(self):
        card=dict(slot=4,id=0,hp=100,price=50,color=3,capacity_kg=0)
        data=dict(purchase_price=50,display_power_hp=100,color=3)
        data["class"]="tractor"
        verify_card(card,0,data,[4])
        for key in card:
            with self.subTest(key=key),self.assertRaises(ValueError):
                verify_card(dict(card,**{key:card[key]+1}),0,data,[4])

    def test_booking(self):
        for key in ("double","poor","blocked","ticks","payment"):
            with self.subTest(key=key),self.assertRaises(ValueError):
                bad=copy.deepcopy(self.result)
                bad["flow"][key]=None
                validate(bad)
        for i in range(4):
            with self.subTest(i=i),self.assertRaises(ValueError):
                bad=copy.deepcopy(self.result)
                bad["flow"]["balances"][i]+=1
                validate(bad)

    def test_limits(self):
        for j in range(3):
            with self.subTest(j=j),self.assertRaises(ValueError):
                bad=copy.deepcopy(self.result)
                bad["flow"]["limits"][j][1]-=1
                validate(bad)

    def test_merge(self):
        reports=[dict(platform=k,programs=v,inputs=self.report["inputs"],
                      results=copy.deepcopy(self.report["results"]))
                 for k,v in self.report["programs"].items()]
        with patch.object(ref,"load",side_effect=lambda r:r):
            self.assertEqual(merge(reports),self.report)
            with self.assertRaises(ValueError):
                merge([reports[0],reports[0],reports[1]])
            reports[-1]["results"]["steam"]["flow"]["snapshots"][0]="0"*64
            with self.assertRaises(ValueError):
                merge(reports)


if __name__=="__main__":
    unittest.main()
