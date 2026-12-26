"""Exercise the cross-platform RHTC report validator with independent mutations."""
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from compare_condition import merge, ref, validate


class ConditionTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(ref.EVIDENCE/"condition-reht2.json")
        self.results=self.report["results"]
        self.row=self.results["steam"]

    def test_continuation(self):
        validate(self.results)
        self.row["second"]["condition"]["odometer_mm"]-=self.row["first"]["travel_mm"]
        with self.assertRaises(ValueError):
            validate(self.results)

    def test_equipment(self):
        self.row["second"]["condition"]["equipment"]=0
        with self.assertRaises(ValueError):
            validate(self.results)

    def test_statement(self):
        self.row["second"]["cash"]+=1
        with self.assertRaises(ValueError):
            validate(self.results)

    def test_installation(self):
        self.row["snapshot"]=self.results["gog"]["snapshot"]
        with self.assertRaises(ValueError):
            validate(self.results)

    def test_transfer(self):
        with TemporaryDirectory() as tmp:
            files=[]
            for key,program in self.report["programs"].items():
                for source in (None,self.report["read_from"][key]):
                    data=dict(platform=key,program=program,results=self.results,
                              inputs=self.report["inputs"],source=source)
                    files.append(Path(tmp)/str(len(files)))
                    files[-1].write_text(json.dumps(data),"utf-8")
            self.assertEqual(merge(files),self.report)
            with self.assertRaises(ValueError):
                merge(files[:-1])
            data["source"]=key
            files[-1].write_text(json.dumps(data),"utf-8")
            with self.assertRaises(ValueError):
                merge(files)


if __name__=="__main__":
    unittest.main()
