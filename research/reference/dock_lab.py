"""Short entries from one parked, loaded truck. Never write vehicle coordinates."""
import json
import math
import os
from pathlib import Path
import shutil
import time

from arrival import brake, save_as
from freight import REPLAY
from observe import capture, press, read_hud, sha, xdo
from waybill import snapshot
from dock_lab_plan import SWEEPS, VALIDATION


def entry(pose, lane, stop):
    x, y, z, h = pose()
    if not (2317 < x < 2359 and abs(y+550)<6 and abs(h)<.55):
        raise RuntimeError("not parked on the final straight")
    start = previous = time.monotonic()
    v = rate = 0.
    held = set()
    rows = []
    rest = None
    hud = None
    try:
        while previous-start < 21:
            time.sleep(max(.001, previous+.055-time.monotonic()))
            t = time.monotonic()
            dt = t-previous
            previous = t
            old, heading = x,h
            x, y, z, h = pose()
            v += ((x-old)/dt-v)*min(1,dt*4)
            rate += ((h-heading)/dt-rate)*min(1,dt*6)
            steer = math.atan2(lane-550-y, 8.)-h-.31*rate
            keys = set()
            if rest is not None or x >= 2377.5+stop or t-start>17:
                rest = rest or t
                keys.add("Down")
            else:
                if v < 4.3:
                    keys.add("Up")
                if abs(steer)>.025:
                    keys.add("Left" if steer>0 else "Right")
            for key in sorted(held-keys):
                xdo("keyup",key)
            for key in sorted(keys-held):
                xdo("keydown",key)
            held=keys
            if not rows or x>2368 or len(rows)%6==0:
                hud=read_hud(capture().load())["remaining"]
            rows.append([t-start,x,y,z,h,v,hud,sorted(keys)])
            if rest and t-rest>3.1:
                break
    finally:
        for key in sorted(held):
            xdo("keyup", key)
    return rows


def measure(edition,camera,save,out,reps):
    source = Path("/work/before.pl1")
    if sha(source) != os.getenv("REHT2_BRAKE_SHA", REPLAY[edition]):
        raise RuntimeError("foreign snapshot")
    bill = snapshot(source)
    if bill["count"]!=1 or bill["target"]!=9 or bill["cargo"]!=26:
        raise RuntimeError("unexpected load")
    plan=VALIDATION if os.getenv("REHT2_BRAKE_SHA") else SWEEPS
    for i,(lane,stop) in enumerate(plan[:reps]):
        shutil.copyfile(source,save)
        press("F9")
        time.sleep(5)
        brake(2)
        hud=read_hud(capture().load())
        if hud["kmh"] != 0 or not hud["remaining"] or sha(save)!=bill["sha256"]:
            raise RuntimeError("not parked with active cargo")
        rows=entry(camera.pose,lane,stop)
        name="entry%02d"%i
        save_as(save,out,name)
        final=snapshot(out/(name+".pl1"))
        first=next((r for r in rows if r[6]==0),None)
        print(edition, name, lane, stop, "zero", first and first[1:3], "end", rows[-1][1:3],
              "cargo",final["count"],"delta",final["cash"]-bill["cash"],flush=True)
        (out/(name+".json")).write_text(json.dumps(dict(edition=edition,origin=bill["sha256"],
                 lane=lane,stop=stop,rows=rows,end=final["sha256"])))
