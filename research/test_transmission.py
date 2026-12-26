"""Mutate selectors, observations and reported tolerances independently."""
import json
import unittest

import compare_transmission as tx


class TransmissionTests(unittest.TestCase):
    def test_blind(self):
        def log(gear,rpm):
            data=[0,"hud",dict(kmh=18,gear=gear,rpm100=rpm)]
            return [json.dumps(x) for x in ([0,"pose",0],data)]
        first=tx.read_samples(log("2",18))
        self.assertEqual(first,tx.read_samples(log("N",18)))
        self.assertEqual(tx.speeds(first),tx.speeds(tx.read_samples(log(None,5))))
        self.assertEqual(tx.speeds([[0,0],[18,30]]),b"139\n5139\n")

    def test_invalid(self):
        for k,r in [(True,1),(-1,1),(360,1),(10,None),(10,-1),(10,200)]:
            with self.assertRaises(ValueError):
                tx.read_samples([json.dumps([0,"hud",dict(kmh=k,rpm100=r)])])
        with self.assertRaises(ValueError):
            tx.read_samples([])

    def test_boundary(self):
        pairs=[[17,23],[18,0]]+[[18,23]]*10
        rows=[[2,21,3,33]]*11+[[2,26,3,23]]
        a=tx.summary(pairs,rows)
        self.assertTrue(a["ref30"])
        self.assertEqual((a["samples"],a["moving"],a["automatic"]["matches"]),(12,10,9))
        self.assertEqual(a["flat"]["matches"],1)
        self.assertEqual(a["automatic"]["first"],dict(index=11,delta_rpm=300))
        self.assertEqual(a["automatic"]["worst"],a["automatic"]["first"])
        rows[-2]=[2,20,3,23]
        self.assertFalse(tx.summary(pairs,rows)["ref30"])
        for bad in (rows[:-1],rows+rows[:1]):
            with self.assertRaises(ValueError):
                tx.summary(pairs,bad)

    def test_outlier(self):
        for key in ("first","worst"):
            result=tx.ref.load(tx.ref.EVIDENCE/"transmission-reht2.json")
            result["results"]["steam"]["ai02"]["automatic"][key]["index"]=-1
            with self.assertRaises(ValueError):
                tx.validate(result)

    def test_archive(self):
        result=tx.ref.load(tx.ref.EVIDENCE/"transmission-reht2.json")
        tx.validate(result)
        item=result["results"]["steam"]["ai02"]
        for key in ("ref30","moving","samples"):
            old=item[key]
            item[key]=not old
            with self.assertRaises(ValueError):
                tx.validate(result)
            item[key]=old
        item["automatic"]["histogram"]["0"]-=1
        with self.assertRaises(ValueError):
            tx.validate(result)


if __name__=="__main__":
    unittest.main()
