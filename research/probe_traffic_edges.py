"""Reproduce the two initial player impacts by ending the trip early with Num-."""
import argparse
import json
import math
import subprocess
from pathlib import Path

from compare_north import sample_commands
from compare_race import ARCHIVE, EDITIONS, HZ, PRIMARY, SOURCE, TARGETS, digest, invoke, ref, require
from compare_radio import fingerprint, stable
from probe_traffic import CONTROL
from probe_traffic_passes import REPORT as TRIPS, validate as trips

# End times cover the entire observed contact episode. They are test inputs
# only. Neither player nor traffic receives an instruction before cancellation.
END={11:3200,60:18800}
# Cover both sides of the original conflict, including the swinging tail.
WINDOW={11:(1200,3000),60:(15960,18600)}
REPORT=ref.EVIDENCE/"traffic-edges-reht2.json"


def watch(base,pilot,seed):
    end=pilot["tick"]
    start,finish=WINDOW[seed]
    tx="\n".join(sample_commands(pilot["commands"],set(range((start-4*HZ)//HZ,end//HZ+1))))+"\n"
    child=subprocess.run(base+["--player"],input=tx.encode(),capture_output=True,timeout=30)
    require(child.returncode==3 and not child.stderr,"expected deliberate cancellation")
    *frames,last=child.stdout.splitlines()
    require(stable(json.loads(last))==stable(pilot),"different short replay")
    samples={s["tick"]:s for s in map(json.loads,frames)}
    closest=[]
    for tick in range(start,finish+1,HZ//10):
        s=samples[tick]
        x,y,z=[round(v*1000) for v in s["xyz"]]
        c,d=math.cos(s["yaw"]),math.sin(s["yaw"])
        for car in s["race"]["traffic"]["active"]:
            dx,dy,dz=car[-3]-x,car[-2]-y,car[-1]-z
            rear=min(6400,max(0,-dx*c-dy*d))
            closest.append((round(math.hypot(dx+rear*c,dy+rear*d,dz)),tick,car[0]))
    require(closest,"missing traffic")
    gap,tick,revision=min(closest)
    margin=dict(min_mm=gap,tick=tick,nearest=revision,
                travel_mm=samples[finish]["progress_mm"]-samples[start]["progress_mm"])
    hits=pilot["race"]["contacts"]
    if not hits:
        return margin,None
    t=hits[0]["tick"]
    ticks=set(range(t-4*HZ,t+1,HZ//2))
    snapshots={t:s for t,s in samples.items() if t in ticks}
    require(set(snapshots)==ticks,"contact outside observation window")
    def position(s):
        return [round(x*1000) for x in s["xyz"]]
    cab=position(snapshots[t])
    cars=snapshots[t]["race"]["traffic"]["active"]
    require(cars,"no cars near impact")
    closest=min(cars,key=lambda p:math.dist(cab,p[-3:]))
    rows=[]
    for tick in sorted(ticks):
        s=snapshots[tick]
        other=next((p for p in s["race"]["traffic"]["active"] if p[0]==closest[0]),None)
        require(other and other[1]==closest[1],"missing driver")
        rows.append([tick,*position(s),round(s["speed_m_s"]*1000),round(s["yaw"]*1e6),
                     *other[-3:],other[4],other[7],other[8],other[10]])
    return margin,dict(first=t,kind=hits[0]["kind"],delta_mm_s=round(hits[0]["delta_v"]*1000),
                nearest=closest[0],variant=closest[1],rows=rows)


def check(name,row):
    stop=END[row["seed"]]
    require(name=="contact"+str(row["seed"]) and row["tick"]==stop and
            len(row["controls"])==64 and 0<=row["integrity"]<=10**9 and row["collisions"]>=0,
            "wrong contact trial")
    margin=row["margin"]
    lo,hi=WINDOW[row["seed"]]
    require(lo<=margin["tick"]<=hi and margin["tick"]%(HZ//10)==0 and
            0<=margin["min_mm"]<=700000 and margin["nearest"]>0 and
            abs(margin["travel_mm"])<=(hi-lo)*500,"invalid closest approach")
    trace=row["trace"]
    if trace is None:
        require(row["collisions"]==0,"missing impact")
    else:
        require(row["collisions"] and trace["kind"]=="traffic" and 0<trace["first"]<stop and
                0<trace["delta_mm_s"] and trace["nearest"]>0 and trace["variant"]>=0,
                "unexpected collision")
        rows=trace["rows"]
        require([r[0] for r in rows]==list(range(trace["first"]-4*HZ,trace["first"]+1,HZ//2)),
                "incomplete approach")
        for r in rows:
            require(len(r)==13 and all(type(x)==int and abs(x)<10**9 for x in r) and
                    0<=r[9]<100000 and 0<=r[10]<2259 and r[11] in (-1,1) and r[12] in (0,1),
                    "invalid pose")
        for a,b in zip(rows,rows[1:]):
            for i in (1,6):
                require(math.dist(a[i:i+3],b[i:i+3])<=27000,"teleport")
        require(math.dist(rows[-1][1:4],rows[-1][6:9])<12000,"distant contact")
    return not row["collisions"] and row["integrity"]==10**9 and margin["travel_mm"]>10000


def run(program,tables,stage):
    goods=tables/"merchandise.txt"
    vehicles=tables/"evehicles.txt"
    require(digest(goods)==ref.load(SOURCE)["goods"] and digest(vehicles)==ref.load(CONTROL)["vehicles"],
            "different input")
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        groups=results[ed]={}
        for seed,end in END.items():
            name="contact"+str(seed)
            args=[program,"--data",root,"--goods",goods,"--vehicles",vehicles,"--offer","AUTO_MECCANO","21",
                  "--race","--traffic","--fuel","--radars","--seed",str(seed)]
            pilot=invoke(args+["--auto-rescue","--event",f"cancel@{end}"],ed,code=3)
            require(pilot["commands"][-1]=="Num-" and pilot["tick"]==end and not pilot["road_calls"],
                    "incorrect cancellation")
            margin,trace=watch(args,pilot,seed)
            row=groups[name]=dict(seed=seed,tick=end,collisions=pilot["race"]["collisions"],
                                  integrity=pilot["integrity_ppb"],controls=fingerprint(pilot["commands"]),
                                  margin=margin,trace=trace)
            row["passed"]=check(name,row)
    return dict(platform=ref.platform_of(program),program=digest(program),results=results)


def validate(report):
    require(set(report["results"])==set(EDITIONS),"missing edition")
    for groups in report["results"].values():
        require(set(groups)=={"contact"+str(k) for k in END},"missing scene")
        for name,row in groups.items():
            require(row["passed"]==check(name,row),"wrong verdict")
    if "programs" in report:
        full=ref.load(TRIPS)
        trips(full)
        require(report["programs"]==full["programs"] and report["reference"]==digest(TRIPS),"different build")
        for ed,groups in report["results"].items():
            for name,row in groups.items():
                complete=full["results"][ed][name]
                require(all(row[k]==complete[k] for k in ("seed","collisions","integrity")),
                        "short trial diverged from full delivery")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"different impact")
    return dict(programs={r["platform"]:r["program"] for r in reports},
                reference=digest(TRIPS),results=reports[0]["results"])


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    mode=cli.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",type=Path,nargs=3)
    mode.add_argument("--audit",type=Path)
    cli.add_argument("--tables",type=Path)
    cli.add_argument("--stage",default="lab13")
    cli.add_argument("--out",type=Path)
    cli.add_argument("--strict",action="store_true")
    args=cli.parse_args()
    require(args.stage.isalnum() and not (args.out and args.audit) and (args.program or args.audit or args.out),
            "wrong output mode or stage")
    if args.program:
        require(args.tables,"missing tables")
        value=run(args.program.resolve(),args.tables,args.stage)
    else:
        value=ref.load(args.audit) if args.audit else merge(args.merge)
    validate(value)
    if args.out:
        args.out.write_bytes((json.dumps(value,separators=(",",":"),allow_nan=False)+"\n").encode())
    failed=False
    for ed,groups in value["results"].items():
        for key,row in groups.items():
            trace=row["trace"]
            print(ed,key,row["tick"],row["collisions"],row["integrity"],
                  [trace["first"],trace["nearest"],trace["rows"][-1][10]] if trace else row["margin"])
            failed |= ed==PRIMARY and not row["passed"]
    if args.strict and failed:
        raise SystemExit(2)
