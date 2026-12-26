"""TRAFFIC-01..10. Compare original populations, geometry and independent two-way drives."""
import argparse
import csv
from collections import Counter
import json
import math
from pathlib import Path
import subprocess

from compare_north import sample_commands
from compare_traffic_lanes import ACTUAL as LANES, route_verdict, validate as validate_lanes
from compare_traffic_routes import ACTUAL as PATHS, validate as validate_paths
from compare_race import (ARCHIVE, EDITIONS, HZ, PRIMARY, SERIES, SOURCE, TARGETS,
                          digest, grid_args, invoke, measured, ref, require, verdict)
from compare_radio import fingerprint, stable
from probe_pace import checkpoints, cruise, seeds
from probe_traffic_targets import EVIDENCE as TARGETS_FILE
from probe_traffic import CONTROL, ROADS, extract, validate as validate_archive

PACE=ref.EVIDENCE/"pace-reht2.json"


def request(pairs):
    require(0<len(pairs)<=4096 and all(len(p)==8 for p in pairs),"empty or invalid pairs")
    return (str(len(pairs))+"\n"+"\n".join(" ".join(map(str,p)) for p in pairs)+"\n").encode()


def scan(program,pairs):
    p=subprocess.run([program,"--traffic-scan"],input=request(pairs),capture_output=True,timeout=10)
    require(not p.returncode and not p.stderr,"sight failed")
    out=json.loads(p.stdout)
    require(out["profile"]=="traffic-v1","wrong profile")
    return out["samples"]


def invalid(program,base,vehicles):
    for text in (b"0",b"4097",b"1 0 0",b"1 0 0 0 7 0 0 0 0",b"1 0 0 0 0 1 1 1 1 tail",
                 b"1 0 0 0 0 0 0 nan 1", b"2 0 0 0 0 1 1 1 1"):
        p=subprocess.run([program,"--traffic-scan"],input=text,capture_output=True,timeout=10)
        require(p.returncode and p.stderr and not p.stdout,"invalid sight accepted")
    flow=["--traffic","--vehicles",vehicles]
    for args in (["--traffic"],flow+["--density","15"],flow+["--lead-speed","12000"],
                 ["--lead-speed","0"],["--density","3"],["--lead-speed","40001"]):
        p=subprocess.run(base+["--solo","--pilot"]+args,capture_output=True,timeout=30)
        require(p.returncode and p.stderr and not p.stdout,"invalid traffic mode accepted")


def speed_trials(base,ed,entry,points):
    out=[]
    # Only the first through car changes. All runs keep the same seed,
    # other two cars, driver list, loads and initial positions.
    for seed in seeds():
        speed=cruise(seed)
        args=base+grid_args(entry["grid"])+["--fuel","--radars","--auto-rescue","--seed","42",
                                             "--lead-speed",str(speed)]
        r=invoke(args,ed)
        trace=measured(r,entry)
        samples=[]
        for t,remaining in points:
            tick,progress=min(r["trajectory"],key=lambda q:abs(t-q[0]))[:2]
            samples.append([t,tick,progress,progress+remaining-r["length_mm"]])
        out.append(dict(flow=r["traffic"],race=trace,controls=fingerprint(r["commands"]),
                        length_mm=r["length_mm"],samples=samples))
    return out


def check_trials(trials,points):
    require(len(trials)==3 and len(trials[0]["flow"])==3,"missing speed trial")
    first=trials[0]
    for trial,seed in zip(trials,seeds()):
        control=first["flow"]
        expected=[[*control[0][:2],cruise(seed)],*control[1:]]
        require(trial["flow"]==expected and trial["length_mm"]==first["length_mm"] and
                len(points)==len(trial["samples"])>0 and not trial["race"]["collisions"],"coupled trials")
        for (t,remaining),(when,at,progress,delta) in zip(points,trial["samples"]):
            require(t==when and abs(t-at)<=6 and at%12==0 and 0<progress<first["length_mm"] and
                    progress+remaining-first["length_mm"]==delta,"bad sample")
    require(len({x["controls"] for x in trials})==3,"no response to traffic")


