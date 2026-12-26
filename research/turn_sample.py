"""Isolate short original keyboard sequences. Run the numeric cases without Wine or game data."""
import argparse
from itertools import groupby
import json
from pathlib import Path

from ref_inputs import digest, require
from road_checks import windows, angle, batch, replay_line
from tolerances import LIMITS


def extract(control, index, name):
    events=[json.loads(line) for line in control.read_text().splitlines()]
    stats=dict(timing=0,stationary=0,speed=0)
    require(index>=0,"invalid sample index")
    for i,(warm,commands,y,h) in enumerate(windows(events,stats)):
        if index==i:
            steps=[(round(ds*10**8),k) for ds,k in commands]
            runs=[[len(list(group)),ds,key] for (ds,key),group in groupby(steps)]
            return dict(name=name,control=digest(control),index=index,warm=warm,
                        steps=runs,original_y=y,original_yaw=h)
    raise ValueError("window not present")


def decode(record):
    keys=[]
    for n,ds,k in record["steps"]:
        require(0<n<=600 and 0<ds<10**8 and k in (-1,0,1),"invalid sample")
        keys.extend([(ds/10**8,k)]*n)
        require(len(keys)<=600,"overlong sample")
    require(0<record["warm"]<len(keys),"bad warm-up")
    return record["warm"],keys,record["original_y"],record["original_yaw"]


def run(program, records):
    lines=[replay_line(decode(r)) for r in records]
    answers=batch(program,"replay",lines)
    require(records and len(answers)==len(records),"missing steering sample")
    for r,answer in zip(records,answers):
        _,y,h=map(float,answer.split())
        dy=y-r["original_y"]
        dh=angle(h-r["original_yaw"])
        yield dict(name=r["name"],lateral=round(dy,6),heading=round(dh,6),
                   accepted=abs(dy)<=LIMITS["lateral"][2] and abs(dh)<=LIMITS["heading"][2])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    action=parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--probe",type=Path)
    action.add_argument("--extract",type=Path,help="private control log for one trip")
    parser.add_argument("--name",help="choose or name one window")
    parser.add_argument("--index",type=int,help="zero-based index after sampling filters")
    parser.add_argument("--samples",type=Path,default=Path(__file__).resolve().parents[1]/
                        "coverage/evidence/wheel/samples.json")
    args=parser.parse_args()
    if args.extract:
        require(args.name and args.index is not None,"name and index required")
        print(json.dumps(extract(args.extract,args.index,args.name)))
        return 0
    records=json.loads(args.samples.read_text(encoding="utf-8"))
    results=list(run(args.probe,[r for r in records if not args.name or r["name"]==args.name]))
    for row in results:
        print(json.dumps(row))
    return 0 if all(row["accepted"] for row in results) else 2


if __name__=="__main__":
    raise SystemExit(main())
