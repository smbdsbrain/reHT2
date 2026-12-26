"""Private data and a running game are unnecessary for these checks."""
import copy
import unittest
from unittest.mock import patch

import ref_compare as ref
import ref_pilot
from compare_freight import settlement
from compare_pilot import statistics, TARGETS
from ref_freight import check
from ref_inputs import digest
from ref_pilot import audit_driver, number, COLUMNS, entry_speed
from reference.steering import Steering


class Driver(unittest.TestCase):
    def road(self):
        return Steering([[i,0,0,12] for i in range(500)])

    def test_policy(self):
        steer = self.road()
        self.assertEqual(steer.locate(125.1,-3,122),125)
        keys = lambda y,v: steer.controls(200,200,y,0,v,0)[0]
        self.assertEqual(keys(-2.65,5),{"Up","Control_L"})
        self.assertIn("Left",keys(-5,9))
        self.assertIn("Right",keys(1,9))
        self.assertEqual(keys(-2.65,25),{"Down"})
        steer.caution=(170,230,8)
        self.assertEqual(keys(-2.65,10),{"Down"})
        self.assertEqual(steer.controls(463,463,0,0,8,0)[0],{"Down"})

    def test_reconstruct_inputs(self):
        trace = [[1,"command","go 466 22",[200,-2.65,0,0]],
                 [2,"pose",200,200,-2.65,0,0,5,0,0],
                 [2.01,"+","Control_L"],[2.02,"+","Up"],
                 [2.1,"pose",201,201,-2.65,0,0,5,0,0],
                 [2.2,"-","Up"],[2.3,"-","Control_L"],[3,"paused",[],201]]
        self.assertEqual(audit_driver(trace,self.road()),1)
        for i in (0,2,3,5,6,7):
            with self.assertRaises(ValueError):
                audit_driver(trace[:i]+trace[i+1:],self.road())
        trace[1][7]=30
        with self.assertRaises(ValueError):
            audit_driver(trace,self.road())

    def test_speed_before_brake(self):
        times = [k/40 for k in range(50)]
        samples = [4*t-t*t if t<1 else 1000 for t in times]
        self.assertAlmostEqual(entry_speed(times,samples,.975),2.05)
        with self.assertRaises(ValueError):
            entry_speed(times[:10],samples[:10],.975)

    def test_receipt_cells(self):
        def read(pattern):
            p = {}
            for i,ch in enumerate(pattern):
                for x,n in enumerate(COLUMNS[int(ch)] if ch.isdigit() else "000000"):
                    for y in range(9):
                        p[7*i+x,y]=(0,)*3 if y<int(n) else (245,)*3
            return number(p,0,0,len(pattern))
        self.assertEqual(read("0   "),0)
        self.assertEqual(read("184 "),184)
        self.assertEqual(read("2659"),2659)
        for s in ("    ","0 11"):
            with self.assertRaises(ValueError):
                read(s)

    def test_brake_is_not_total_distance(self):
        # A metre lost at launch can hide a metre gained while braking.
        rows = [dict(group=g,down_m=2.,rest_m=4.) for g in ("fit","check") for _ in range(12)]
        report = statistics(rows,[(1.,4.)]*len(rows))
        self.assertEqual(report["check"]["brake_mae"],1)
        self.assertEqual(report["check"]["rest_mae"],0)
        with self.assertRaises(ValueError):
            statistics(rows,[(1.,4.)])