def destinations():
    selected=ref.load(TARGETS_FILE)["editions"]
    goals=[r[0] for r in selected[PRIMARY]["nodes"]]
    require(all([r[0] for r in e["nodes"]]==goals for e in selected.values()),"different targets")
    return goals


def validate_cars(stream,classes,goals=None):
    if goals is None:
        goals=destinations()
    active=stream["active"]
    count=stream["created"]
    require(stream["profile"]=="traffic-way-v3" and sum(stream["classes"])==count==stream["removed"]+len(active)
            and 0<=len(active)<=stream["peak"]<=12 and 0<=stream["oncoming"]<=count and
            0<=stream["contacts"]<=stream["contact_ticks"] and stream["yielding"]>=0 and
            0<=stream["departures"]+stream["joins"]<=stream["links"] and
            0<=stream["renewed"]<=stream["links"] and stream.get("targets",goals)==goals,"count mismatch")
    ids=set()
    for car in active:
        require(len(car)==15 and all(type(x)==int for x in car),"bad traffic record")
        ident,variant,slot,s,speed,direction,goal,link,forward,along,shared,rooms,*xyz=car
        require(0<ident<=count and ident not in ids and str(variant) in classes and 0<=slot<43 and
                0<=s<10**8 and 0<=speed<100000 and direction in (-1,1) and goal in goals and
                0<=link<2259 and forward in (-1,1) and 0<=along<=10**8 and shared in (0,1)
                and 1<=rooms<=stream["max_rooms"] and all(abs(x)<10**9 for x in xyz),"bad traffic state")
        ids.add(ident)
    rejected=stream["pass_rejected"]
    started,done,cancelled=[stream["pass_"+k] for k in ("started","completed","cancelled")]
    require(len(rejected)==7 and all(type(x)==int and x>=0 for x in [*rejected,started,done,cancelled])
            and sum(rejected)==stream["pass_blocked"] and started==done+cancelled+len(stream["passes"]),
            "unbalanced pass counts")
    passing=set()
    for entry in stream["passes"]:
        ident,lead,phase,signal,offset,aborting=entry
        require(all(type(x)==int for x in entry) and ident in ids and ident not in passing and
                0<lead<=count and lead!=ident and 1<=phase<=5 and signal==(1,1,0,-1,-1)[phase-1] and
                0<=offset<=4000 and aborting in (0,1) and (phase!=1 or not offset) and
                (phase!=3 or offset==4000),"invalid pass state")
        passing.add(ident)


def continuity(prev,car,ticks):
    require(ticks>=0 and car[:3]==prev[:3] and car[5]==prev[5] and car[11]>=prev[11] and
            0<=car[3]-prev[3]<=50000*ticks/HZ+2 and math.dist(prev[-3:],car[-3:])<=80000*ticks/HZ+2500,
            "jump in vehicle identity, odometer or position")


