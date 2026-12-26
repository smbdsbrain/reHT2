"""TRAFFIC-02. Test a path chosen from the earlier save only, against the next save."""
import argparse
import csv
import json
from pathlib import Path
import subprocess

from compare_market import samples
from compare_traffic_lanes import ACTUAL as LANES, route_verdict, validate as validate_lanes
from compare_race import ARCHIVE, EDITIONS, PRIMARY, SERIES, SOURCE, TARGETS, digest, ref, require
from probe_traffic import CONTROL, destination
from probe_traffic_targets import EVIDENCE, catalogue, selection, validate as targets

ORIGINAL=ref.EVIDENCE/"traffic-paths-original.json"
ACTUAL=ref.EVIDENCE/"traffic-paths-reht2.json"


def adjacent(frames):
    previous={}
    rows=[]
    at=None
    for tick,entities in frames:
        current={}
        for serial,variant,goal,xyz in entities:
            require(serial not in current,"duplicate serial")
            key=(serial,variant,goal)
            current[serial]=(key,xyz)
            if serial in previous and previous[serial][0]==key:
                rows.append([at,tick,*key,*previous[serial][1],*xyz])
        previous=current
        at=tick
    return rows


def extract():
    source=ref.load(SOURCE)
    original=ref.load(CONTROL)
    result={}
    for ed in EDITIONS:
        runs=result[ed]={}
        for name in SERIES:
            raw=[]
            def collect(entities):
                raw.append([(e["_serial"],e["vehicle"],destination(e["_destinations"]),
                             [round(x*1000) for x in e["xyz"]]) for e in entities if e["kind"]==8])
            samples(ARCHIVE/"lab"/f"{ed}-{name}",source["runs"][ed][name],collect,standing=True)
            frames=original["runs"][ed][name]["frames"]
            require(len(frames)==len(raw),"missing source snapshots")
            runs[name]=adjacent([(t,r) for (t,_),r in zip(frames,raw)])
    return dict(targets=digest(EVIDENCE),source=digest(SOURCE),runs=result)


def validate_original(source):
    known=ref.load(EVIDENCE)
    targets(known)
    require(source["targets"]==digest(EVIDENCE) and source["source"]==digest(SOURCE) and
            set(source["runs"])==set(EDITIONS),"changed archive")
    original=ref.load(CONTROL)
    for ed,runs in source["runs"].items():
        require(set(runs)==set(SERIES),"missing run")
        for name,rows in runs.items():
            ticks={t:{(v,g) for v,_,_,g in cars} for t,cars in original["runs"][ed][name]["frames"]}
            valid=set(zip(ticks,list(ticks)[1:]))
            require(len(rows)==known["editions"][ed]["runs"][name]["same"] and
                    len({(r[0],r[2]) for r in rows})==len(rows),"changed pairs")
            for a,b,serial,variant,goal,*coords in rows:
                require((a,b) in valid and serial>=0 and (variant,goal) in ticks[a]&ticks[b] and
                        len(coords)==6 and all(type(x)==int and abs(x)<10**9 for x in coords),"invalid pair")


def request(rows):
    require(0<len(rows)<=1024 and all(len(r)==11 for r in rows),"bad path request")
    lines=[str(len(rows))]
    for *_,goal,x,y,z,u,v,w in rows:
        lines.append(" ".join([str(goal)]+[f"{a/1000:.3f}" for a in (x,y,z,u,v,w)]))
    return ("\n".join(lines)+"\n").encode()


def scan(base,rows,goals):
    r=subprocess.run(base,input=request(rows),capture_output=True,timeout=60)
    require(not r.returncode and not r.stderr,f"path scan failed {r.stderr[:150]}")
    data=json.loads(r.stdout)
    require(data["profile"]=="traffic-path-v1" and data["targets"]==goals and data["links"]==2259 and
            len(data["samples"])==len(rows),"incorrect road selection")
    return data["samples"]


def invalid(base,goals):
    for line in ("0","1025","1 -1 0 0 0 0 0 0","1 0 1 1 1 0 0 0",f"1 {goals[0]} 0 0 1e7 0 0 0",
                 f"1 {goals[0]} 0 0 nan 1 2 3",f"1 {goals[0]} 1 2",f"1 {goals[0]} 0 0 0 1 2 3 extra"):
        r=subprocess.run(base,input=line.encode(),capture_output=True,timeout=10)
        require(r.returncode and r.stderr and not r.stdout,"accepted invalid path")
    require(scan(base,[[0]*4+[goals[0]]+[0,0,500000000,0,0,0]],goals)==[None],"snapped through height")


