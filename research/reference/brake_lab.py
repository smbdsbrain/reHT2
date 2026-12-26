"""Short loaded drives from a known parked ZIL, independent of the delivery pilot."""
import json
import math
import os
from pathlib import Path
import shutil
import time

from freight import REPLAY
from arrival import brake
from observe import capture, press, read_hud, sha, xdo
from waybill import snapshot

# The second set is validation only. Include intermediate durations and a longer stop.
SERIES = {"fit": (1.10, 1.40, 1.55, 1.80), "check": (.95, 1.25, 1.65, 2.10)}


def sample(camera, duration, coast):
    start = time.monotonic()
    # Leave an independent period at rest after key-up, but end the
    # manoeuvre before subsequent vehicles can push the stopped cab.
    release=.40+duration+coast+2.25
    keys = [(.40, "keydown", "Up"), (.40+duration, "keyup", "Up"),
            (.40+duration+coast, "keydown", "Down"), (release, "keyup", "Down")]
    samples, commands, launch = [], [], None
    while time.monotonic() < start+release+.38:
        now = time.monotonic()
        if keys and now >= start+keys[0][0]:
            _, op, key = keys.pop(0)
            xdo(op, key)
            commands.append([op, key, now-start, time.monotonic()-start])
            continue
        if launch is None and now-start >= 1.18:
            launch = read_hud(capture().load())
        pose = camera.pose()
        samples.append([time.monotonic()-start, *pose])
        delay = min(.016, (start+keys[0][0]-time.monotonic()) if keys else 1)
        time.sleep(max(0, delay))
    return dict(commands=commands, samples=samples, launch=launch, final=read_hud(capture().load()))


def measure(edition, camera, save, out, repetitions, mode):
    source = Path("/work/before.pl1")
    expected = os.getenv("REHT2_BRAKE_SHA")
    if sha(source) != (expected or REPLAY[edition]):
        raise RuntimeError("foreign snapshot")
    bill = snapshot(source)
    if bill["count"] != 1 or bill["target"] != 9 or bill["cargo"] != 26:
        raise RuntimeError("unexpected load")
    shutil.copyfile(source, save)
    origin = None if expected else (2345, -552, .33)
    series = {"blind": (1., 1.3, 1.5, 1.7, 1.95, 2.)} if mode == "validate" else SERIES
    if mode == "coast":
        series = {"coast": (1.1, 1.4, 1.55, 1.8, 2.)}
    if mode == "rolling":
        series = {"rolling": (1., 1.3, 1.5, 1.7, 1.95)}
    for repeat in range(repetitions):
        for group, durations in series.items():
            for n, duration in enumerate(durations):
                for attempt in range(4):
                    press("F9")
                    begin=time.monotonic()
                    if expected:
                        # F9 loading time varies with the host. A fixed delay either
                        # swallows Down during loading or starts in passing traffic.
                        time.sleep(3.75)
                        while time.monotonic()-begin<10:
                            state=read_hud(capture().load())
                            if (state["kmh"]==0 and state["remaining"] and
                                    0<=bill["remaining"]-state["remaining"]<3.1):
                                break
                            time.sleep(.06)
                        else:
                            raise RuntimeError("no loaded stationary HUD after F9")
                        time.sleep(.25)
                    else:
                        time.sleep(5)
                    wait_s=round(time.monotonic()-begin,4)
                    brake(2)
                    hud=read_hud(capture().load())
                    if sha(save)!=bill["sha256"]:
                        raise RuntimeError("foreign snapshot after F9")
                    if expected:
                        for _ in range(10):
                            if hud["rpm100"]==2:
                                break
                            time.sleep(.06)
                            hud=read_hud(capture().load())
                    x,y,z,h=camera.pose()
                    if not (hud["kmh"]==0 and hud["remaining"] and
                            2317<x<2359 and abs(y+550)<6 and abs(h)<.55 and
                            (not expected or hud["rpm100"]==2)):
                        print("invalid origin",edition,wait_s,hud,flush=True)
                        continue
                    if origin is None:
                        origin=x,y,h
                    if math.hypot(x-origin[0],y-origin[1])>=1 or abs(h-origin[2])>=.06:
                        raise RuntimeError("different parking spot")
                    try:
                        record=sample(camera,duration,.85 if group=="coast" else 1.1 if group=="rolling" else 0.)
                    finally:
                        xdo("keyup","Up","keyup","Down")
                    record.update(edition=edition,group=group,index=n,repeat=repeat,duration=duration,
                                  start=hud,snapshot=bill["sha256"],wait_s=wait_s,attempt=attempt)
                    path=out/f"stop-{group}-{n}-{repeat}.json"
                    rows=record["samples"]
                    release=sum(record["commands"][-1][2:])/2
                    last=min(rows,key=lambda r:abs(r[0]-release))
                    if (record["final"]["kmh"]!=0 or not record["final"]["remaining"] or
                            math.dist(last[1:3],rows[-1][1:3])>=.08):
                        # Preserve every rejected observation. Compare no model
                        # predictions when deciding if the trial was stationary.
                        (out/f"unstable-{path.stem}-{attempt}.json").write_text(json.dumps(record))
                        print("unstable",edition,path.stem,attempt,record["final"],flush=True)
                        continue
                    path.write_text(json.dumps(record))
                    travelled=math.dist(rows[-1][1:3], (x,y))
                    print("brake",path.stem,round(travelled,4),record["launch"],record["final"],flush=True)
                    break
                else:
                    raise RuntimeError("no stable brake trial")
