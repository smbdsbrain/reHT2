"""Fast controls on the scoring policy itself. No installations or private logs."""
import contextlib
import io
import math
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import ref_docks
import ref_pilot
import road_checks as road
from quick_wave import same_stops
from tolerances import HUD_DELAY, score, route_check, stopping_errors


AREA=dict(store=900,key="a",axis=[1,0],centre=[2377.5,-545,210],extent=[7.5,5,2])


class Policy(unittest.TestCase):
    def test_limit_inclusive_before_rounding(self):
        self.assertTrue(score([.25]*24,"direct")["accepted"])
        self.assertFalse(score([.25000001]*24,"direct")["accepted"])

    def test_percentile_and_maximum_independent(self):
        self.assertTrue(score([0]*19+[-1],"direct")["accepted"])
        self.assertFalse(score([0]*18+[.66]*2,"direct")["accepted"])
        self.assertFalse(score([0]*19+[-1.001],"direct")["accepted"])

    def test_invalid_sample(self):
        for errors in ([],[float("nan")],[float("inf")]):
            with self.assertRaises(ValueError):
                score(errors,"rolling")

    def test_length_from_key_down(self):
        data={"trials":[dict(rest_m=3,down_m=2)]*24,"rolling":[dict(brake_m=2)]*15}
        guess={"predicted":[[4,5]]*24,"rolling":dict(predicted=[2.5]*15)}
        result=stopping_errors(data,guess)
        self.assertEqual(result["direct"]["mae"],0)
        self.assertFalse(result["rolling"]["accepted"])
        self.assertTrue(same_stops(guess,dict(guess,blind={})))
        self.assertFalse(same_stops(guess,dict(guess,rolling=dict(predicted=[2]*15))))
        guess["rolling"]["predicted"].pop()
        with self.assertRaises(ValueError):
            stopping_errors(data,guess)

    def route(self):
        controls=dict(profile="steering-v1",left=3,right=3,centre=7,odometer_mm=1000)
        return dict(steering=controls,tick=13,deadline_tick=13,progress_mm=1000,length_mm=1000,
                    trajectory=[[1,0,2369,-545,210,0,0,10,0],[13,1000,2370,-545,210,0,0,10,0]],
                    warehouse=AREA,xyz=[2370,-545,210])

    def test_trajectory(self):
        self.assertEqual(route_check(self.route())["longest_step_mm"],1000)

    def test_teleport(self):
        r=self.route()
        r["trajectory"][0][2]-=5
        with self.assertRaisesRegex(ValueError,"discontinuous"):
            route_check(r)

    def test_missed_entrance(self):
        r=self.route()
        r["trajectory"][1][2]=r["xyz"][0]=2369.999
        with self.assertRaisesRegex(ValueError,"outside"):
            route_check(r)

    def test_incomplete_sample(self):
        r=self.route()
        r["trajectory"][0].pop()
        with self.assertRaisesRegex(ValueError,"pose"):
            route_check(r)

    def test_gate_independent_of_delay(self):
        cases=[([[0,2370,-545,210],[t,2371,-545,210]],zero,{})
               for t,zero in [(HUD_DELAY,1),(HUD_DELAY+.001,1),(0.1,None),(0.1,1),(0.1,None)]]
        with patch.object(road,"batch",return_value=["0","0","0","-1","-1"]):
            rows=road.approaches(None,AREA,cases)
        self.assertEqual([r["accepted"] for r in rows],[True,False,False,False,True])

    def test_control_history(self):
        events=[[0,"+","Left"]]
        for i in range(43):
            events.append([i/18,"pose",i,.6*i,2,210,0.,10.8])
            if i==24:
                events.append([i/18,"-","Left"])
        events.append([2.5,"paused"])
        (warm,keys,y,h),=road.windows(events,{})
        self.assertEqual(len(keys)-warm,120)
        self.assertEqual([k for _,k in keys],[1]*warm+[0]*120)
        self.assertEqual((y,h),(0,0))
        self.assertAlmostEqual(road.angle(2*math.pi+.1),.1)
        events[28][0]+=.16
        excluded={"timing":0}
        self.assertEqual(list(road.windows(events,excluded)),[])
        self.assertEqual(excluded["timing"],1)

    def test_stuck_key(self):
        with self.assertRaises(ValueError):
            list(road.legs([[0,"+","Left"],[0,"pose",0,0,0,0,0,0],[.5,"paused"]]))

    def test_independent_probe_dimensions(self):
        targets=["win32","win64","linux64"]
        reports=[dict(platform=t,comparison="x",results=dict(gog={},steam={}),probe=t) for t in targets]
        rides=dict(binaries=dict.fromkeys(targets))
        self.assertEqual(len(road.merge(reports,"x",rides)["probes"]),3)
        with self.assertRaises(ValueError):
            road.merge(reports,"old",rides)
        with self.assertRaises(ValueError):
            road.merge(reports[:2]+reports[:1],"x",rides)
        reports[1]["results"]["steam"]={"changed":1}
        with self.assertRaises(ValueError):
            road.merge(reports,"x",rides)


class Acquisition(unittest.TestCase):
    def test_fresh_checkpoint(self):
        with patch.object(ref_docks,"reduce_trip",return_value={"saves":{"before":{"sha256":"7"*64}}}), \
                patch.object(ref_docks.subprocess,"run") as call, \
                tempfile.TemporaryDirectory() as work, patch.object(ref_docks,"LAB",Path(work)):
            ref_docks.measure("steam","lab","newroute","dock")
            self.assertEqual(call.call_args.kwargs["env"]["REHT2_BRAKE_FROM"],"newroute")
            self.assertEqual(call.call_args.kwargs["env"]["REHT2_BRAKE_SHA"],"7"*64)
            self.assertEqual(call.call_args.args[0][-2:],["--reps","12"])
            with self.assertRaises(ValueError):
                ref_docks.measure("gog","lab","../old","dock")

    def test_restart_after_failed_exported_trip(self):
        with tempfile.TemporaryDirectory() as work, patch.object(ref_pilot,"LAB",Path(work)):
            def launch(cmd,*,cwd,check,env=None):
                ed,session=cmd[2],cmd[5]
                if ed=="gog" and session=="trip":
                    (Path(work)/"gog-trip").mkdir()
                    raise subprocess.CalledProcessError(1,cmd)
                if session=="brake":
                    self.assertEqual(env["REHT2_BRAKE_FROM"],"tripretry1" if ed=="gog" else "trip")
            with patch.object(ref_pilot.subprocess,"run",launch), contextlib.redirect_stdout(io.StringIO()), \
                    patch.object(ref_pilot,"reduce_trip",return_value={"saves":{"before":{"sha256":"a"*64}}}):
                labels=ref_pilot.run("lab","trip","brake",None,None,None,retries=1)
            self.assertEqual(labels,{"gog":"tripretry1","steam":"trip"})


if __name__=="__main__":
    unittest.main()
