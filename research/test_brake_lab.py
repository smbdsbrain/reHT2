"""Exercise the acquisition code without an X server, F8 file or real waiting."""
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import ref_pilot


class FakeWorld:
    stamp="5"*64
    def __init__(self):
        self.now=0
        self.observed=False
        self.restores=0
        self.bad_first=False
        self.holds=[]
        self.file="5"*64

    def press(self,key):
        assert key=="F9"
        self.observed=False
        self.restores+=1
        self.since=self.now

    def sleep(self,delay):
        self.now+=max(delay,.000001)

    def hold(self,seconds):
        assert self.observed
        self.holds.append(seconds)
        self.sleep(seconds)

    def hud(self,screen):
        ready=self.now-self.since>4.2
        self.observed|=ready
        return dict(kmh=0,remaining=500 if ready else 440,rpm100=2,gear="N")

    def snapshot(self,path):
        return dict(count=1,target=9,cargo=26,remaining=500,sha256=self.stamp)

    def pose(self):
        drift=self.bad_first and self.restores==1 and self.now-self.since>10.25
        return (2343+int(drift),-552,211,.33)

    def load(self):
        obs=SimpleNamespace(capture=lambda:SimpleNamespace(load=lambda:None),press=self.press,
                            read_hud=self.hud,xdo=lambda *args:None,sha=lambda f:self.file)
        modules=dict(observe=obs,freight=SimpleNamespace(REPLAY={}),
                     arrival=SimpleNamespace(brake=self.hold),waybill=SimpleNamespace(snapshot=self.snapshot))
        spec=importlib.util.spec_from_file_location("brake_lab",Path(__file__).parent/"reference/brake_lab.py")
        lab=importlib.util.module_from_spec(spec)
        with patch.dict(sys.modules,modules):
            spec.loader.exec_module(lab)
        lab.time=SimpleNamespace(monotonic=lambda:self.now,sleep=self.sleep)
        lab.shutil=SimpleNamespace(copyfile=lambda a,b:None)
        lab.SERIES={"check":(.95,)}
        lab.os=SimpleNamespace(getenv=lambda key:self.stamp)
        return lab


class Acquisition(unittest.TestCase):
    def measure(self,world,out):
        with contextlib.redirect_stdout(io.StringIO()):
            world.load().measure("steam",world,None,out,1,"braking")

    def test_wait_for_new_timer(self):
        w=FakeWorld()
        with tempfile.TemporaryDirectory() as work:
            self.measure(w,Path(work))
            raw=Path(work)/"stop-check-0-0.json"
            record=json.loads(raw.read_text())
            self.assertGreater(record["wait_s"],4.2)
            self.assertEqual(w.holds,[2])
            trial=ref_pilot.stop(raw,"steam",dict(sha256=w.stamp))
            self.assertEqual(trial["edges"][:3],[114,114,384])

    def test_late_motion_kept_apart(self):
        w=FakeWorld()
        w.bad_first=True
        with tempfile.TemporaryDirectory() as work:
            self.measure(w,Path(work))
            self.assertEqual(w.holds,[2,2])
            self.assertEqual(len(list(Path(work).glob("unstable-*.json"))),1)
            self.assertEqual(len(list(Path(work).glob("stop-*.json"))),1)

    def test_foreign_save(self):
        w=FakeWorld()
        w.file="a"*64
        with tempfile.TemporaryDirectory() as work,self.assertRaisesRegex(RuntimeError,"foreign"):
            self.measure(w,Path(work))
        self.assertEqual(w.holds,[])

    def test_resume_reuses_valid_history(self):
        captures={}
        with tempfile.TemporaryDirectory() as work,patch.object(ref_pilot,"LAB",Path(work)), \
                patch.object(ref_pilot,"reduce_trip",return_value={"saves":{"before":{"sha256":"a"*64}}}), \
                patch.object(ref_pilot.subprocess,"run") as call, \
                patch.object(ref_pilot,"validate_lab") as verify,contextlib.redirect_stdout(io.StringIO()):
            for ed in ("gog","steam"):
                for label in ("trip","pedal"):
                    (Path(work)/(ed+"-"+label)).mkdir()
            def validate(path,*args):
                if path.name=="steam-pedal":
                    raise ValueError("unstable rest")
            verify.side_effect=validate
            ref_pilot.run("stage","trip","pedal",None,None,None,retries=1,resume=True,captures=captures)
            call.assert_called_once()
            self.assertEqual(captures["steam"]["braking"],"pedalretry1")
            self.assertEqual(captures["gog"]["braking"],"pedal")
            self.assertEqual(call.call_args.kwargs["env"]["REHT2_BRAKE_FROM"],"trip")


if __name__=="__main__":
    unittest.main()
