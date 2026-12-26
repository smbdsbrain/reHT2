"""TRAFFIC-12. Verify the scene, actor inventory, driving through works and timed events."""
import argparse
import json
import math
from pathlib import Path
import subprocess

from compare_radio import fingerprint, stable
from compare_race import ARCHIVE, EDITIONS, HZ, PRIMARY, TARGETS, digest, invoke, ref, require
from compare_patrol import valid_hash
from probe_patrol import TRAFFIC
from probe_roadworks import BASE, CONTROL, KEYS, ORDER, UNITS, validate as original

REPORT=ref.EVIDENCE/"roadworks-reht2.json"
SEEDS={5:13,9:14,17:12}
FIRST=600*HZ


def cases():
    # WAY positions only. Both drivers approach from undivided road,
    # crossing the full length of the median and its two junctions.
    pair=[28,1468,70000,0,12000,28,1516,67000,1,12000]
    for i in (0,13,14):
        yield f"bridge{i}",[i,10800,0,2,*pair]
    for i in (13,14):
        yield f"remove{i}",[i,10800,1800,2,*pair]
        # Cars already past the start of the divider. Close after one second.
        yield f"late{i}",[i,4200,2200,2,28,1472,6000,0,12000,28,1475,132000,1,12000,120]
    for road,along,goal in ((1394,170000,0),(1401,65000,2)):
        for i in (0,12):
            yield f"yard{road}_{i}",[i,4500,2100 if i else 0,1,28,road,along,goal,12000]


def query(args,fields):
    p=subprocess.run(args,input=(" ".join(map(str,fields))+"\n").encode(),capture_output=True,timeout=60)
    require(not p.returncode and not p.stderr,f"worksite check failed {p.stderr[:120]}")
    return json.loads(p.stdout)


def marker_check(sites,permanent,base):
    anchors=base["anchors"]
    def units(values,expected):
        require([i for i,_,_ in values]==expected and all(
            point==anchors[str(i)][1] and abs(yaw)<=3141593 for i,point,yaw in values),"wrong roller placement")
    units(permanent,BASE)
    require([s["id"] for s in sites]==ORDER,"wrong event order")
    for n,site in enumerate(sites,1):
        units(site["rollers"],UNITS.get(n,[]))
        if n not in UNITS:
            require(not (site["signs"] or site["workers"] or site["welds"] or site["barriers"]
                         or site["lanes"]),"work on unrelated section")
            continue
        require(KEYS[site["key"]]==n and site["extra"]==("CLOSE_BD_L_BE" if n==13 else ""),
                "wrong closure control")
        actual=base["markers"]["sites"][str(n)]
        for field in ("signs","workers","welds"):
            require(sorted(map(tuple,site[field]))==sorted(set(map(tuple,actual[field]))),"lost "+field)
        require(site["barriers"]==actual["barriers"] and site["focus"]==site["rollers"][-1][1],
                "lost conditional rail or wrong pivot")
        if n!=12:
            arms=site["lanes"]
            require(len(arms)==20 and len(set((a,b) for a,b,_,_ in arms))==20 and
                    all(c==int((d==1)==(n==14)) and e==int(i in (1469,1516)) for i,d,c,e in arms)
                    and sum(e for _,_,_,e in arms)==4,"damaged diversion")
    require(sites[12]["centre"]==sites[13]["centre"]==next(p for name,p in anchors.values()
            if name=="debris_BD"),"wrong divider")
    return sum(base["saves"]["counts"].values())


def check_active(sites,state):
    i=state["active"]
    require(0<=i<=len(sites) and state["rollers"]==BASE+UNITS.get(i,[]),"absent or extra roller")
    if i:
        s=sites[i-1]
        require(s["id"]==state["id"] and s["key"]==state["key"] and s["focus"]==state["focus_mm"],
                "event id/key mismatch")
    require(state["barriers"]==(sites[i-1]["barriers"] if i else 0) and all(
            state[k]==(len(sites[i-1][k]) if i else 0) for k in ("workers","signs","welds")),
            "stale objects")


