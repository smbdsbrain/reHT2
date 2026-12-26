"""REF-24. First northbound crossing of Y=900 m by each rival of order 0302 -> 0900.

Only the observed grid at admission goes to the game. Compare disjoint original
and native measurement intervals. No interpolation or time calibration.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

from compare_radio import stable
from compare_race import (ARCHIVE, EDITIONS, HZ, PRIMARY, SERIES, SOURCE, TARGETS,
                          digest, grid_args, inspect, invoke, manifests, measured, ref, require, xai)

NORTH=ref.EVIDENCE/"north-original.json"
Y=900000


def reference(folder,observed):
    files=[folder/"load.pl1", *sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:])),
           folder/"before.pl1"]
    require(len(files)==observed["samples"],"incomplete capture")
    grid=[r["vehicle"] for r in observed["grid"]]
    require(len(set(grid))==len(grid)==5,"ambiguous grid")
    chain=hashlib.sha256()
    previous={}
    pairs={}
    history={vid:[] for vid in grid}
    for file in files:
        require(file.stat().st_size<=7000000,"file too large")
        raw=file.read_bytes()
        chain.update(hashlib.sha256(raw).digest())
        data=xai(raw)
        lead=inspect(data)
        tick=round((lead["duration"]-lead["remaining"])*HZ)
        current={}
        for item in manifests(data,positions=True):
            vid=item["vehicle"]
            if vid not in grid or item.get("cargo")!=26 or (item["source"],item["target"],item["node"])!=(3,9,283):
                continue
            require(vid not in current,"duplicate rival")
            sample=[tick,*[round(x*1000) for x in item["xyz"][:2]]]
            before=previous.get(vid)
            if before and before[2]<Y<=sample[2]:
                require(vid not in pairs and all(300000<p[1]<1000000 for p in (before,sample)),
                        "duplicate or unrelated northbound passage")
                pairs[vid]=[before,sample]
            if vid not in pairs and 300000<sample[1]<1000000 and -500000<sample[2]<Y:
                history[vid].append(sample)
            current[vid]=sample
        previous=current
    require(chain.hexdigest()==observed["chain"] and set(pairs)==set(grid),"missing observation")
    return [dict(vehicle=k,points=pairs[k],south=retreat(history[k])) for k in grid]


def retreat(samples):
    """Greatest southward displacement between two samples, not a path length."""
    peak=None
    pair=[]
    gap=0
    for point in samples:
        if peak is None or point[2]>peak[2]:
            peak=point
        if peak[2]-point[2]>gap:
            pair=[peak,point]
            gap=peak[2]-point[2]
    return pair


def extract():
    original=ref.load(SOURCE)["runs"]
    return dict(reference=digest(SOURCE),hz=HZ,y_mm=Y,runs={
        ed:{s:reference(ARCHIVE/"lab"/f"{ed}-{s}",original[ed][s]) for s in SERIES} for ed in EDITIONS})


def sample_commands(commands,refine):
    # Split accelerator and steering holds at whole seconds for observation.
    # Do not feed reference sample times or positions to the simulation.
    tick=0
    for cmd in commands:
        count,_,keys=cmd.partition(" ")
        if not count.isdigit():
            yield cmd
            tick+=1
            continue
        left=int(count)
        while left:
            n=1 if tick//HZ in refine else min(left,HZ-tick%HZ)
            yield f"{n} {keys}"
            tick+=n
            left-=n


def sample(base,ed,original,combined=None):
    grid=original["grid"]
    args=base+grid_args(grid)
    if combined:
        args+=["--fuel","--radars"]
        control=invoke(args+["--auto-rescue"],ed)
        trace=measured(control,original)
        require(all(v==combined["race"][k] for k,v in trace.items()) and
                control["balance_micro"]==combined["balance_micro"] and
                control["service_spent_micro"]==combined["service_micro"] and
                control["fines_micro"]==combined["fines_micro"],"different integrated race")
        for call in control["road_calls"]:
            args+=["--rescue-at",str(call["tick"])]
    else:
        control=invoke(args,ed)
    def collect(refine):
        text="\n".join(sample_commands(control["commands"],refine))+"\n"
        process=subprocess.run(args+["--player"],input=text.encode(),capture_output=True,timeout=120)
        require(not process.returncode and not process.stderr,"replay failed")
        *frames,receipt=process.stdout.splitlines()
        require(stable(json.loads(receipt))==stable(control),"different replay")
        previous={}
        pairs={}
        history={r["vehicle"]:[] for r in grid}
        for line in frames:
            snap=json.loads(line)
            if snap["tick"]%HZ and snap["tick"]//HZ not in refine:
                continue
            current={}
            for entry,r in zip(grid,snap["race"]["rivals"]):
                if snap["tick"]<r["start"] or r["finish"] or r["retired"]:
                    continue
                require(entry["slot"]==r["slot"] and entry["start"]==r["start"],"wrong participant")
                vid=entry["vehicle"]
                point=[snap["tick"],*[round(x*1000) for x in r["xyz"][:2]]]
                before=previous.get(vid)
                if before and before[2]<Y<=point[2]:
                    require(vid not in pairs,"ambiguous crossing")
                    pairs[vid]=[before,point]
                if vid not in pairs and 300000<point[1]<1000000 and -500000<point[2]<Y:
                    history[vid].append(point)
                current[vid]=point
            previous=current
        require(len(pairs)==5,"missing simulated passage")
        return [dict(vehicle=r["vehicle"],points=pairs[r["vehicle"]],south=retreat(history[r["vehicle"]]))
                for r in grid]
    coarse=collect(set())
    # Obtain exactly adjacent simulation ticks around each detected crossing.
    return collect({r["points"][0][0]//HZ for r in coarse})


def compare(actual,expected):
    require(len(actual)==len(expected)==5 and len({r["vehicle"] for r in actual})==5,
            "incomplete field")
    rows=[]
    for a,b in zip(actual,expected):
        require(a["vehicle"]==b["vehicle"],"wrong association")
        (lo,x0,y0),(hi,x1,y1)=a["points"]
        (start,_,first),(end,_,last)=b["points"]
        require(first<Y<=last and y0<Y<=y1 and 0<start<end and hi-lo==1 and lo>0,
                "invalid bracket")
        if not (475000<x0<525000 and 475000<x1<525000):
            result="other_road"
        elif hi<=start:
            result="early"
        elif lo>=end:
            result="late"
        else:
            result="inside"
        rows.append(dict(vehicle=a["vehicle"],result=result,
                         gap_ticks=max(0,hi-end)-max(0,start+1-hi)))
    return rows


def run(program,goods,stage,joint=None):
    combined=ref.load(joint) if joint else None
    if joint:
        require(combined and combined["programs"][ref.platform_of(program)]==digest(program),
                "different program in joint run")
    known=ref.load(NORTH)
    require(known==extract(),"different F8 source")
    original=ref.load(SOURCE)
    require(digest(goods)==original["goods"],"different table")
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        base=[program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21"]
        groups=results[ed]={}
        for s,location in SERIES.items():
            entry=original["runs"][ed][s]
            path=location/f"pilot-{ed}.json"
            require(digest(path)==entry["evidence"],"changed archive")
            ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(path)["inputs"])
            points=sample(base,ed,entry,combined["results"][ed][s]["full"] if joint else None)
            groups[s]=dict(samples=points,verdict=compare(points,known["runs"][ed][s]))
    return dict(platform=ref.platform_of(program),program=digest(program),
                reference=digest(NORTH),results=results,**({"joint":digest(joint)} if joint else {}))


def validate(report,joint=None):
    require(report.get("joint")==(digest(joint) if joint else None),"different joint control")
    if joint:
        programs=ref.load(joint)["programs"]
        require(report.get("programs")==programs if "programs" in report else
                report["program"]==programs.get(report["platform"]),"different build for joint replay")
    expected=ref.load(NORTH)
    require(report["reference"]==digest(NORTH) and expected["reference"]==digest(SOURCE)
            and expected["hz"]==HZ and expected["y_mm"]==Y,"changed control")
    require(set(report["results"])==set(EDITIONS),"missing edition")
    for ed,groups in report["results"].items():
        require(set(groups)==set(SERIES),"missing series")
        for s,row in groups.items():
            require(row["verdict"]==compare(row["samples"],expected["runs"][ed][s]),"wrong verdict")


def merge(paths,joint=None):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r,joint)
        require(r["results"]==reports[0]["results"],"different outputs")
    return dict(programs={r["platform"]:r["program"] for r in reports},reference=digest(NORTH),
                results=reports[0]["results"],**({"joint":digest(joint)} if joint else {}))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--extract",action="store_true")
    mode.add_argument("--merge",nargs=3,type=Path)
    parser.add_argument("--goods",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--joint",type=Path,help="measure the exact combined run in a merged rescue report")
    parser.add_argument("--strict",action="store_true")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.extract:
        require(not args.joint,"joint is only valid for a native replay")
        result=extract()
    else:
        require(not args.program or args.goods,"missing table")
        result=run(args.program.resolve(),args.goods,args.stage,args.joint) if args.program else merge(args.merge,args.joint)
        validate(result,args.joint)
    args.out.write_bytes((json.dumps(result,indent=1,allow_nan=False)+"\n").encode())
    if not args.extract:
        failed=False
        for ed,groups in result["results"].items():
            for s,row in groups.items():
                checks=row["verdict"]
                print(ed,s,*[(r["vehicle"],r["result"],r["gap_ticks"]) for r in checks])
                failed |= ed==PRIMARY and any(r["result"]!="inside" for r in checks)
        if args.strict and failed:
            raise SystemExit(2)


if __name__=="__main__":
    main()
