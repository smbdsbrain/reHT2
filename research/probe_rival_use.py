"""RIVAL-07. Link rival ANM counters to the corresponding XAI positions in the F8 archive."""
import argparse
import json
import math
from pathlib import Path
import struct

from compare_activity import CONTROL
from compare_rejoin import (ARCHIVE, EDITIONS, PLAYER, ROADS, SERIES, SOURCE, cab, digest,
                            ref, reference, require)
from reference.waybill import anm


def vehicles(data):
    # Narrow profile of the first 32 records. Later objects can have
    # variable length labels, so the stride must not be used beyond it.
    marker=struct.pack("<II",100000,3)
    require(data.count(marker)==1,"unknown ANM prefix")
    base=data.index(marker)
    require(base+32*315<=len(data),"truncated ANM prefix")
    for i in range(32):
        p=base+315*i
        number,kind=struct.unpack_from("<II",data,p)
        size,paint,index=struct.unpack_from("<III",data,p+11)
        require((number,kind,size,index)==(100000+i,3,300,i),"wrong ANM record")
        point=struct.unpack_from("<3f",data,p+299)
        use=struct.unpack_from("<8f",data,p+227)
        yield i,paint,point,use


def match(cars,code,point):
    options=[(i,math.dist(xyz,point),use) for i,paint,xyz,use in cars if code==paint]
    close=[r for r in options if r[1]<=10.]
    require(len(close)==1,"missing or ambiguous rival")
    index,gap,values=close[0]
    distance,engine,fuel,tyres,brakes,*rest=values
    require(0<=distance<=100000 and all(0<=x<=1 for x in values[1:]),"invalid rival gauges")
    return [index,round(gap*1000),round(distance*1000),*[round(1e6*x) for x in (fuel,tyres,brakes)]]


def sample(folder,entry,roads,variants):
    codes={r["vehicle"]:r["slot"]+1000*variants[r["vehicle"]][2] for r in entry["grid"]}
    rows=[]

    def observe(tick,current,ids,raw):
        cars=list(vehicles(anm(raw)))
        for vid in ids:
            if vid==PLAYER:
                continue
            r=current[vid]
            physical=cab(r["_flags"],r["_standing"])
            point=physical[:3] if physical else r["xyz"]
            rows.append([tick,vid,*match(cars,codes[vid],point)])

    reference(folder,entry,roads,observe_save=observe)
    return rows


def extract():
    original,roads=ref.load(SOURCE),ref.load(ROADS)
    variants=ref.load(ref.ROOT/"coverage/inventory.json")["kb"]["evehicles"]
    return {ed:{name:sample(ARCHIVE/"lab"/f"{ed}-{name}",original["runs"][ed][name],
                             roads["runs"][ed][name],variants) for name in SERIES} for ed in EDITIONS}


def summary(rows,states):
    require(len(rows)==len(states)>0,"missing counters")
    latest={}
    slots={}
    rewinds=[]
    hidden=[]
    for row,(t,v,active,_,_) in zip(rows,states):
        tick,vid,index,gap,distance,fuel,tyres,brakes=row
        require((tick,vid)==(t,v) and slots.setdefault(vid,index)==index and
                0<=index<32 and 0<=gap<=10000 and 0<=distance<=100000000 and
                all(0<=x<=1000000 for x in (fuel,tyres,brakes)),"invalid join")
        if vid in latest:
            before,was,last=latest[vid]
            require(tick>before,"time reversed")
            if distance<last:
                rewinds.append([vid,before,tick,last,distance])
            if not (active or was) and distance!=last:
                hidden.append([vid,before,tick,last,distance])
        latest[vid]=tick,active,distance
    require(len(set(slots.values()))==len(slots)==5,"duplicate car index")
    return dict(total=len(rows),full=sum(row[5]==1000000 for row in rows),
                gap_mm=max(row[3] for row in rows),positive=sum(row[4]>0 for row in rows),
                last_mm=[[k,v[2]] for k,v in sorted(latest.items())],rewinds=rewinds,hidden=hidden)


def summaries(runs):
    states=ref.load(CONTROL)["runs"]
    require(set(runs)==set(EDITIONS) and all(set(r)==set(SERIES) for r in runs.values()),"missing run")
    return {ed:{name:summary(rows,states[ed][name]) for name,rows in groups.items()}
            for ed,groups in runs.items()}


def validate(report):
    require(report["reference"]==digest(CONTROL) and report["summary"]==summaries(report["runs"]),
            "invalid rival counters")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out",type=Path)
    mode.add_argument("--audit",type=Path)
    args=parser.parse_args()
    if args.audit:
        report=ref.load(args.audit)
    else:
        runs=extract()
        report=dict(reference=digest(CONTROL),runs=runs,summary=summaries(runs))
    validate(report)
    if args.out:
        args.out.write_bytes((json.dumps(report,separators=(",",":"))+"\n").encode())
    for ed,groups in report["summary"].items():
        for name,summary_row in groups.items():
            print(ed,name,summary_row)


if __name__=="__main__":
    main()