def clock(program,root,base):
    args=[program,"--works-map","--data",root]
    def run(seed,site,points):
        r=query(args,[seed,site,len(points),*(v for row in points for v in row)])
        require(r["profile"]=="works-map-v1" and r["walls"]==22767 and
                [x["tick"] for x in r["samples"]]==[p[0] for p in points],"wrong event probe")
        for sample in r["samples"]:
            check_active(r["sites"],sample["roadworks"])
        return r
    points=[[FIRST-1,0,0,0],*[[FIRST*t,0,0,0] for t in range(1,181)]]
    raw=run(9,0,points)
    sites=raw["sites"]
    observed=marker_check(sites,raw["permanent"],base)
    first=raw["samples"][0]["roadworks"]
    require(not first["active"] and not first["draws"] and first["next"]==FIRST,"early event")
    old=first
    visited=set()
    periods=[]
    for sample in raw["samples"][1:]:
        r=sample["roadworks"]
        if sample["tick"]<old["next"]:
            require(old==r,"unexpected event")
            continue
        tries=r["tries"]-old["tries"]
        gap=r["next"]-old["next"]
        require(r["cycles"]==old["cycles"]+1 and FIRST<=gap<900*HZ and gap%HZ==0 and
                r["draws"]==r["tries"]+r["cycles"] and 1<=tries<=5,"invalid event period or draws")
        require(r["active"] and math.dist(r["focus_mm"],[0,0,0])>500000,"event near player")
        if r["active"]!=old["active"]:
            require(not old["active"] or math.dist(old["focus_mm"],r["focus_mm"])>500000,
                    "event adjacent to old site")
        else:
            require(tries==5,"missed opportunity")
        periods.append(gap//HZ)
        visited.add(r["active"])
        old=r
    picked=raw["samples"][1]["roadworks"]
    xyz=[v*.001 for v in picked["focus_mm"]]
    near=run(9,0,[[FIRST,*xyz]])["samples"][0]["roadworks"]
    held=run(9,picked["active"],[[FIRST,*xyz]])["samples"][0]["roadworks"]
    require(near["tries"]>1 and near["active"]!=picked["active"] and held["deferred"]==1 and
            held["active"]==picked["active"] and not held["tries"],"unsafe change")
    # Replay every distinct recorded selector in isolation. This checks the
    # state-to-actor mapping without claiming to predict the original draws.
    restored={}
    for i in sorted(map(int,base["saves"]["counts"])):
        snap=run(9,i,[[0,0,0,0]])["samples"][0]["roadworks"]
        require(snap["active"]==i,"wrong initial selection")
        restored[str(i)]=snap["rollers"]
    measured=dict(catalogue=fingerprint(sites),observed=observed,restored=restored,
                  trace=fingerprint(raw["samples"]),cycles=len(periods),minimum=min(periods),
                  maximum=max(periods),tries=old["tries"],visited=sorted(visited),
                  first=picked["active"],retry=near["tries"],held=held["deferred"])
    return sites,measured


def measure(sites,setup,r):
    site,end,clear,count=setup[:4]
    begin=setup[-1] if len(setup)==5+5*count else 0
    check_active(sites,r["roadworks"])
    samples=r["samples"]
    require(r["profile"]=="works-scan-v1" and r["walls"]==22767 and
            [x[0] for x in samples]==sorted(set(range(0,end+1,12))|{clear,end}),"wrong sample clock")
    for t,active,*cars in samples:
        require(active==(site if t>=begin and (not clear or t<clear) else 0)
                and len(cars)==count and all(x[0]==j+1 and x[8] for j,x in enumerate(cars)),
                "wrong closure window or vehicle replaced")
    require(r["roadworks"]["active"]==samples[-1][1],"lost final selection")
    centre=sites[13]["centre"]
    yaw=sites[13]["rollers"][0][2]*.000001
    def deck(c):
        x,y=c[5]-centre[0],c[6]-centre[1]
        return [round(x*math.cos(yaw)+y*math.sin(yaw)),round(y*math.cos(yaw)-x*math.sin(yaw))]
    result=[]
    for i in range(count):
        track=[s[2+i] for s in samples]
        require(all(a[3]<=b[3] for a,b in zip(track,track[1:])),"rolled back on crossing")
        step=max(round(math.dist(a[5:8],b[5:8])) for a,b in zip(track,track[1:]))
        control=next(x for (t,*_),x in zip(samples,track) if t==clear)
        points=[deck(x) for x in track]
        result.append(dict(travel=track[-1][3],finish=track[-1][1],max_step=step,
                           stopped=sum(c[4]==0 and (not clear or t<clear) for (t,*_),c in zip(samples,track)),release=control[4],
                           at_gate=min(points,key=lambda p:abs(p[0])) if count==2 else []))
    return dict(contacts=r["contacts"],touches=r["contact_ticks"],chain=fingerprint(samples),cars=result)

def scene_ok(name,row):
    cars=row["cars"]
    if row["contacts"] or row["touches"] or any(x["max_step"]>3500 for x in cars):
        return False
    if name.startswith("yard"):
        c=cars[0]
        if name.endswith("_0"):
            return c["stopped"]==0 and c["travel"]>600000
        return c["stopped"]>=60 and c["release"]<=50 and c["travel"]>300000
    if name.startswith("late"):
        closed=int(name=="late13")
        return (cars[closed]["stopped"]>=60 and cars[closed]["release"]<=50 and
                cars[1-closed]["stopped"]==0 and all(c["travel"]>300000 for c in cars))
    expected={"0":(-9500,9500),"3":(-8000,-3500),"4":(3500,8000)}[name[-1]]
    return all(not c["stopped"] and c["travel"]>1050000 and abs(c["at_gate"][0])<2000
               and abs(c["at_gate"][1]-lateral)<150 for c,lateral in zip(cars,expected))


def drive(program,root,tables,ed,seed,sites):
    args=[program,"--data",root,"--goods",tables/"merchandise.txt","--vehicles",tables/"evehicles.txt",
          "--offer","AUTO_MECCANO","21","--race","--traffic","--seed",str(seed),
          "--radars","--fuel","--patrols","--signals","--roadworks"]
    trip=invoke(args+["--auto-rescue"],ed)
    for call in trip["road_calls"]:
        args.extend(["--rescue-at",str(call["tick"])])
    replay=invoke(args,ed,trip["commands"])
    require(stable(trip)==stable(replay) and trip["trajectory"]==replay["trajectory"],"worksite replay diverged")
    race=trip["race"]
    traffic=race["traffic"]
    state=traffic["roadworks"]
    check_active(sites,state)
    return dict(tick=trip["tick"],status=trip["status"],place=race["place"],paid=trip["paid_cents"],
                balance=trip["balance_micro"],integrity=trip["integrity_ppb"],hits=race["collisions"],
                tickets=len(trip["tickets"]),fines=trip["fines_micro"],rescue=len(trip["road_calls"]),
                contacts=traffic["contact_ticks"],commands=fingerprint(trip["commands"]),
                replay=fingerprint(trip["trajectory"]),patrols=traffic["patrols"]["deployed"],event=state)


def run(program,tables,stage):
    source=ref.load(CONTROL)
    original(source)
    vehicles=tables/"evehicles.txt"
    require(digest(vehicles)==ref.load(TRAFFIC)["vehicles"] and
            digest(tables/"merchandise.txt")==ref.load(ref.EVIDENCE/"market-reht2.json")["inputs"]["merchandise"],
            "unrelated KB")
    results={}
    for ed,base in source["editions"].items():
        root=ARCHIVE/ed/stage/"game"
        sites,timing=clock(program,root,base)
        scenes={}
        for name,setup in cases():
            r=query([program,"--works-scan","--data",root,"--vehicles",vehicles],setup)
            scenes[name]=measure(sites,setup,r)
        runs={str(seed):drive(program,root,tables,ed,seed,sites) for seed in SEEDS}
        results[ed]=dict(timing=timing,scenes=scenes,runs=runs)
    return dict(program=digest(program),platform=ref.platform_of(program),reference=digest(CONTROL),results=results)


def trip_ok(seed,row):
    e=row["event"]
    expected=SEEDS[int(seed)]
    return (row["status"]=="paid" and row["place"]==4 and row["paid"]==659054 and
            row["balance"]==45187540887 and row["integrity"]==1000000000 and
            row["contacts"]==row["hits"]==0 and row["tickets"]==row["rescue"]==1 and
            row["fines"]==250000000 and row["patrols"]==15 and FIRST<row["tick"]<e["next"] and
            FIRST*2<=e["next"]<FIRST+900*HZ and e["active"]==expected and e["id"]==ORDER[expected-1]
            and e["rollers"]==BASE+UNITS[expected] and e["cycles"]==e["changes"]==1 and
            e["barriers"]==(19 if expected==12 else 32) and e["signs"]==(2 if expected==12 else 1)
            and e["workers"]==e["welds"]==(2 if expected==12 else 0))


def passed(report,ed):
    data=report["results"][ed]
    return (all(scene_ok(n,r) for n,r in data["scenes"].items()) and
            all(trip_ok(n,r) for n,r in data["runs"].items()))


def validate(report):
    source=ref.load(CONTROL)
    original(source)
    require(set(report["results"])==set(EDITIONS) and report["reference"]==digest(CONTROL),"wrong archive")
    if "programs" in report:
        programs=report["programs"]
        require(set(programs)==TARGETS and len(set(programs.values()))==3 and
                all(map(valid_hash,programs.values())),"missing build")
    else:
        require(report["platform"] in TARGETS and valid_hash(report["program"]),"invalid build")
    for ed,data in report["results"].items():
        base=source["editions"][ed]
        timing=data["timing"]
        require(timing["observed"]==base["saves"]["frames"] and timing["restored"]==
                {k:BASE+UNITS.get(int(k),[]) for k in base["saves"]["counts"]},"changed roller matrix")
        require(valid_hash(timing["trace"]) and valid_hash(timing["catalogue"]) and
                timing["visited"]==list(range(1,18)) and 120<=timing["cycles"]<=180 and
                600<=timing["minimum"]<timing["maximum"]<900 and timing["first"]==14 and
                1<timing["retry"]<=5 and timing["held"]==1 and
                timing["cycles"]<=timing["tries"]<=5*timing["cycles"],"changed clock")
        require(set(data["scenes"])=={n for n,_ in cases()} and
                set(data["runs"])==set(map(str,SEEDS)),"missing trial")
        for name,setup in cases():
            r=data["scenes"][name]
            require(valid_hash(r["chain"]) and len(r["cars"])==setup[3] and
                    0<=r["contacts"]<=r["touches"] and all(c["travel"]>=0 and 0<c["max_step"]
                    and len(c["at_gate"])==(2 if setup[3]==2 else 0) for c in r["cars"]),"bad trial")
        for r in data["runs"].values():
            require(valid_hash(r["commands"]) and valid_hash(r["replay"]),"missing replay")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for report in reports:
        validate(report)
        require(report["results"]==reports[0]["results"],"different worksite replay")
    return dict(reference=digest(CONTROL),programs={r["platform"]:r["program"] for r in reports},
                results=reports[0]["results"])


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
    for ed,group in value["results"].items():
        print(ed,group["timing"]["observed"],"frames,",group["timing"]["cycles"],"cycles,",
              len(group["scenes"]),"scenes, failures",[n for n,r in group["scenes"].items() if not scene_ok(n,r)],
              "trip failures",[n for n,r in group["runs"].items() if not trip_ok(n,r)])
    if args.strict and not passed(value,PRIMARY):
        raise SystemExit(2)
