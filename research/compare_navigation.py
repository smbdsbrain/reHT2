"""REF-35. Remaining road cost from the pose alone, plus a separate driving regression."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import struct
import subprocess

from compare_radio import fingerprint, stable
from compare_race import (ARCHIVE, EDITIONS, HZ, PRIMARY, SERIES, SOURCE, TARGETS,
                          digest, grid_args, inspect, invoke, manifests, measured, ref, require, xai)

CONTROL=ref.EVIDENCE/"navigation-original.json"
PLAYER=64
TOLERANCE=2000
PERCENT=95
# Fixed A/B probes: adjacent carriageways, southern turn and a point clear of the world.
PROBES=[(348,720.246,5),(352,720.246,5),(550,-553,60),(0,0,9999)]


def decode(actor,goals,header,state):
    """Read only the measured order's two destination types. Preserve the unknown flag."""
    require(len(header)==16 and len(state)==9 and len(goals)>=12,"short route record")
    node,road,at=struct.unpack("<iid",header)
    metres,flag=struct.unpack("<dB",state)
    require(node==-1 and road>=0 and 0<=at<=1 and -1e9<=metres<=0 and flag<=1,
            "invalid route state")
    tag,size,count=struct.unpack("<4sII",goals[:12])
    require(tag==b"DSST" and len(goals)==8+size==12+36*count,"invalid destination list")
    require((count==0 and flag==0) if actor==PLAYER else count in (1,2),"unexpected list")
    targets={}
    for _,junction,edge,portion,_,_,_,key in struct.iter_unpack("<iiidiiii",goals[12:]):
        require(key in (1,2) and key not in targets and 0<=portion<=1,"bad waypoint")
        if key==1:
            require((junction,edge,portion)==(664,-1,0),"unexpected main destination")
        else:
            require(junction==-1 and edge>=0,"unexpected extra destination")
        targets[key]=edge
    require(not count or 1 in targets,"missing main destination")
    return [actor,round(-metres*1000),road,flag,targets.get(2,-1)]


def reference(folder,entry):
    files=[folder/"load.pl1",*sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:])),
           folder/"before.pl1"]
    grid=entry["grid"]
    require(len(files)==entry["samples"] and len({r["vehicle"] for r in grid}|{PLAYER})==6,
            "incomplete capture")
    chain=hashlib.sha256()
    rows=[]
    points=[]
    for f in files:
        require(f.stat().st_size<=7000000,"file too large")
        raw=f.read_bytes()
        chain.update(hashlib.sha256(raw).digest())
        data=xai(raw)
        lead=inspect(data)
        tick=round((lead["duration"]-lead["remaining"])*HZ)
        require(not rows or tick>rows[-1][0],"unordered saves")
        active=[PLAYER]+[r["vehicle"] for r in grid if r["start"]<=tick<=r["last_active"]]
        current={}
        for r in manifests(data,positions=True,routing=True):
            if (r["cargo"],r["source"],r["target"],r["node"])!=(26,3,9,283):
                continue
            actor=r["vehicle"]
            require(actor not in current,"duplicate participant")
            current[actor]=r
        require(set(active)==set(current),"changed participation")
        for actor in active:
            rows.append([tick,*decode(actor,*current[actor]["_routing"])])
            points.append(current[actor]["xyz"])
    require(chain.hexdigest()==entry["chain"],"wrong F8 chain")
    return dict(rows=rows,pose_sha256=fingerprint(points),targets=targets(rows)),points


def targets(rows):
    player={}
    flags=0
    extra=[]
    for tick,actor,_,road,flag,edge in rows:
        if actor==PLAYER:
            player[tick]=road
        flags+=flag
        if edge>=0:
            extra.append([tick,actor,edge==player[tick],flag])
    return dict(flags=flags,secondary=len(extra),same_edge=sum(x[2] for x in extra),
                with_flag=sum(x[3] for x in extra))


def extract():
    original=ref.load(SOURCE)["runs"]
    evidence=dict(reference=digest(SOURCE),hz=HZ,runs={})
    positions={}
    for ed in EDITIONS:
        runs=evidence["runs"][ed]={}
        for s in SERIES:
            runs[s],positions[ed,s]=reference(ARCHIVE/"lab"/f"{ed}-{s}",original[ed][s])
    return evidence,positions


