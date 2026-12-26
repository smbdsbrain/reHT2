"""Control the first charge from the original ledger and the approach to a B3D radar."""
import argparse
import json
import math
from pathlib import Path
import re
import struct
from statistics import median

from compare_hud import HUD
from compare_rescue import (ARCHIVE, EDITIONS, PRIMARY, SERIES, OBSERVED as CONTROLS,
                            TARGETS, digest, ref, require)
from reference.waybill import anm, inspect, xai

OBSERVED=ref.EVIDENCE/"radar-original.json"
PANEL=ref.EVIDENCE/"hud-reht2.json"
SPEED_TOLERANCE=5000  # millikm/h


def camera(scene,room):
    # Independent narrow reader for the recorded rooms. The game instead
    # traverses the actual room tree and maps every applicable device.
    signature=struct.pack("<I",333)+room.ljust(32,b"\0")+struct.pack("<I",19)
    require(scene.count(signature)==1,"missing room")
    start=scene.index(signature)
    end=re.search(rb"M\x01\0\0room_[\w]+\0",scene[start+len(signature):])
    require(end,"missing next room")
    part=scene[start:start+len(signature)+end.start()]
    name=struct.pack("<I",333)+b"RadarEvents".ljust(32,b"\0")+struct.pack("<I",5)
    require(part.count(name)==1,"unexpected radar group")
    group=part.index(name)
    plane=struct.unpack_from("<4f",part,group+148)
    action,device,count,speed,nx,ny,nz=struct.unpack_from("<3I4f",part,group+300)
    require((action,count)==(30,4) and device<0xffffffff and plane[:3]==(nx,ny,nz) and
            abs(math.hypot(nx,ny)-1)<1e-5 and nz==0 and 5<speed<=360,"bad radar record")
    return dict(room=room.decode(),offset=start+group,device=device,threshold=speed,plane=plane)


def observe(folder,scene,control,known):
    log=folder/"control"
    require(digest(log)==control["control"],"wrong log")
    events=[json.loads(line) for line in log.read_bytes().splitlines()]
    checkpoints={r[-1]:r for r in events if r[1]=="checkpoint"}
    cost=known["costs"][0]
    # The nearest saved cab to the boundary comes from opposite sides on
    # different runs. Examine the rooms at both ends of the debit interval.
    source=[]
    for f in folder.glob("checkpoint*.pl1"):
        data=f.read_bytes()
        s=inspect(xai(data))
        tick=round((s["duration"]-s["remaining"])*120)
        if tick not in (cost["after"],cost["through"]):
            continue
        row=checkpoints[digest(f)]
        cars=anm(data)
        tag=struct.pack("<II",100000,3)
        require(cars.count(tag)==1 and row[3]==s["cash"],"lost car or wallet")
        p=cars.index(tag)+31
        room=cars[p:p+24].split(b"\0")[0]
        source.append((tick,room,row[2],round(s["cash"]*1e6)))
    source.sort()
    require(len(source)==2 and source[0][3]-source[1][3]==cost["cost_micro"],"bad debit")
    sensors=[]
    for room in {r[1] for r in source}:
        if room.startswith(b"room_ch"):
            sensors.append(camera(scene,room))
    poses=[r for r in events if r[1]=="pose"]
    hits=[]
    for s in sensors:
        x,y,_,d=s["plane"]
        def distance(r):
            return r[3]*x+r[4]*y+d
        for i in range(3,len(poses)):
            a,b=poses[i-1:i+1]
            if not (source[0][2]<a[2]<=source[1][2] and distance(a)<0<=distance(b)
                    and 0<b[0]-a[0]<.3 and x*math.cos(a[6])+y*math.sin(a[6])>.95):
                continue
            # The first HUD samples on both sides use the game's own clock.
            # Keep the pilot estimate too. A save stalls the wall clock and
            # can produce a large transient in its differentiated position.
            panels=[r for r in events if r[1]=="hud" and abs(r[0]-b[0])<1.5]
            left=max((r for r in panels if r[0]<=a[0]),key=lambda r:r[0])
            right=min((r for r in panels if r[0]>=b[0]),key=lambda r:r[0])
            hud=[left[2]["kmh"],right[2]["kmh"]]
            speed=round(median(r[7] for r in poses[i-3:i])*3600)
            if s["threshold"]<min(hud) and max(hud)<=s["threshold"]+15:
                hits.append(dict(**s,pilot_milli_kmh=speed,hud_kmh=hud,
                                 bracket=[a[2],b[2]],signed_mm=[round(distance(r)*1000) for r in (a,b)]))
    require(len(hits)==1,"ambiguous active radar")
    return dict(**hits[0],balance=source[1][3],cost=cost["cost_micro"],
                checkpoints=[r[2] for r in source],control=control["control"])


def extract(stage):
    ledger,controls=ref.load(HUD),ref.load(CONTROLS)
    require(controls["expenses"]==digest(HUD),"changed observations")
    runs={}
    for ed in EDITIONS:
        path=ARCHIVE/ed/stage/"game/ENV/ch.b3d"
        scene=path.read_bytes()
        runs[ed]={name:dict(scene=digest(path),**observe(ARCHIVE/"lab"/f"{ed}-{name}",scene,
                        controls["runs"][ed][name],ledger["runs"][ed][name])) for name in SERIES}
    return dict(reference=digest(CONTROLS),runs=runs)


def verdict(item,known):
    if len(item["tickets"])!=1 or len(item["at_fine"])!=1:
        return dict(ref33=False)
    t=item["tickets"][0]
    h=item["at_fine"][0]
    speed=t["speed_milli_kmh"]
    lo=min(known["hud_kmh"])*1000
    hi=(max(known["hud_kmh"])+1)*1000-1
    delta=speed-min(hi,max(lo,speed))
    match=(item["zones"]>0 and item["warnings"]>0 and h["visible"] and h["balance"]==known["balance"]
           and t["camera"]==known["device"] and t["limit_kmh"]+5==known["threshold"]
           and known["threshold"]*1000<speed<=(known["threshold"]+15)*1000
           and t["cost_micro"]==item["fines_micro"]==known["cost"] and abs(delta)<=SPEED_TOLERANCE)
    return dict(ref33=bool(match),speed_delta_milli_kmh=delta,
                pilot_delta_milli_kmh=speed-known["pilot_milli_kmh"],ticket=t,balance=h["balance"])


def compare(panel):
    observed=ref.load(OBSERVED)
    report=ref.load(panel)
    require(observed["reference"]==digest(CONTROLS) and report["inputs"]["reference"]==digest(HUD)
            and set(report["programs"])==TARGETS,"missing platform or changed control")
    results={ed:{name:verdict(report["results"][ed][name],observed["runs"][ed][name])
                 for name in SERIES} for ed in EDITIONS}
    return dict(inputs=dict(original=digest(OBSERVED),hud=digest(panel),tolerance=SPEED_TOLERANCE),
                programs=report["programs"],results=results)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--extract",action="store_true")
    parser.add_argument("--panel",type=Path,default=PANEL)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--strict",action="store_true")
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    report=extract(args.stage) if args.extract else compare(args.panel)
    args.out.write_bytes((json.dumps(report,indent=1,allow_nan=False)+"\n").encode())
    if not args.extract:
        for ed,groups in report["results"].items():
            for name,r in groups.items():
                print(ed,name,r["ref33"],r.get("speed_delta_milli_kmh"))
        if args.strict and not all(s["ref33"] for s in report["results"][PRIMARY].values()):
            raise SystemExit(2)


if __name__=="__main__":
    main()