class Bench(unittest.TestCase):
    def test_stops_from_pilot_saves(self):
        sessions = ref.load(ref.EVIDENCE/"pilot-park.json")
        self.assertEqual(set(sessions), {"gog","steam"})
        for ed,run in sessions.items():
            trip = ref.load(ref.EVIDENCE/f"pilot-{ed}.json")
            self.assertEqual(run["snapshot"],trip["saves"]["before"]["sha256"])
            self.assertNotEqual(run["snapshot"],trip["braking"]["snapshot"])
            trials, metrics = run["trials"], run["result"]
            self.assertEqual([r["seconds"] for r in trials],[1.,1.3,1.5,1.7,1.95])
            self.assertEqual(len(metrics["predicted"]),len(trials))
            errors = [abs(p-r["brake_m"]) for p,r in zip(metrics["predicted"],trials)]
            self.assertEqual(metrics["count"],len(errors))
            self.assertAlmostEqual(metrics["brake_mae"],sum(errors)/len(errors),places=6)
            self.assertAlmostEqual(metrics["max_brake"],max(errors),places=6)

    def test_brake_sessions_use_verified_save_for_each_edition(self):
        sessions = {"gog": [], "steam": []}
        stamps = {"gog": "1"*64, "steam": "2"*64}

        def verify(path, ed, root):
            self.assertEqual(path, ref_pilot.LAB/(ed+"-trip"))
            self.assertEqual(root, ref_pilot.ROOT/".local/ref0"/ed/"lab12/game")
            return {"saves": {"before": {"sha256": stamps[ed]}}}

        def launch(cmd, *, cwd, check, env=None):
            ed, stage, mode, label, flag, action = cmd[2:8]
            self.assertEqual((cwd,check,stage,mode,flag),(ref_pilot.ROOT,True,"lab12","sim","--freight"))
            if action == "route":
                self.assertIsNone(env)
            else:
                self.assertEqual(env["REHT2_BRAKE_FROM"], "trip")
                self.assertEqual(env["REHT2_BRAKE_SHA"], stamps[ed])
                self.assertEqual(cmd[8:], ["--reps","3"])
            sessions[ed].append((label,action))

        with patch.object(ref_pilot,"reduce_trip",verify), patch.object(ref_pilot.subprocess,"run",launch):
            ref_pilot.run("lab12","trip","stop","blind","coast","roll")
        for rows in sessions.values():
            self.assertEqual(rows,[("trip","route"),("stop","braking"),("blind","validate"),
                                   ("coast","coast"),("roll","rolling")])

    def test_original_and_port(self):
        result = ref.load(ref.EVIDENCE/"pilot-reht2.json")
        self.assertEqual(set(result["binaries"]),TARGETS)
        self.assertEqual(set(result["results"]),{"gog","steam"})
        for ed,actual in result["results"].items():
            path = ref.EVIDENCE/f"pilot-{ed}.json"
            record = ref.load(path)
            self.assertEqual(actual["reference"],digest(path))
            self.assertEqual(record["edition"],ed)
            route = record["route"]
            self.assertEqual(route["decisions"]+len(route["legs"]),route["poses"])
            self.assertEqual(route["presses"],sum(route["keys"].values()))
            self.assertEqual(route["legs"][0][0],0)
            self.assertGreaterEqual(route["legs"][-1][2],18140)
            saves = record["saves"]
            check(saves)
            start, panel = saves["load"],record["panel"]
            credit = round((saves["paid"]["cash"]-saves["idle"]["cash"])*100)
            fine = round((saves["minus-paid"]["cash"]-saves["minus-idle"]["cash"])*100)
            for name in ("way","invoice","drop"):
                r = actual[name]
                closing = saves["minus-paid" if name=="drop" else "paid"]["cash"]
                self.assertEqual(settlement(r,start,panel,name,credit,fine,closing),0)
                self.assertEqual(sum(r["key_ticks"].values()),r["tick"])
                self.assertEqual(r["on_board_kg"],0)
                self.assertEqual(r["received_kg"],0 if name=="drop" else r["kg"])
                if name!="drop":
                    self.assertGreater(min(r["key_ticks"].values()),0)
                    self.assertLessEqual(r["tick"],r["deadline_tick"])
                    self.assertTrue(0<=r["length_mm"]-r["progress_mm"]<=1500)
            for key,delta in (("contract_mm",1),("way_metres",.00001),("length_mm",-1),
                              ("paid_cents",-1),("balance_cents",1),("rate",.0001),("duration_s",.001)):
                changed=copy.deepcopy(actual["way"])
                changed[key]+=delta
                with self.assertRaises(ValueError):
                    settlement(changed,start,panel,"way",credit,fine,saves["paid"]["cash"])
            self.assertEqual(actual["previous"]["delta"],0)
            self.assertEqual(actual["missing"],"invalid_waybill")
            self.assertEqual(len(actual["gates"]),3)
            self.assertTrue(all(abs(r["error_m"])<.30 for r in actual["gates"][:2]))

    def test_braking(self):
        result = ref.load(ref.EVIDENCE/"pilot-reht2.json")
        prior = ref.load(ref.EVIDENCE/"pilot-prior.json")
        for ed,actual in result["results"].items():
            data = ref.load(ref.EVIDENCE/f"pilot-{ed}.json")["braking"]
            self.assertEqual(data["kg"],1713)
            self.assertEqual(len(data["trials"]),42)
            self.assertEqual(len(data["coast"]),15)
            self.assertEqual(len(data["rolling"]),15)
            self.assertEqual(prior["results"][ed]["reference"],actual["reference"])
            for report in (actual["braking"],prior["results"][ed]["braking"]):
                stats = statistics(data["trials"],report["predicted"])
                for key in ("fit","check","blind"):
                    self.assertEqual(stats[key],report[key])
                for group in ("coast","rolling"):
                    coast=report[group]
                    self.assertEqual(len(coast["predicted"]),len(data[group]))
                    errors=[abs(p-r["brake_m"]) for p,r in zip(coast["predicted"],data[group])]
                    self.assertAlmostEqual(sum(errors)/len(errors),coast["brake_mae"],places=5)
            for group in ("coast","rolling"):
                self.assertLess(actual["braking"][group]["brake_mae"],
                                prior["results"][ed]["braking"][group]["brake_mae"])
            for group in ("check","blind"):
                for metric in ("rest_mae","brake_mae"):
                    self.assertLess(actual["braking"][group][metric],
                                    prior["results"][ed]["braking"][group][metric])


if __name__=="__main__":
    unittest.main()
