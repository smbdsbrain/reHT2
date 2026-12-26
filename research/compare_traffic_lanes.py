"""TRAFFIC-02. Predict the default road lane without sending the physical cab pose."""
import argparse
import csv
import json
import math
import subprocess
from pathlib import Path
from statistics import median

from compare_market import samples
from compare_race import ARCHIVE, EDITIONS, PRIMARY, SERIES, SOURCE, TARGETS, digest, ref, require
from compare_radio import fingerprint
from compare_rejoin import matrix, pose_from_matrix
from probe_traffic import CONTROL, destination, validate as census
from probe_traffic_targets import EVIDENCE, catalogue, selection, validate as targets

ORIGINAL=ref.EVIDENCE/"traffic-lanes-original.json"
ACTUAL=ref.EVIDENCE/"traffic-lanes-reht2.json"


def extract():
    original=ref.load(CONTROL)
    source=ref.load(SOURCE)
    runs={}
    for ed in EDITIONS:
        runs[ed]={}
        for name in SERIES:
            known=original["runs"][ed][name]
            frames=[]
            pairs=[]
            def collect(entities):
                rows=[]
                eye=pose_from_matrix(matrix(entities[0]["_standing"]))
                for car in entities:
                    if car["kind"]==8 and car["flags"]&1:
                        cab=pose_from_matrix(matrix(car["_standing"]))
                        pairs.append(eye+cab)
                        rows.append([car["vehicle"],destination(car["_destinations"]),
                                     *[round(x*1000) for x in (*car["xyz"],*cab[:3])],round(cab[3]*1e6)])
                frames.append(rows)
            samples(ARCHIVE/"lab"/f"{ed}-{name}",source["runs"][ed][name],collect,standing=True)
            require(len(known["frames"])==len(frames) and known["poses"]==fingerprint(pairs),"changed poses")
            runs[ed][name]=[[t,*row] for (t,_),frame in zip(known["frames"],frames) for row in frame]
    return dict(census=digest(CONTROL),targets=digest(EVIDENCE),runs=runs)


def validate_original(source):
    known=ref.load(CONTROL)
    census(known)
    targets(ref.load(EVIDENCE))
    require(source["census"]==digest(CONTROL) and source["targets"]==digest(EVIDENCE)
            and set(source["runs"])==set(EDITIONS),"changed source")
    for ed,runs in source["runs"].items():
        require(set(runs)==set(SERIES),"missing run")
        for name,rows in runs.items():
            wanted=[[t,v,g] for t,cars in known["runs"][ed][name]["frames"] for v,_,s,g in cars if s is not None]
            require([r[:3] for r in rows]==wanted and rows,"missing active car")
            for r in rows:
                require(len(r)==10 and all(type(x)==int and abs(x)<10**9 for x in r)
                        and math.dist(r[3:6],r[6:9])<20000 and abs(r[-1])<=3141593,"bad coordinates")


def request(rows):
    require(0<len(rows)<=1024,"bad lane count")
    lines=[str(len(rows))]
    for row in rows:
        goal,x,y,z=row[2:6]
        lines.append(f"{goal} {x/1000:.3f} {y/1000:.3f} {z/1000:.3f}")
    return ("\n".join(lines)+"\n").encode()


def score(rows,values):
    require(len(rows)==len(values)>0,"incomplete scan")
    errors=[]
    control=[]
    opposite=[]
    for i,(r,result) in enumerate(zip(rows,values)):
        if result is None:
            errors.append(None)
            control.append(None)
            continue
        link,direction,width,flags,x,y,z,yaw=result
        require(all(type(k)==int for k in result) and 0<=link<2259 and direction in (-1,1)
                and 0<width<100000 and flags>=0 and abs(yaw)<=3141593 and
                math.dist((x,y,z),r[3:6])<=22000,"invalid pose")
        # Score the actual horizontal error. Preserve wrong-way bindings as misses
        # when the prediction falls on the opposite side of the road.
        u,v=r[6:8]
        errors.append(round(math.hypot(u-x,v-y)))
        if math.cos((r[-1]-yaw)/1e6)<0:
            opposite.append(i)
        old=0 if width<8000 and flags&12 else min(3200,width*.25)
        control.append(round(math.hypot(u-r[3]-old*math.sin(yaw/1e6),v-r[4]+old*math.cos(yaw/1e6))))
    def measures(vals):
        measured=[x for x in vals if x is not None]
        within=sum(x<=2000 for x in measured)
        return dict(mm=vals,within=within,median_mm=median(measured) if measured else None,
                    passed=within*5>=len(vals)*4)
    return dict(count=len(rows),unbound=errors.count(None),opposite=opposite,
                lane=measures(errors),quarter=measures(control))


