"""Offline steering and receiving-area checks. Feed small batches to test_steering."""
import argparse
import json
import math
from pathlib import Path
import subprocess

from ref_inputs import digest, require
from ref_compare import platform_of
from ref_freight import identity, read, snapshot
from ref_pilot import LAB, EDITIONS
from reference.dock_lab_plan import SWEEPS, VALIDATION
from tolerances import HUD_DELAY, score


def angle(x):
    return math.remainder(x,2*math.pi)


def legs(events):
    held=set()
    rows=[]
    for t,kind,*args in events:
        if kind=="pose":
            _,x,y,_,h,v,*_=args
            rows.append((t,x,y,h,v,int("Left" in held)-int("Right" in held)))
        if kind=="+":
            held.add(args[0])
        if kind=="-":
            held.remove(args[0])
        if kind=="paused":
            require(not held and rows,"unreleased keys or no movement")
            yield rows
            rows=[]
    require(not rows and not held,"incomplete trip")


def windows(events, rejected):
    # Warm the steering rack with its actual input history. At the start
    # of each non-overlapping scoring interval reset only the local frame.
    for leg in legs(events):
        for j in range(24,len(leg)-18,18):
            rows=leg[j-24:j+19]
            t,x,y,h,_,_=rows[24]
            if not .90<=rows[-1][0]-t<=1.1 or any(
                    not .025<b[0]-a[0]<.15 for a,b in zip(rows,rows[1:])):
                rejected["timing"]+=1
                continue
            if any(math.dist(a[1:3],b[1:3])<.01 for a,b in zip(rows,rows[3:])):
                rejected["stationary"]+=1
                continue
            if not all(5<=v<=26 for _,_,_,_,v,_ in rows):
                rejected["speed"]+=1
                continue
            warm=round((t-rows[0][0])*120)
            commands=[]
            for a,b in zip(rows,rows[1:]):
                ticks=round((b[0]-rows[0][0])*120)-len(commands)
                # The state directly BEFORE the next pose has the key
                # combination applied between the two observations.
                commands.extend([(a[4]/120,b[-1])]*ticks)
            dx,dy=rows[-1][1]-x,rows[-1][2]-y
            yield warm,commands,dy*math.cos(h)-dx*math.sin(h),angle(rows[-1][3]-h)


def batch(program, mode, lines):
    res=subprocess.run([program,mode],input="\n".join(lines)+"\n",capture_output=True,text=True,
                       check=True,timeout=60)
    return res.stdout.splitlines()


def replay_line(case):
    warm,commands,_,_=case
    return f"{len(commands)} {warm} "+" ".join(f"{d:.8f} {k}" for d,k in commands)


def steering(program, folder, report):
    path=folder/"control"
    require(digest(path)==report["route"]["sha256"],"different control log")
    events=[json.loads(line) for line in path.read_text().splitlines()]
    rejected=dict(timing=0,stationary=0,speed=0)
    cases=list(windows(events,rejected))
    require(len(cases)>=500,"too few steering windows")
    lines=[replay_line(case) for case in cases]
    answers=batch(program,"replay",lines)
    require(len(answers)==len(cases),"incomplete batch")
    heading,lateral=[],[]
    for (_,_,y,h),row in zip(cases,answers):
        _,py,ph=map(float,row.split())
        heading.append(angle(ph-h))
        lateral.append(py-y)
    worst=max(range(len(cases)),key=lambda i: abs(lateral[i]))
    warm,keys,y,h=cases[worst]
    return dict(control=digest(path),excluded=rejected,heading=score(heading,"heading"),lateral=score(lateral,"lateral"),
                worst=dict(index=worst,left=sum(k==1 for _,k in keys[warm:]),
                           right=sum(k==-1 for _,k in keys[warm:]),ticks=len(keys)-warm,
                           original_y=round(y,6),replay_y=round(y+lateral[worst],6),
                           original_yaw=round(h,6),replay_yaw=round(h+heading[worst],6)),
                straight_heading=score([h for _,_,_,h in cases],"heading")["mae"],
                straight_lateral=score([y for _,_,y,_ in cases],"lateral")["mae"])


def dock_cases(folder,ed,record, fresh=False):
    require(identity(folder,ed)["binaries"]==record["inputs"],"different dock binary")
    source=record["saves"]["before"] if fresh else snapshot(LAB.parent/"road"/ed/"before.pl1")
    plan=VALIDATION if fresh else SWEEPS
    require(source["target"]==9 and source["count"]==1 and source["cargo"]==26,"wrong order")
    files=sorted(folder.glob("entry*.json"))
    require(len(files)==len(plan),"missing entries")
    for f,target in zip(files,plan):
        data=read(f)
        end=snapshot(f.with_suffix(".pl1"))
        rows=data["rows"]
        require(data["edition"]==ed and data["origin"]==source["sha256"]
                and data["end"]==end["sha256"] and (data["lane"],data["stop"])==target,
                "different final approach")
        require(len(rows)>50 and rows[0][6]>0 and
                all(0<b[0]-a[0]<.3 for a,b in zip(rows,rows[1:])),"bad sampling")
        paid=not end["count"]
        delta=end["cash"]-source["cash"]
        require((delta>0 if paid else delta==0) and (rows[-1][6]==0)==paid,"ambiguous transaction")
        zero=next((i for i,r in enumerate(rows) if r[6]==0),None)
        require((zero is not None)==paid,"inconsistent HUD")
        # Translate both cameras to road height with their stationary
        # measurement on this level apron. No compensation in XY.
        samples=[[r[0],r[1],r[2],r[3]-rows[0][3]+210] for r in rows]
        yield samples,zero,dict(id=("fresh-" if fresh else "")+f.stem,source=digest(f),save=end["sha256"],
                                credit=round(delta*100),aim_m=list(target))