def scan(program,root,xyz):
    require(0<len(xyz)<=1024,"invalid batch")
    text=str(len(xyz))+"\n"+"\n".join(" ".join(map(str,p)) for p in xyz)+"\n"
    command=[program,"--route-scan","0900","--data",root]
    process=subprocess.run(command,input=text.encode(),capture_output=True,timeout=60)
    require(not process.returncode and not process.stderr,"route scan failed")
    reply=json.loads(process.stdout)
    require(reply["profile"]=="navigation-v1" and len(reply["samples"])==len(xyz),"incomplete scan")
    return reply["samples"]


def check_lanes(probes):
    south,north,turn,missing=probes
    require(missing is None and all(x and not x["direct"] and x["offset_mm"]==0 and
            x["remaining_mm"]==x["cost_mm"] for x in (south,north,turn)),"bad lane projection")
    require(south["exit"]==[348,700,5] and south["next"][1]<700 and
            north["exit"]==[352,735,5] and north["next"][1]>735 and
            turn["exit"]==[550,-553,60] and turn["next"]==[551,-500,60] and
            south["cost_mm"]>turn["cost_mm"]>north["cost_mm"] and
            south["cost_mm"]-north["cost_mm"]>3000000,"wrong way or lane shortcut")


def compare(observed,scores):
    rows=observed["rows"]
    require(rows and len(rows)==len(scores),"incomplete sample")
    failures=[]
    player={}
    same=pairs=0
    for (tick,actor,expected,*_),actual in zip(rows,scores):
        require(actual is None or type(actual) is int and actual>=0,"invalid cost")
        error=actual-expected if actual is not None else None
        if error is None or abs(error)>TOLERANCE:
            failures.append([actor,tick,error])
        if actor==PLAYER:
            require(tick not in player,"duplicate human")
            player[tick]=expected,actual
        else:
            target,game=player[tick]
            pairs+=1
            if actual is not None and game is not None and (expected<=target)==(actual<=game):
                same+=1
    passed=len(rows)-len(failures)
    return dict(total=len(rows),within=passed,outliers=failures,met=100*passed>=PERCENT*len(rows),
                ordered=same,pairs=pairs)


def experiment(base,ed,entry):
    """No poses after entry and no original road numbers are available to either game run."""
    args=base+grid_args(entry["grid"])+["--auto-rescue","--radars"]
    old=invoke(args,ed)
    new=invoke(args+["--navigation"],ed)
    before=measured(old,entry)
    after=measured(new,entry)
    receipt=new.pop("navigation")
    require(stable(old)==stable(new) and old["commands"]==new["commands"] and
            old["trajectory"]==new["trajectory"],"navigation changed world, controls or payment")
    a,b=old["standings"],new["standings"]
    require(len(a)==len(b) and all(x[:1]+x[2:]==y[:1]+y[2:] for x,y in zip(a,b)),
            "changed progress, damage or sampling")
    return dict(arrival=receipt,controls=fingerprint(old["commands"]),balance_micro=new["balance_micro"],
                tick=after["tick"],rank=after["rank"],finish=after["finish"],
                baseline=before["standings_sha256"],experiment=after["standings_sha256"],
                ranks=["".join(str(s[1]) for s in items) for items in (a,b)])


def changes(trial,control):
    race=control["race"]
    end=trial["arrival"]
    require(end and end["direct"] and 0<end["remaining_mm"]<10000 and
            end["exit"]==end["next"]==[2377.5,-550,210],"incorrect final guidance")
    require(all(trial[k]==race[k] for k in ("finish","tick","rank")) and
            all(trial[k]==control[k] for k in ("balance_micro","controls")) and
            trial["baseline"]==race["standings_sha256"],"different integrated race")
    times=[1,*range(600,trial["tick"],600),trial["tick"]]
    a,b=trial["ranks"]
    require(len(a)==len(b)==len(times) and set(a+b)<=set("123456") and
            a[-1]==b[-1]==str(trial["rank"]) and
            (a==b)==(trial["baseline"]==trial["experiment"]),"invalid standings")
    return [[t,int(x),int(y)] for t,x,y in zip(times,a,b) if x!=y]