def score(samples):
    require(samples,"empty sample")
    outside=[]
    misses=[]
    still=0
    for i,value in enumerate(samples):
        if value is None:
            outside.append(i)
            continue
        off,length,link,direction,ahead,miss,links=value
        require(all(type(x)==int for x in value) and 0<=off<=12000 and 0<=ahead<=length<=10**8
                and 0<=link<2259 and direction in (-1,1) and miss>=0 and 1<=links<=20000,"bad projection")
        misses.append(miss)
        still+=ahead==0
        if miss>12000:
            outside.append(i)
    return dict(count=len(samples),within=len(samples)-len(outside),unbound=len(samples)-len(misses),
                stationary=still,median_mm=sorted(misses)[len(misses)//2] if misses else None,
                outside=outside,passed=len(outside)*20<=len(samples))


def run(program,stage):
    source=ref.load(ORIGINAL)
    validate_original(source)
    require(extract()==source,"different saves")
    results={}
    for ed,runs in source["runs"].items():
        root=ARCHIVE/ed/stage/"game"
        nodes,ends,sha=catalogue(root/"ENV")
        known=ref.load(EVIDENCE)["editions"][ed]
        require(sha==known["way"] and selection(nodes,ends)==known["nodes"],"wrong WAY")
        goals=[i for i,*_ in known["nodes"]]
        base=[program,"--traffic-route-scan","--data",root]
        if ed==PRIMARY:
            invalid(base,goals)
        groups=results[ed]={}
        for name,rows in runs.items():
            # A different reachable destination may share early road sections.
            # Score it independently to expose tests with no discriminating power.
            alt=[r[:4]+[goals[(goals.index(r[4])+1)%len(goals)]]+r[5:] for r in rows]
            actual=scan(base,rows,goals)
            control=scan(base,alt,goals)
            groups[name]=dict(samples=actual,control=control,score=score(actual),alternate=score(control))
    return dict(program=digest(program),platform=ref.platform_of(program),reference=digest(ORIGINAL),results=results)


def validate(report):
    source=ref.load(ORIGINAL)
    validate_original(source)
    require(report["reference"]==digest(ORIGINAL) and set(report["results"])==set(EDITIONS),"wrong sample")
    for ed,runs in report["results"].items():
        require(set(runs)==set(SERIES),"missing run")
        for name,group in runs.items():
            require(len(group["samples"])==len(group["control"])==len(source["runs"][ed][name])
                    and group["score"]==score(group["samples"]) and group["alternate"]==score(group["control"]),
                    "changed projection")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"inconsistent path results")
    return dict(programs={r["platform"]:r["program"] for r in reports},
                reference=digest(ORIGINAL),results=reports[0]["results"])


def check_matrix(report):
    traffic=ref.load(ref.EVIDENCE/"traffic-reht2.json")
    require(set(report["programs"])==TARGETS and report["programs"]==traffic["programs"],"different build")
    with (ref.EVIDENCE.parent/"results.tsv").open(encoding="utf-8") as file:
        rows=[r for r in csv.DictReader(file,delimiter="\t") if r["mode"]=="sim" and r["id"]=="TRAFFIC-02"]
    lanes=ref.load(LANES)
    validate_lanes(lanes)
    for ed in report["results"]:
        verdict=route_verdict(report,lanes,ed)
        for target in TARGETS:
            require([r["verdict"] for r in rows if r["edition"]==ed and r["platform"]==target]==[verdict],
                    "stale traffic path matrix")


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    mode=cli.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--extract",action="store_true")
    mode.add_argument("--merge",type=Path,nargs=3)
    mode.add_argument("--audit",type=Path)
    cli.add_argument("--stage",default="lab13")
    cli.add_argument("--out",type=Path)
    cli.add_argument("--matrix",action="store_true")
    cli.add_argument("--strict",action="store_true")
    args=cli.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"wrong output mode or stage")
    if args.extract:
        value=extract()
        validate_original(value)
    else:
        if args.program:
            value=run(args.program.resolve(),args.stage)
        else:
            value=ref.load(args.audit) if args.audit else merge(args.merge)
        validate(value)
        if args.matrix:
            check_matrix(value)
    if args.out:
        args.out.write_bytes((json.dumps(value,separators=(",",":"),allow_nan=False)+"\n").encode())
    failed=False
    for edition,runs in value.get("results",{}).items():
        for key,row in runs.items():
            s=row["score"]
            print(edition,key,s["within"],"/",s["count"],"alternate",row["alternate"]["within"],
                  "unbound",s["unbound"],"median mm",s["median_mm"])
            failed |= edition==PRIMARY and not s["passed"]
    if args.strict and failed:
        raise SystemExit(2)