def approaches(program,area,cases):
    lines=[" ".join(map(str,area["centre"]+area["axis"]+area["extent"]))]
    for rows,_,_ in cases:
        lines.append(str(len(rows))+" "+" ".join(str(x) for r in rows for x in r[1:]))
    answers=batch(program,"entries",lines)
    require(len(answers)==len(cases),"missing gate outputs")
    outputs=[]
    for (rows,zero,detail),line in zip(cases,answers):
        i=int(line)
        require(-1<=i<len(rows),"wrong boundary index")
        paid=zero is not None
        delay=rows[zero][0]-rows[i][0] if paid and i>=0 else None
        match=(i>=0)==paid and (delay is None or -.15<=delay<=HUD_DELAY)
        outputs.append(dict(**detail,paid=paid,entered=i>=0,accepted=match,
                            delta_ms=None if delay is None else round(delay*1000),
                            stop_xy=[round(x,4) for x in rows[-1][1:3]],
                            entry_xy=None if i<0 else [round(x,4) for x in rows[i][1:3]]))
    return outputs


def gate_case(folder):
    gate=folder/"gate.json"
    data=read(gate)
    rows=[[r["t"],*r["pose"][:2],210.] for r in data]
    zero=next((i for i,r in enumerate(data) if r["remaining"]==0),None)
    require(zero and data[-1]["remaining"]==0,"missing receipt")
    return rows,zero,dict(id="delivery",source=digest(gate))


def merge(reports,comparison,rides):
    probes={}
    results=reports[0]["results"]
    require(set(results)==set(EDITIONS),"missing original")
    for run in reports:
        target=run["platform"]
        require(target not in probes and comparison==run["comparison"] and results==run["results"],
                "duplicate, stale or inconsistent report for "+target)
        probes[target]=run["probe"]
    require(set(probes)==set(rides["binaries"])=={"win32","win64","linux64"},"wrong platforms")
    return dict(probes=probes,comparison=comparison,results=results)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    action=parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--probe",type=Path,help="test_steering executable")
    action.add_argument("--merge",nargs=3,type=Path,help="compare three road-check outputs")
    parser.add_argument("--report",required=True,type=Path,help="compare_pilot output")
    parser.add_argument("--evidence",required=True,type=Path)
    parser.add_argument("--route",help="original label if sessions.json unavailable")
    parser.add_argument("--dock",default="dmap01")
    parser.add_argument("--fresh-dock",help="additional checks from the current route")
    parser.add_argument("--out",required=True,type=Path)
    args=parser.parse_args()
    reports=read(args.report)
    for ed in EDITIONS:
        require(reports["results"][ed]["reference"]==digest(args.evidence/f"pilot-{ed}.json"),"stale trip")
    if args.merge:
        out=merge([read(path) for path in args.merge],digest(args.report),reports)
        args.out.write_bytes((json.dumps(out,indent=1)+"\n").encode())
        return 0 if all(value["accepted"] for value in out["results"].values()) else 2
    labels=dict.fromkeys(EDITIONS,args.route) if args.route else read(args.evidence/"sessions.json")
    out=dict(platform=platform_of(args.probe),probe=digest(args.probe),comparison=digest(args.report),results={})
    success=True
    for ed in EDITIONS:
        require(labels[ed].isalnum() and (not args.dock or args.dock.isalnum()),"bad label")
        folder=LAB/(ed+"-"+labels[ed])
        p=args.evidence/f"pilot-{ed}.json"
        data=read(p)
        report=reports["results"][ed]
        require(report["reference"]==digest(p) and data["edition"]==ed,"wrong evidence")
        require(digest(folder/"gate.json")==data["gate"]["sha256"],"different gate")
        motion=steering(args.probe,folder,data)
        cases=[gate_case(folder)]
        if args.dock:
            cases.extend(dock_cases(LAB/(ed+"-"+args.dock),ed,data))
        if args.fresh_dock:
            require(args.fresh_dock.isalnum(),"bad dock session")
            cases.extend(dock_cases(LAB/(ed+"-"+args.fresh_dock),ed,data,True))
        gates=approaches(args.probe,report["way"]["motion"]["warehouse"],cases)
        accepted=(all(r["accepted"] for r in gates)
                  and all(motion[k]["accepted"] and motion[k]["mae"]<motion["straight_"+k]
                          for k in ("lateral","heading")))
        success &= accepted
        print(ed, motion, "gate misses", [r["id"] for r in gates if not r["accepted"]])
        out["results"][ed]=dict(steering=motion,gates=gates,accepted=accepted)
    args.out.write_bytes((json.dumps(out,indent=1)+"\n").encode())
    return 0 if success else 2


if __name__=="__main__":
    raise SystemExit(main())
