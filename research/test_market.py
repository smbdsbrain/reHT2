import copy
import unittest

from compare_market import compare, encode, fingerprint, grouped, ref, SOURCE, validate


class MarketTests(unittest.TestCase):
    def setUp(self):
        self.frames=[]
        self.rows=[]
        for i in range(3):
            actors={1:dict(role="sale",variant=10 if i<2 else 11,xyz=(0.5,-2,7)),
                    2:dict(role="hire" if i<1 else "expired",variant=12,xyz=(0,5,0),until=120)}
            self.frames.append(dict(active=actors,player=(55,12,-30),world=100+100*i,local=100))
            self.rows.append([[n,r["variant"],r["role"]] for n,r in actors.items()])
        self.data=dict(profile="market-v1",sites=92,samples=self.rows,
                       initial=[[1,10,"sale",0.5,-2,7,0],[2,12,"hire",0,5,0,120]])

    def test_isolation(self):
        first=encode(self.frames)
        later=copy.deepcopy(self.frames)
        later[-1]["active"][2]["role"]="hire"
        later[-1]["active"][1]["variant"]=40
        later[0]["active"][1]["xyz"]=(1,3,7)
        self.assertEqual(first,encode(later))
        self.assertNotEqual(first,encode(later,"clock"))
        self.assertNotEqual(first,encode(later,"expired"))
        self.assertNotEqual(fingerprint(later),fingerprint(self.frames))

    def test_keys(self):
        self.assertEqual(grouped(self.frames)["observations"],6)
        for key in ("initial","samples"):
            with self.subTest(key=key),self.assertRaises(ValueError):
                bad=copy.deepcopy(self.data)
                bad[key].pop()
                compare(self.frames,bad)
        self.rows[-1][-1][0]=1
        with self.assertRaises(ValueError):
            compare(self.frames,self.data)

    def test_sites(self):
        self.assertEqual(compare(self.frames,self.data)["position_misses"],0)
        self.data["initial"][1][4]+=1e-7
        self.assertEqual(compare(self.frames,self.data)["position_misses"],0)
        self.data["initial"][1][4]+=.01
        self.assertEqual(compare(self.frames,self.data)["position_misses"],3)

    def test_timer(self):
        self.assertEqual(compare(self.frames,self.data)["hire_misses"],0)
        self.rows[-1][-1][2]="hire"
        r=compare(self.frames,self.data)
        self.assertEqual((r["hire_misses"],r["changed_misses"]),(1,0))
        self.assertEqual(r["samples"],[[1,0],[0,0],[1,1]])

    def test_variants(self):
        self.rows[-1][0][1]=35
        r=compare(self.frames,self.data)
        self.assertEqual((r["changed_misses"],r["variant_misses"]),(0,1))
        self.rows[-1][0][1]=10
        r=compare(self.frames,self.data)
        self.assertEqual((r["changed_misses"],r["variant_misses"]),(1,1))

    def test_evidence(self):
        original=ref.load(SOURCE)
        evidence=ref.load(ref.EVIDENCE/"market-reht2.json")["results"]
        validate(evidence,original)
        bad=copy.deepcopy(evidence)
        sample=bad["steam"]["runs"]["wave14route"]
        sample["changed_misses"]=0
        sample["samples"][0][1]=35
        with self.assertRaises(ValueError):
            validate(bad,original)


if __name__=="__main__":
    unittest.main()
