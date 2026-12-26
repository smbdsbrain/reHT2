"""Separate verified motion after a traffic contact from disappearance outside the player's area."""
import argparse
import itertools
import json
import math
from pathlib import Path
import subprocess

from compare_north import sample_commands
from compare_race import ARCHIVE, EDITIONS, HZ, PRIMARY, SOURCE, TARGETS, digest, invoke, ref, require
from compare_radio import fingerprint, stable
from probe_traffic import CONTROL
from probe_traffic_passes import SCENES, DENSITY, REPORT as PASSES, validate as pass_checks

REPORT=ref.EVIDENCE/"traffic-jams-reht2.json"
TRIALS=("reduced","solo27","solo48","solo59","solo75","solo111","solo115")
HORIZON=10*HZ
CLEARANCE=12000


def events(frames):
    """Emit one interval for each uninterrupted run of increasing counters."""
    prev=None
    start=None
    for i,frame in enumerate(frames):
        t,c,h,_,_=frame
        if prev is None:
            require(t==c==h==0,"missing initial frame")
        else:
            require(t==prev[0]+HZ and c>=prev[1] and h>=prev[2],"missing or reordered second")
            if c>prev[1] or h>prev[2]:
                if start is None:
                    start=i
            elif start is not None:
                yield start,i-1
                start=None
        prev=frame
    if start is not None:
        yield start,len(frames)-1


