"""Offline consistency of the retained numerical wave-0 observations."""
from collections import Counter
import json
from pathlib import Path
import unittest

from ref_inputs import digest
from tolerances import stopping_errors
from turn_sample import decode


DATA=Path(__file__).resolve().parents[1]/"coverage/evidence/wheel"


def read(name):
    return json.loads((DATA/(name+".json")).read_text(encoding="utf-8"))


class Evidence(unittest.TestCase):
    def test_hashes_and_targets(self):
        road=read("road")
        merged=read("merged")
        self.assertEqual(road["comparison"],digest(DATA/"merged.json"))
        self.assertEqual(set(merged["binaries"]),{"linux64","win32","win64"})
        self.assertEqual(set(merged["binaries"]),set(road["probes"]))
        self.assertEqual(set(read("sessions")),{"steam","gog"})
        for ed,r in merged["results"].items():
            self.assertEqual(r["reference"],digest(DATA/f"pilot-{ed}.json"))
            self.assertEqual(set(read("labs")[ed]),{"braking","coast","rolling","validate"})
            self.assertEqual(read("pilot-"+ed)["route"]["sha256"],road["results"][ed]["steering"]["control"])

    def test_terminal_state(self):
        for ed,r in read("merged")["results"].items():
            original=read("pilot-"+ed)
            bill=r["way"]
            saves=original["saves"]
            self.assertEqual(bill["receipt"],original["panel"]["receipt"])
            self.assertEqual(bill["contract_mm"],0)
            self.assertEqual([x[1] for x in bill["events"]][-3:],["arrived","delivered","paid"])
            self.assertEqual(bill["paid_cents"],round((saves["paid"]["cash"]-saves["idle"]["cash"])*100))
            self.assertEqual(bill["balance_cents"],round(saves["again"]["cash"]*100))
            self.assertEqual(r["drop"]["balance_cents"],round(saves["minus-again"]["cash"]*100))
            self.assertEqual(r["drop"]["events"][-1][1],"forfeited")
            self.assertEqual(bill["received_kg"],1713)
            self.assertGreater(bill["replay"]["packets"],100)
            self.assertTrue(bill["motion"]["controls"]["right"] and bill["motion"]["controls"]["left"])
            feedback=r["feedback"]["frames"]
            self.assertLess(feedback[2]["wheel"],0)
            self.assertGreater(feedback[-1]["wheel"],0)

    def test_first_and_second_profile(self):
        for ed,r in read("merged")["results"].items():
            original=read("pilot-"+ed)
            obs=original["braking"]
            self.assertEqual(obs["snapshot"],original["saves"]["before"]["sha256"])
            self.assertEqual(Counter(t["group"] for t in obs["trials"]),dict(fit=12,check=12,blind=18))
            self.assertEqual(len({t["sha256"] for group in ("trials","coast","rolling") for t in obs[group]}),72)
            for report in (r,read("prior")["results"][ed]):
                self.assertEqual(report["reference"],r["reference"])
                scores=stopping_errors(obs,report["braking"])
                self.assertEqual(report["tolerances"],scores)
                self.assertEqual([scores[key]["n"] for key in ("direct","rolling")],[42,30])

    def test_pairing_of_entrances(self):
        for ed,r in read("road")["results"].items():
            refs=read("arrivals")[ed]
            self.assertEqual(len(refs),25)
            self.assertEqual(len(refs),len(r["gates"]))
            self.assertEqual({row["paid"] for row in refs},{True,False})
            for a,b in zip(refs,r["gates"]):
                for key in ("id","source","paid"):
                    self.assertEqual(a[key],b[key])
                self.assertEqual(b["entered"],a["paid"])
                self.assertEqual(b["delta_ms"] is not None,a["paid"])

    def test_short_turns_and_negative_control(self):
        samples=read("samples")
        self.assertEqual(len(samples),9)
        for record in samples:
            warm,keys,y,h=decode(record)
            self.assertTrue(107<=len(keys)-warm<=133)
            if record["name"].endswith("-worst"):
                ed=record["name"].split("-")[0]
                r=(read("steam13-reduced")["motion"] if ed=="steam13"
                   else read("road")["results"][ed]["steering"])
                worst=r["worst"]
                self.assertEqual((record["control"],record["index"]),(r["control"],worst["index"]))
                self.assertAlmostEqual(y,worst["original_y"],places=6)
                self.assertAlmostEqual(h,worst["original_yaw"],places=6)
        self.assertFalse(read("steam13-reduced")["motion"]["lateral"]["accepted"])


if __name__=="__main__":
    unittest.main()
