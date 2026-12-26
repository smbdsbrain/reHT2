"""REF-39/40. Sparse distance replay and autonomous rival transitions in a complete race."""
import argparse
import csv
import json
import math
from pathlib import Path
import subprocess

from compare_north import sample_commands
from compare_race import (ARCHIVE, EDITIONS, HZ, PRIMARY, SERIES, SOURCE, TARGETS,
                          digest, grid_args, invoke, measured, ref, require)
from compare_radio import fingerprint, stable
from probe_activity import extract, validate as validate_reference

CONTROL=ref.EVIDENCE/"activity-original.json"
JOINT=ref.EVIDENCE/"rescue-reht2.json"


def request(rows,grid):
    # The distance experiment has neither the active bit nor a vehicle model.
    numbers={r["vehicle"]:i+1 for i,r in enumerate(grid)}
    require(0<len(rows)<=4096 and len(numbers)==len(grid)==5,"invalid observations")
    lines=[str(len(rows))]
    for _,actor,_,distance,_ in rows:
        lines.append(f"{numbers[actor]} {distance}")
    return ("\n".join(lines)+"\n").encode()


def scan(program,data):
    p=subprocess.run([program,"--activity-scan"],input=data,capture_output=True,timeout=10)
    require(not p.returncode and not p.stderr,"activity scan failed")
    answer=json.loads(p.stdout)
    require(answer["profile"]=="activity-v1","unexpected profile")
    return answer["samples"]


def check_input(program):
    for text in (b"0",b"4097",b"1 0 1",b"1 13 14",b"1 1 -1",b"1 1 80000 tail",
                 b"2 1 79999",b"1 1 99999999999999999999"):
        p=subprocess.run([program,"--activity-scan"],input=text,capture_output=True,timeout=10)
        require(p.returncode and p.stderr and not p.stdout,"bad input not rejected")
    require(scan(program,b"6 1 80000 2 81000 1 249999 1 250000 2 0 1 80001")==
            [1,0,1,0,1,0],"independent histories or inclusive boundaries broken")


def compare(observed,samples,*,allow_missing=False):
    require(len(observed)==len(samples)>0,"incomplete scan")
    errors=[]
    hits=misses=false_positives=missing=0
    for (tick,actor,active,_,_),value in zip(observed,samples):
        if value is None:
            require(allow_missing,"no result for supplied range")
            missing+=1
        else:
            require(type(value) is int and value in (0,1),"bad physical mode")
            hits+=active==value==1
            misses+=value==0 and active==1
            false_positives+=value==1 and active==0
        if value!=active:
            errors.append([tick,actor,active,value])
    return dict(total=len(samples),matched=len(samples)-len(errors),active_hits=hits,
                false_negatives=misses,false_positives=false_positives,missing=missing,differences=errors)


def adjacent(before,after):
    return dict(delta_mm=round(1000*math.dist(before["xyz"],after["xyz"])),
                speed_mm_s=round(1000*abs(after["speed_m_s"]-before["speed_m_s"])),
                yaw_urad=round(1e6*abs(math.remainder(after["yaw"]-before["yaw"],math.tau))),
                wheel_mm=after["driven_mm"]-before["driven_mm"],
                local_mm=after["local_mm"]-before["local_mm"],
                gear=[before["gear"],after["gear"]],
                intact=before["integrity"]==after["integrity"]==1)


