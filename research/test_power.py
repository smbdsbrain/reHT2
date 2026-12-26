"""Regression tests for the joint wave 0 evidence and its matrix entries."""
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

from check_power import audit, reconcile, ref, save, verify_matrix


class PowerTests(unittest.TestCase):
    def setUp(self):
        self.root=ref.EVIDENCE

    def test_dashboard(self):
        h=ref.load(self.root/"hud-reht2.json")["results"]["steam"]["ai02"]
        r=ref.load(self.root/"rescue-reht2.json")["results"]["steam"]["ai02"]
        reconcile(h,r)
        for obj,key in [(h["paid"],"cash_micro"),(r["full"],"receipt_micro"),
                        (h["tickets"][0],"cost_micro"),(r["full"]["calls"][0],"tick")]:
            obj[key]+=1
            with self.assertRaises(ValueError):
                reconcile(h,r)
            obj[key]-=1

    def test_matrix(self):
        result=audit(self.root)
        log=self.root.parent/"results.tsv"
        verify_matrix(result,log)
        for run in result["steam"].values():
            run["checks"]["REF-30"]=False
        with self.assertRaises(ValueError):
            verify_matrix(result,log)

    def test_mixed_builds(self):
        with TemporaryDirectory() as work:
            for name in ("hud-reht2","rescue-reht2","transmission-reht2","condition-reht2",
                         "north-power","radar-reht2"):
                row=ref.load(self.root/(name+".json"))
                if name=="rescue-reht2":
                    row["programs"]["linux64"]="0"*64
                save(Path(work)/(name+".json"),row)
            with self.assertRaisesRegex(ValueError,"mixed binaries"):
                audit(Path(work))

    def test_archive_immutable(self):
        with TemporaryDirectory() as temp:
            path=Path(temp)/"record.json"
            save(path,dict(test=True))
            save(path,dict(test=True))
            with self.assertRaises(ValueError):
                save(path,dict(test=False))
            self.assertTrue(ref.load(path)["test"])


if __name__=="__main__":
    unittest.main()