def run(program,stage):
    source=ref.load(ORIGINAL)
    validate_original(source)
    require(source==extract(),"different archive")
    output={}
    for ed,runs in source["runs"].items():
        root=ARCHIVE/ed/stage/"game"
        nodes,ends,sha=catalogue(root/"ENV")
        known=ref.load(EVIDENCE)["editions"][ed]
        require(sha==known["way"] and selection(nodes,ends)==known["nodes"],"wrong WAY")
        base=[program,"--traffic-lane-scan","--data",root]
        if ed==PRIMARY:
            for line in ("0","1025","1 0 1 1 1","1 68 0 1 nan","1 68 1 2","1 68 1 2 3 extra"):
                reply=subprocess.run(base,input=line.encode(),capture_output=True,timeout=10)
                require(reply.returncode and reply.stderr and not reply.stdout,"invalid input accepted")
        output[ed]={}
        for name,rows in runs.items():
            reply=subprocess.run(base,input=request(rows),capture_output=True,timeout=30)
            require(not reply.returncode and not reply.stderr,"lane scan failed")
            data=json.loads(reply.stdout)
            require(data["profile"]=="traffic-lane-v1" and data["links"]==2259 and
                    data["targets"]==[i for i,*_ in known["nodes"]],"changed network")
            values=data["samples"]
            output[ed][name]=dict(samples=values,score=score(rows,values))
    return dict(program=digest(program),platform=ref.platform_of(program),reference=digest(ORIGINAL),results=output)


def validate(report):
    source=ref.load(ORIGINAL)
    validate_original(source)
    require(report["reference"]==digest(ORIGINAL) and set(report["results"])==set(EDITIONS),"wrong archive")
    for ed,runs in report["results"].items():
        require(set(runs)==set(SERIES),"missing run")
        for name,row in runs.items():
            require(row["score"]==score(source["runs"][ed][name],row["samples"]),"changed lane result")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for report in reports:
        validate(report)
        require(report["results"]==reports[0]["results"],"inconsistent lanes")
    return dict(programs={r["platform"]:r["program"] for r in reports},
                reference=digest(ORIGINAL),results=reports[0]["results"])


def route_verdict(routes,lanes,ed):
    require(routes["programs"]==lanes["programs"],"different route build")
    accepted=all(group["score"]["passed"] for group in routes["results"][ed].values())
    lateral=all(group["score"]["lane"]["passed"] for group in lanes["results"][ed].values())
    return "internal" if accepted and lateral else "different"


def check_matrix(report):
    traffic=ref.load(ref.EVIDENCE/"traffic-reht2.json")
    routes=ref.load(ref.EVIDENCE/"traffic-paths-reht2.json")
    require(set(report["programs"])==TARGETS and report["programs"]==traffic["programs"],"different build")
    with (ref.EVIDENCE.parent/"results.tsv").open(encoding="utf-8") as file:
        rows=[r for r in csv.DictReader(file,delimiter="\t") if r["mode"]=="sim" and r["id"] in {"TRAFFIC-02","TRAFFIC-05"}]
    for ed in EDITIONS:
        for target in TARGETS:
            for key,expected in [("TRAFFIC-02",route_verdict(routes,report,ed)),("TRAFFIC-05","internal")]:
                require([r["verdict"] for r in rows if r["edition"]==ed and r["platform"]==target and
                         r["id"]==key]==[expected],"stale traffic lane matrix")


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
            print(edition,key,s["lane"]["within"],"/",s["count"],"quarter",s["quarter"]["within"],
                  "unbound",s["unbound"],"opposite",s["opposite"],"median mm",s["lane"]["median_mm"])
            failed |= edition==PRIMARY and not s["lane"]["passed"]
    if args.strict and failed:
        raise SystemExit(2)