def observe(frames):
    result=[]
    for first,last in events(frames):
        time,_,_,cab,cars=frames[first]
        end,contacts,collisions,_,_=frames[last]
        _,previous,hits,_,_=frames[first-1]
        player=collisions>hits
        # The production counter covers the whole stream. Only identify
        # spatial candidates. It cannot prove the identity of an impact.
        if player:
            near=min(((math.dist(cab,c[-3:]),[c[0]]) for c in cars),default=None)
        else:
            near=min(((math.dist(a[-3:],b[-3:]),sorted([a[0],b[0]]))
                      for a,b in itertools.combinations(cars,2)),default=None)
        ids=near[1] if near and near[0]<=16000 else []
        samples=[]
        for t,_,_,_,active in frames[first:last+1+HORIZON//HZ]:
            samples.append([t,sorted([c[0],c[1],c[3],c[4],c[7],*c[12:]] for c in active if c[0] in ids)])
        result.append(dict(first=time,last=end,contact_ticks=contacts-previous,player_hits=collisions-hits,
                           candidates=ids,nearest_mm=round(near[0]) if near else None,trace=samples))
    return result


def outcome(event):
    ids=event["candidates"]
    need=1 if event["player_hits"] else 2
    require(len(ids) in (0,need) and ids==sorted(set(ids)) and
            event["first"]<=event["last"] and event["contact_ticks"]>=0 and event["player_hits"]>=0 and
            (event["contact_ticks"] or event["player_hits"]),"bad event")
    frames=event["trace"]
    require(frames and event["last"]<=frames[-1][0]<=event["last"]+HORIZON,
            "missing contact end")
    progress={i:[] for i in ids}
    for k,(tick,cars) in enumerate(frames):
        require(tick==event["first"]+k*HZ and len({c[0] for c in cars})==len(cars),"bad frame")
        for car in cars:
            require(len(car)==8 and car[0] in ids and car[2]>=0 and car[3]>=0,"unknown candidate")
            series=progress[car[0]]
            require((not series and not k) or (series and series[-1][0]+HZ==tick and
                    series[-1][1]==car[1] and series[-1][2]<=car[2]),"reused or reversed vehicle")
            series.append([tick,car[1],car[2]])
    changes=[]
    for key,series in progress.items():
        require(series,"missing candidate")
        initial=series[0][2]
        stop=next((r[2] for r in series if r[0]==event["last"]),None)
        moved=next((t-event["last"] for t,_,s in series if stop is not None and
                    t>event["last"] and s>=stop+CLEARANCE),None)
        reason="moving" if moved else ("lost" if series[-1][0]<frames[-1][0] else
               "stopped" if frames[-1][0]==event["last"]+HORIZON else "truncated")
        changes.append([key,reason,series[-1][0],series[-1][2]-initial,moved])
    if ids:
        first=frames[0][1]
        require(len(first)==need and 0<=event["nearest_mm"]<=16000,"bad initial separation")
        if not event["player_hits"]:
            require(event["nearest_mm"]==round(math.dist(first[0][-3:],first[1][-3:])),"wrong pair")
    verified=bool(changes) and all(c[1]=="moving" for c in changes)
    return dict(changes=changes,verified=verified)


def replay(args,ed,control):
    pilot=invoke(args+["--auto-rescue"],ed)
    require(fingerprint(pilot["commands"])==control["controls"] and pilot["tick"]==control["tick"],
            "different adverse case")
    base=list(args)
    for call in pilot["road_calls"]:
        base+=["--rescue-at",str(call["tick"])]
    tx="\n".join(sample_commands(pilot["commands"],set()))+"\n"
    child=subprocess.run(base+["--player"],input=tx.encode(),capture_output=True,timeout=120)
    require(not child.returncode and not child.stderr,"bad jam replay")
    *raw,last=child.stdout.splitlines()
    require(stable(json.loads(last))==stable(pilot),"different controls on replay")
    sample=[]
    for s in map(json.loads,raw):
        t=s["tick"]
        if t%HZ:
            continue
        r=s["race"]
        traffic=r["traffic"]
        sample.append([t,traffic["contact_ticks"],r["collisions"],
                       [round(v*1000) for v in s["xyz"]],traffic["active"]])
    require(sample and pilot["tick"]-HZ<=sample[-1][0]<=pilot["tick"],"missing final second")
    rows=observe(sample)
    return dict(controls=control["controls"],until=sample[-1][0],events=rows,
                outcomes=[outcome(e) for e in rows])


def run(program,tables,stage):
    prior=ref.load(PASSES)
    pass_checks(prior)
    goods,vehicles=(tables/f for f in ("merchandise.txt","evehicles.txt"))
    require(digest(goods)==ref.load(SOURCE)["goods"] and digest(vehicles)==ref.load(CONTROL)["vehicles"],
            "different vehicle tables")
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        base=[program,"--data",root,"--goods",goods,"--vehicles",vehicles,"--offer","AUTO_MECCANO","21",
              "--traffic","--fuel","--radars"]
        groups=results[ed]={}
        for name in TRIALS:
            mode,seed=SCENES[name]
            args=base+["--"+mode,"--seed",str(seed),"--density",str(DENSITY.get(name,12))]
            groups[name]=replay(args,ed,prior["results"][ed][name])
    return dict(reference=digest(PASSES),platform=ref.platform_of(program),program=digest(program),results=results)


def validate(report):
    prior=ref.load(PASSES)
    pass_checks(prior)
    require(report["reference"]==digest(PASSES) and set(report["results"])==set(EDITIONS),"wrong archive")
    if "programs" in report:
        require(report["programs"]==prior["programs"],"different builds")
    else:
        require(report["program"]==prior["programs"][report["platform"]],"wrong program")
    for ed,groups in report["results"].items():
        require(set(groups)==set(TRIALS),"missing adverse case")
        for key,row in groups.items():
            baseline=prior["results"][ed][key]
            entries=row["events"]
            require(row["controls"]==baseline["controls"] and
                    baseline["tick"]-HZ<=row["until"]<=baseline["tick"] and
                    row["outcomes"]==[outcome(e) for e in entries],"changed contact verdict")
            require(sum(r["contact_ticks"] for r in entries)==baseline["contact_ticks"] and
                    sum(r["player_hits"] for r in entries)==baseline["collisions"],"unobserved contact")
            for event in entries:
                require(event["trace"][-1][0]==min(event["last"]+HORIZON,row["until"]),"shortened replay window")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"different jam result")
    return dict(programs={r["platform"]:r["program"] for r in reports},
                reference=digest(PASSES),results=reports[0]["results"])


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
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"wrong output mode or stage")
    if args.program:
        require(args.tables,"missing tables")
        value=run(args.program.resolve(),args.tables,args.stage)
    else:
        value=ref.load(args.audit) if args.audit else merge(args.merge)
    validate(value)
    if args.out:
        args.out.write_bytes((json.dumps(value,separators=(",",":"),allow_nan=False)+"\n").encode())
    failed=False
    for edition,runs in value["results"].items():
        for key,row in runs.items():
            print(edition,key,[v["changes"] for v in row["outcomes"]])
            failed |= edition==PRIMARY and any(not r["verified"] for r in row["outcomes"])
    if args.strict and failed:
        raise SystemExit(2)