def drive(base,ed,entry,frames,classes,observe=None):
    args=base+grid_args(entry["grid"])+["--fuel","--radars","--traffic","--seed","42"]
    pilot=invoke(args+["--auto-rescue"],ed)
    trace=measured(pilot,entry)
    require(not pilot["traffic"] and not trace["collisions"] and trace["integrity_ppb"]==10**9,
            "scripted cars or unintended impact")
    for call in pilot["road_calls"]:
        args+=["--rescue-at",str(call["tick"])]
    # Refine holds around observations only after completing the autonomous trip.
    wanted={t for t,_ in frames if t<pilot["tick"]}
    text="\n".join(sample_commands(pilot["commands"],{(t-1)//HZ for t in wanted}))+"\n"
    p=subprocess.run(args+["--player"],input=text.encode(),capture_output=True,timeout=120)
    require(not p.returncode and not p.stderr,"steering replay failed")
    *states,end=p.stdout.splitlines()
    require(stable(json.loads(end))==stable(pilot),"different replay")
    goals=destinations()
    last_tick=0
    before={}
    seen=set()
    samples=[]
    for line in states:
        snap=json.loads(line)
        tick=snap["tick"]
        stream=snap["race"]["traffic"]
        validate_cars(stream,classes,goals)
        live={}
        for car in stream["active"]:
            ident=car[0]
            if ident in before:
                continuity(before[ident],car,tick-last_tick)
            else:
                require(ident not in seen,"reused traffic identity")
                seen.add(ident)
            live[ident]=car
        if observe and tick:
            observe(tick,stream)
        last_tick=tick
        before=live
        if tick in wanted:
            samples.append([tick,snap["progress_mm"],stream])
    final=pilot["race"]["traffic"]
    validate_cars(final,classes)
    return dict(race=trace,controls=fingerprint(pilot["commands"]),samples=samples,
                length_mm=pilot["length_mm"],final=final,seen=len(seen))


def turnover(groups):
    # A model and colour may recur. Count only additions that cannot be
    # matched to variants of the previous snapshot, preserving duplicates.
    return sum(sum((Counter(after)-Counter(before)).values()) for before,after in zip(groups,groups[1:]))


def compare(row,frames,classes):
    expected=[sight for _,group in frames for _,_,sight,_ in group if sight is not None]
    require(row["scan"]==expected and len(expected)>0,"different cab geometry")
    sim=row["drive"]
    race=sim["race"]
    require(race["replay"] and not race["collisions"] and race["integrity_ppb"]==10**9 and
            len(race["finish"])==5 and race["rank"]==1+sum(t<race["tick"] for t in race["finish"]),
            "invalid independent race")
    final=sim["final"]
    validate_cars(final,classes)
    require(final['targets']==destinations() and min(final['departures'],final['joins'],final['renewed'])>0
            and final['max_rooms']>=3 and final['yielding']>0 and 0<final["oncoming"]<final["created"] and min(final["classes"])>0 and
            final["braking"]>0 and final["following"]>0 and final["peak"]>=3 and
            0<sim["seen"]<=final["created"],"no live traffic")
    observed={t:cars for t,cars in frames}
    require([r[0] for r in sim["samples"]]==[t for t in observed if t<race["tick"]],"missing snapshot")
    census=[]
    native=[0]*3
    source=[0]*3
    speeds=[[] for _ in range(3)]
    previous=0
    for t,progress,s in sim["samples"]:
        validate_cars(s,classes)
        require(previous<=s["created"]<=final["created"] and 0<=progress<=sim["length_mm"],"bad history")
        previous=s["created"]
        count=len(s["active"])
        census.append([t,len(observed[t]),count])
        for variant,_,_,_ in observed[t]:
            source[classes[str(variant)]]+=1
        for _,variant,_,_,speed,*_ in s["active"]:
            k=classes[str(variant)]
            native[k]+=1
            speeds[k].append(speed)
    require(sum(source) and min(native),"missing class")
    gaps=[r for r in census if abs(r[1]-r[2])>2]
    # Working gates. Neither the per-vehicle clocks nor the individual
    # identities in random traffic are expected to match frame by frame.
    shares=[round(10000*(b/sum(native)-a/sum(source))) for a,b in zip(source,native)]
    original_add=turnover([[v for v,*_ in observed[t]] for t,_,_ in census])
    variants=turnover([[c[1] for c in s["active"]] for _,_,s in sim["samples"]])
    identities=turnover([[c[0] for c in s["active"]] for _,_,s in sim["samples"]])
    require(variants<=identities<=previous,"impossible turnover")
    return dict(changes=[original_add,variants,identities],full=sum(n==12 for _,_,n in census),
                pairs=len(expected),common=len(census),after=len(frames)-len(census),source=source,
                native=native,speeds_mm_s=[[min(v),sorted(v)[len(v)//2],max(v)] for v in speeds],
                within=len(census)-len(gaps),first_outside=gaps[:1],delta_basis_points=shares,
                passed=len(census)>=.9*len(frames) and len(gaps)*5<=len(census) and
                max(map(abs,shares))<=1000)


def run(program,tables,stage):
    known,poses=extract(tables)
    require(known==ref.load(CONTROL),"archive or tables changed")
    original=ref.load(SOURCE)
    roads=ref.load(ROADS)
    goods=tables/"merchandise.txt"
    vehicles=tables/"evehicles.txt"
    require(digest(goods)==original["goods"],"wrong goods")
    result={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        base=[program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21"]
        if ed==PRIMARY:
            invalid(program,base,vehicles)
        groups=result[ed]={}
        for name,location in SERIES.items():
            entry=original["runs"][ed][name]
            path=location/f"pilot-{ed}.json"
            require(digest(path)==entry["evidence"],"changed archive")
            ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(path)["inputs"])
            frames=known["runs"][ed][name]["frames"]
            points=checkpoints(roads["runs"][ed][name]["rows"])
            group=groups[name]=dict(scan=scan(program,poses[ed,name]),speed=speed_trials(base,ed,entry,points),
                                    drive=drive(base+["--vehicles",vehicles],ed,entry,frames,known["classes"]))
            group["summary"]=compare(group,frames,known["classes"])
            group["delivery"]=verdict(group["drive"]["race"],entry)
    return dict(program=digest(program),platform=ref.platform_of(program),reference=digest(CONTROL),results=result)


def validate(report):
    known=ref.load(CONTROL)
    validate_archive(known)
    roads=ref.load(ROADS)
    source=ref.load(SOURCE)
    require(report["reference"]==digest(CONTROL) and set(report["results"])==set(EDITIONS),"changed source")
    for ed,groups in report["results"].items():
        require(set(groups)==set(SERIES),"missing run")
        for name,row in groups.items():
            frames=known["runs"][ed][name]["frames"]
            require(row["summary"]==compare(row,frames,known["classes"]) and
                    row["delivery"]==verdict(row["drive"]["race"],source["runs"][ed][name]),"wrong verdict")
            check_trials(row["speed"],checkpoints(roads["runs"][ed][name]["rows"]))


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for report in reports:
        validate(report)
        require(report["results"]==reports[0]["results"],"different simulation")
    return dict(programs={r["platform"]:r["program"] for r in reports},
                reference=digest(CONTROL),results=reports[0]["results"])


def verify_matrix(report):
    # TRAFFIC-13 has its own short batch with its own build digests.
    # Retain the joint-build invariant for the earlier traffic runs.
    from quick_coverage import REPORT as TRAVEL, audit as travel_checks
    travel_checks(ref.load(TRAVEL),matrix=True)
    from compare_roadworks import REPORT as WORKS, passed as works_passed, validate as works_checks
    works=ref.load(WORKS)
    works_checks(works)
    require(report["programs"]==works["programs"],"different roadworks builds")
    from compare_patrol import REPORT as DUTY, passed as duty_passed, validate as duty_checks
    patrols=ref.load(DUTY)
    duty_checks(patrols)
    require(report["programs"]==patrols["programs"],"different patrol builds")
    from compare_incidents import REPORT as INCIDENTS, validate as incident_checks
    crashes=ref.load(INCIDENTS)
    incident_checks(crashes)
    require(report["programs"]==crashes["programs"],"different incident builds")
    from compare_congestion import REPORT as CONGESTION, validate as queue_checks
    from probe_traffic_jams import REPORT as JAMS, validate as jam_checks
    congestion=ref.load(CONGESTION)
    queue_checks(congestion)
    contacts=ref.load(JAMS)
    jam_checks(contacts)
    require(report["programs"]==congestion["programs"]==contacts["programs"],"different congestion builds")
    from compare_parking import REPORT as PARKING, passed as parking_passed, validate as parking_checks
    parking=ref.load(PARKING)
    parking_checks(parking)
    require(parking["programs"]==report["programs"],"different parking builds")
    from probe_signals import REPORT as SIGNALS, validate as signal_checks
    signals=ref.load(SIGNALS)
    signal_checks(signals)
    require(signals["programs"]==report["programs"] and
            all(r["passed"] for group in signals["results"].values() for r in group["runs"].values()),
            "missing signal control")
    routes,lanes=ref.load(PATHS),ref.load(LANES)
    validate_paths(routes)
    validate_lanes(lanes)
    require(routes["programs"]==report["programs"],"different route build")
    pace=ref.load(PACE)
    require(set(report["programs"])==TARGETS and report["programs"]==pace["programs"],"different build")
    with (ref.EVIDENCE.parent/"results.tsv").open(encoding="utf-8") as file:
        rows=[r for r in csv.DictReader(file,delimiter="\t") if r["mode"]=="sim" and
              r["id"] in {f"TRAFFIC-{n:02}" for n in range(1,13)}]
    require(len(rows)==12*len(EDITIONS)*len(TARGETS),"incomplete traffic checks")
    for ed,groups in report["results"].items():
        for name,row in groups.items():
            fixed=row["speed"][0]
            control=pace["results"][ed][name]["traffic"][0]
            require(fixed["controls"]==control["controls"] and fixed["race"]==control["race"],
                    "speed override changed baseline")
        different=any(not r["summary"]["passed"] for r in groups.values())
        released=all(r["passed"] for r in congestion["results"][ed]["cases"].values())
        recovered=all(o["verified"] for r in contacts["results"][ed].values() for o in r["outcomes"])
        sound=all(r["passed"] for r in crashes["results"][ed]["cases"].values())
        verdicts={1:"different" if different else "internal",2:route_verdict(routes,lanes,ed),
                  8:"internal" if parking_passed(parking,ed) else "different",
                  9:"internal" if released and recovered else "different",10:"internal" if sound else "different",
                  11:"internal" if duty_passed(patrols,ed) else "different",
                  12:"internal" if works_passed(works,ed) else "different"}
        for target in TARGETS:
            for n in range(1,13):
                entries=[r["verdict"] for r in rows if r["id"]==f"TRAFFIC-{n:02}" and
                         r["edition"]==ed and r["platform"]==target]
                require(entries==[verdicts.get(n,"internal")],"stale matrix")
                if n in (10,11,12):
                    prefix={10:"incidents",11:"patrol",12:"roadworks"}[n]
                    source=[(r["original"],r["actual"]) for r in rows if r["id"]==f"TRAFFIC-{n:02}" and
                            r["edition"]==ed and r["platform"]==target]
                    require(source==[(f"evidence/{prefix}-original.md",f"evidence/{prefix}-reht2.md")],
                            f"missing {prefix} evidence")


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    mode=cli.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",type=Path,nargs=3)
    mode.add_argument("--audit",type=Path)
    cli.add_argument("--tables",type=Path)
    cli.add_argument("--stage",default="lab13")
    cli.add_argument("--out",type=Path)
    cli.add_argument("--matrix",action="store_true")
    cli.add_argument("--strict",action="store_true")
    args=cli.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"wrong output mode or stage")
    if args.program:
        require(args.tables,"missing tables")
        report=run(args.program.resolve(),args.tables,args.stage)
    else:
        report=ref.load(args.audit) if args.audit else merge(args.merge)
    validate(report)
    if args.matrix:
        verify_matrix(report)
    if args.out:
        args.out.write_bytes((json.dumps(report,allow_nan=False,separators=(",",":"))+"\n").encode())
    failed=False
    for edition,runs in report["results"].items():
        for key,row in runs.items():
            s=row["summary"]
            print(edition,key,"population",s["within"],"/",s["common"],s["source"],s["native"],
                  "poses",s["pairs"],"place",row["drive"]["race"]["rank"])
            failed |= edition==PRIMARY and not s["passed"]
    if args.strict and failed:
        raise SystemExit(2)