def run(program,goods,stage,combined):
    known,points=extract()
    require(known==ref.load(CONTROL),"different saves")
    original=ref.load(SOURCE)
    require(digest(goods)==original["goods"],"wrong table")
    joint=ref.load(combined)
    require(joint["programs"][ref.platform_of(program)]==digest(program),"different integrated build")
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
            observed=known["runs"][ed][s]
            answers=scan(program,root,points[ed,s]+PROBES)
            samples,probes=answers[:-len(PROBES)],answers[-len(PROBES):]
            check_lanes(probes)
            scores=[a["remaining_mm"] if a else None for a in samples]
            outliers=compare(observed,scores)
            bad={(t,v) for v,t,_ in outliers["outliers"]}
            # Keep the specific poses for outliers, away from the raw save files.
            poses=[[r[1],r[0],*[round(v*1000) for v in p]] for r,p in zip(observed["rows"],points[ed,s])
                   if tuple(r[:2]) in bad]
            drive=experiment(base,ed,entry)
            groups[s]=dict(scores=scores,verdict=outliers,poses_mm=poses,probes=probes,drive=drive,
                           changed=changes(drive,joint["results"][ed][s]["full"]))
    return dict(platform=ref.platform_of(program),program=digest(program),
                reference=digest(CONTROL),joint=digest(combined),results=results)


def validate(report,combined):
    known=ref.load(CONTROL)
    joint=ref.load(combined)
    require(report["joint"]==digest(combined) and report["reference"]==digest(CONTROL) and
            known["reference"]==digest(SOURCE) and known["hz"]==HZ,"changed evidence")
    programs=joint["programs"]
    require(report["programs"]==programs and set(programs)==TARGETS if "programs" in report else
            report["program"]==programs[report["platform"]],"different executable")
    require(set(report["results"])==set(EDITIONS),"missing edition")
    for ed,groups in report["results"].items():
        require(set(groups)==set(SERIES),"missing run")
        for s,row in groups.items():
            source=known["runs"][ed][s]
            require(source["targets"]==targets(source["rows"]),"changed waypoint count")
            check_lanes(row["probes"])
            verdict=compare(source,row["scores"])
            require(verdict==row["verdict"] and [p[:2] for p in row["poses_mm"]]==
                    [v[:2] for v in verdict["outliers"]],"wrong distance result")
            require(changes(row["drive"],joint["results"][ed][s]["full"])==row["changed"],
                    "wrong rank comparison")


def verify_matrix(report,tsv):
    with tsv.open(encoding="utf-8") as file:
        rows=[r for r in csv.DictReader(file,delimiter="\t") if r["id"]=="REF-35" and r["mode"]=="sim"]
    require("programs" in report and len(rows)==len(TARGETS)*len(EDITIONS),"missing REF-35 results")
    have={(r["edition"],r["platform"]):r["verdict"] for r in rows}
    for ed,groups in report["results"].items():
        status="match" if all(r["verdict"]["met"] for r in groups.values()) else "different"
        for platform in TARGETS:
            require(have.get((ed,platform))==status,f"stale REF-35 {ed} {platform}")


def merge(paths,combined):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r,combined)
        require(r["results"]==reports[0]["results"],"different simulation")
    return dict(programs={r["platform"]:r["program"] for r in reports},reference=digest(CONTROL),
                joint=digest(combined),results=reports[0]["results"])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--extract",action="store_true")
    mode.add_argument("--merge",nargs=3,type=Path)
    mode.add_argument("--audit",type=Path)
    parser.add_argument("--goods",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--joint",type=Path,default=ref.EVIDENCE/"rescue-reht2.json")
    parser.add_argument("--matrix",action="store_true",help="verify the six REF-35 sim rows")
    parser.add_argument("--strict",action="store_true")
    parser.add_argument("--out",type=Path)
    args=parser.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"bad stage or output mode")
    if args.extract:
        require(not args.matrix and not args.strict,"no native result to verify")
        result=extract()[0]
    else:
        if args.program:
            require(args.goods,"missing table")
            result=run(args.program.resolve(),args.goods,args.stage,args.joint)
        else:
            result=ref.load(args.audit) if args.audit else merge(args.merge,args.joint)
        validate(result,args.joint)
        if args.matrix:
            verify_matrix(result,ref.EVIDENCE.parent/"results.tsv")
    if args.out:
        args.out.write_bytes((json.dumps(result,allow_nan=False,separators=(",",":"))+"\n").encode())
    if not args.extract:
        failed=False
        for ed,groups in result["results"].items():
            for s,row in groups.items():
                v=row["verdict"]
                print(ed,s,v["within"],"/",v["total"],"pairs",v["ordered"],"/",v["pairs"],
                      "misses",v["outliers"],"rank changes",row["changed"])
                failed |= ed==PRIMARY and not v["met"]
        if args.strict and failed:
            raise SystemExit(2)


if __name__=="__main__":
    main()