def autonomous(base,ed,entry,*,capture=None):
    # In particular no saved clock after admission, distance, reference pose
    # or active bit participates in the independent drive.
    args=base+grid_args(entry["grid"])+["--fuel","--radars"]
    pilot=invoke(args+["--auto-rescue"],ed)
    trace=measured(pilot,entry)
    switches=pilot["race"]["switches"]
    # Refine the external keyboard replay around its own mode changes.
    refine={(s["tick"]-i)//HZ for s in switches if s["range_mm"] is not None for i in (0,1)}
    if capture is not None:
        # Only split holds of an already completed drive. Keep the same
        # input per tick and require the exact result below.
        refine.update((t-1)//HZ for t in capture)
    for call in pilot["road_calls"]:
        args+=["--rescue-at",str(call["tick"])]
    text="\n".join(sample_commands(pilot["commands"],refine))+"\n"
    p=subprocess.run(args+["--player"],input=text.encode(),capture_output=True,timeout=120)
    require(not p.returncode and not p.stderr,"replay failed")
    *frames,receipt=p.stdout.splitlines()
    require(stable(json.loads(receipt))==stable(pilot),"different keyboard replay")
    needed={s["tick"]-i for s in switches if s["range_mm"] is not None for i in (0,1)}
    points={}
    steering=set()
    for line in frames:
        snap=json.loads(line)
        tick=snap["tick"]
        group=snap["race"]["rivals"]
        if capture is not None and tick in capture:
            capture[tick]=(pilot["length_mm"],snap)
        if tick in needed:
            points[tick]=group
        for i,r in enumerate(group):
            if r["local"] and abs(r["wheel"])>.001 and abs(r["yaw_rate"])>.001:
                steering.add(i+1)
    events=[]
    for s in switches:
        t,i=s["tick"],s["driver"]-1
        if s["range_mm"] is None:
            events.append(s)
            continue
        a,b=points[t-1][i],points[t][i]
        require(a["local"]!=b["local"]==s["local"] and b["last_switch"]==t,"wrong transition")
        events.append(dict(**s,step=adjacent(a,b)))
    fields=("activations","handoffs","local_ticks","last_switch","driven_mm","local_mm")
    drivers=[{k:r[k] for k in fields} for r in pilot["race"]["rivals"]]
    return dict(race=trace,controls=fingerprint(pilot["commands"]),events=events,drivers=drivers,
                steering=sorted(steering))


def continuous(event,paid):
    t,active,d=event["tick"],event["local"],event["range_mm"]
    require(type(active) is bool,"non-boolean switch")
    if d is None:
        require(t==paid+1 and not active and "step" not in event,"bad departure")
        return
    require(t<=paid and (0<=d<=80000 if active else d>=250000),"wrong direction or range")
    edge=event["step"]
    require(0<=edge["delta_mm"]<=500 and 0<=edge["speed_mm_s"]<=100 and
            0<=edge["yaw_urad"]<=20000 and 0<=edge["wheel_mm"]<=500 and
            abs(edge["local_mm"]-(edge["wheel_mm"] if active else 0))<=int(active) and
            edge["intact"] and len(edge["gear"])==2 and edge["gear"][0]==edge["gear"][1]>0,
            "discontinuous handoff")


def reconstruct(grid,observed,drive):
    drivers=drive["drivers"]
    finish=drive["race"]["finish"]
    events=drive["events"]
    require(len(drivers)==len(grid)==len(finish)==5 and not drive["race"]["collisions"],
            "unexpected field or collision")
    history={r["vehicle"]:[] for r in grid}
    for event in events:
        require(1<=event["driver"]<=len(grid),"unknown driver")
        continuous(event,drive["race"]["tick"])
        history[grid[event["driver"]-1]["vehicle"]].append(event)
    bounds={}
    for i,(r,stats,end) in enumerate(zip(grid,drivers,finish)):
        actor=r["vehicle"]
        start=r["start"]
        bounds[actor]=start,end
        timeline=history[actor]
        last=start-1
        state=False
        ticks=0
        for event in timeline:
            t=event["tick"]
            require(last<t<=end and state!=event["local"],"unordered or redundant transition")
            if state:
                ticks+=t-last
            last,state=t,event["local"]
        if state:
            ticks+=end+1-last
        require(stats["activations"]==(len(timeline)+1)//2 and stats["handoffs"]==len(timeline)//2 and
                stats["local_ticks"]==ticks and stats["last_switch"]==(last if timeline else 0) and
                stats["driven_mm"]>10000000 and 0<=stats["local_mm"]<=stats["driven_mm"] and
                bool(stats["local_mm"])==bool(ticks),"incomplete log or inconsistent odometer")
    require(drive["steering"]==[i+1 for i,d in enumerate(drivers) if d["activations"]] and
            drive["steering"],"missing physical turns")
    result=[]
    for tick,actor,_,_,_ in observed:
        start,end=bounds[actor]
        if not start<=tick<end:
            result.append(None)  # left the field, distinct from a distant truck
        else:
            result.append(sum(e["tick"]<=tick for e in history[actor])%2)
    return result


def verdicts(grid,observed,row):
    predicted=reconstruct(grid,observed,row["drive"])
    return {"REF-39":compare(observed,row["scan"]),
            "REF-40":compare(observed,predicted,allow_missing=True)}


def run(program,goods,stage):
    known=ref.load(CONTROL)
    validate_reference(known)
    require(known["runs"]==extract(),"different F8 source")
    original=ref.load(SOURCE)
    require(digest(goods)==original["goods"],"different table")
    check_input(program)
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        base=[program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21"]
        groups=results[ed]={}
        for name,location in SERIES.items():
            entry=original["runs"][ed][name]
            path=location/f"pilot-{ed}.json"
            require(digest(path)==entry["evidence"],"changed archive")
            ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(path)["inputs"])
            observed=known["runs"][ed][name]
            drive=autonomous(base,ed,entry)
            row=groups[name]=dict(drive=drive,scan=scan(program,request(observed,entry["grid"])))
            row["verdicts"]=verdicts(entry["grid"],observed,row)
    return dict(platform=ref.platform_of(program),program=digest(program),
                reference=digest(CONTROL),results=results)


def validate(report):
    known=ref.load(CONTROL)
    validate_reference(known)
    original=ref.load(SOURCE)
    require(report["reference"]==digest(CONTROL) and set(report["results"])==set(EDITIONS),
            "different control or missing edition")
    for ed,groups in report["results"].items():
        require(set(groups)==set(SERIES),"missing run")
        for name,row in groups.items():
            grid=original["runs"][ed][name]["grid"]
            require(row["verdicts"]==verdicts(grid,known["runs"][ed][name],row),"invalid verdict")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"different simulation")
    return dict(programs={r["platform"]:r["program"] for r in reports},reference=digest(CONTROL),
                results=reports[0]["results"])


def verify_matrix(report,tsv,joint):
    combined=ref.load(joint)
    require(report["programs"]==combined["programs"] and set(report["programs"])==TARGETS,
            "different executable")
    with tsv.open(encoding="utf-8") as file:
        rows=[r for r in csv.DictReader(file,delimiter="\t")
              if r["id"] in ("REF-39","REF-40","RIVAL-07") and r["mode"]=="sim"]
    require(len(rows)==3*len(TARGETS)*len(EDITIONS),"missing results")
    have={(r["id"],r["edition"],r["platform"]):r["verdict"] for r in rows}
    for ed,groups in report["results"].items():
        for name,row in groups.items():
            full=combined["results"][ed][name]["full"]
            drive=row["drive"]
            require(drive["controls"]==full["controls"] and
                    all(value==full["race"][k] for k,value in drive["race"].items()),
                    "different integrated race")
        for case in ("REF-39","REF-40"):
            status="different" if any(r["verdicts"][case]["differences"] for r in groups.values()) else "match"
            for platform in TARGETS:
                require(have.get((case,ed,platform))==status,f"stale {case} {ed} {platform}")
                if case=="REF-40" and status=="different":
                    require(have.get(("RIVAL-07",ed,platform))=="different","stale RIVAL-07")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",nargs=3,type=Path)
    mode.add_argument("--audit",type=Path)
    parser.add_argument("--goods",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--joint",type=Path,default=JOINT)
    parser.add_argument("--matrix",action="store_true")
    parser.add_argument("--strict",action="store_true")
    parser.add_argument("--out",type=Path)
    args=parser.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"bad stage or output mode")
    if args.program:
        require(args.goods,"missing table")
        result=run(args.program.resolve(),args.goods,args.stage)
    else:
        result=ref.load(args.audit) if args.audit else merge(args.merge)
    validate(result)
    if args.matrix:
        verify_matrix(result,ref.EVIDENCE.parent/"results.tsv",args.joint)
    if args.out:
        args.out.write_bytes((json.dumps(result,allow_nan=False,separators=(",",":"))+"\n").encode())
    failed=False
    for ed,groups in result["results"].items():
        for name,row in groups.items():
            for case,v in row["verdicts"].items():
                print(ed,name,case,v["matched"],"/",v["total"],"TP/FN/FP/absent",
                      v["active_hits"],v["false_negatives"],v["false_positives"],v["missing"])
                failed |= ed==PRIMARY and bool(v["differences"])
    if args.strict and failed:
        raise SystemExit(2)


if __name__=="__main__":
    main()
