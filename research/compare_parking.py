"""TRAFFIC-08. Test hiring-stand departures using only the initial roster and clock."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_company import launch
from compare_race import (ARCHIVE, EDITIONS, HZ, PRIMARY, TARGETS, digest, invoke,
                          manifests, ref, require, xai)
from compare_radio import fingerprint
from probe_traffic_targets import catalogue

SOURCE=ref.EVIDENCE/"parking-original.json"
REPORT=ref.EVIDENCE/"parking-reht2.json"
SERIES={"steam":("ai02","wave13route"),"gog":("ai02","wave14route")}
FILES=("load","approach","before","minus-idle","minus-paid","minus-again",
       "post","verify","idle","paid","again")


def frame(path):
    require(0<path.stat().st_size<=7000000,"unexpected save size")
    data=xai(path.read_bytes())
    local,=struct.unpack_from("<d",data,24)
    world,=struct.unpack_from("<d",data,64)
    require(0<=local<=world<7200,"invalid clock")
    rows=list(manifests(data,positions=True,parking=True,standing=True))
    require(rows[0]["vehicle"]==64,"wrong player")
    return world,local,rows


def trace(folder,nodes,stores):
    initial={}
    frames=[]
    for name in FILES:
        path=folder/(name+".pl1")
        world,local,rows=frame(path)
        # Match a continuing driver by its handle AND variant. A car model
        # can occur several times. Do not equate PLYR slot with parking RNOD.
        if name=="load":
            sales=[r for r in rows if r.get("kind")==9 and r["activity"]==256]
            require(len(sales)==35,"wrong sale population")
            for r in rows:
                if r.get("kind")!=2 or r["activity"]!=257:
                    continue
                node=r["anchor"]
                key=(r["_serial"],r["vehicle"])
                until=round((world-local+r["until"])*HZ)
                require(key not in initial and 0<=node<len(nodes) and
                        nodes[node][0]==0 and re.fullmatch("node_car_[0-9]{4}",nodes[node][2]) and
                        world*HZ<until<=3000*HZ,"invalid initial placement")
                initial[key]=[node,r["vehicle"],until]
            require(len(initial)==len({r[0] for r in initial.values()})==12,"ambiguous placement")
        observed={}
        for r in rows:
            key=(r.get("_serial"),r["vehicle"])
            if key not in initial:
                continue
            node,_,expires=initial[key]
            require(r["kind"]==2 and node not in observed,"duplicate or replaced driver")
            flags,activity=r["flags"]&~1,r["activity"]
            block=r["_destinations"]
            due=None
            goal=None
            if (activity,flags)==(257,1028):
                phase="offer"
                require(len(block)==12 and round((world-local+r["until"])*HZ)==expires,"changed time limit")
            else:
                require(activity==3 and flags in (0,4) and len(block)==48,"unexpected career state")
                kind,goal=struct.unpack_from("<2I",block,12)
                require(kind==0 and goal in stores,"invalid store assignment")
                if flags==4:
                    phase="preparing"
                    due=round((world-local+r["until"])*HZ)
                else:
                    phase="driving"
            attached=r["anchor"]==node
            require(attached==(phase!="driving") and (attached or r["anchor"]==0xffffffff),
                    "unexpected reservation")
            xyz=[round(v*1000) for v in r["xyz"]]
            if attached:
                require(math.dist(nodes[node][3],r["xyz"])<.001,"anchored vehicle moved")
            observed[node]=[node,phase,goal,due,*xyz]
        require(len(observed)==12,"missing driver")
        frames.append(dict(name=name,sha=digest(path),tick=round(world*HZ),rows=sorted(observed.values())))
    frames.sort(key=lambda f:f["tick"])
    require(frames[0]["name"]=="load" and len({f["tick"] for f in frames})==len(FILES),"bad sample order")
    return dict(initial=sorted(initial.values()),frames=frames)


def reference(stage):
    result={}
    for ed,names in SERIES.items():
        root=ARCHIVE/ed/stage/"game"
        nodes,ends,way=catalogue(root/"ENV")
        stores={i:int(n[2][-4:]) for i,n in enumerate(nodes) if re.fullmatch("node_store_[0-9]{4}",n[2])}
        stands=[i for i,n in enumerate(nodes) if not n[0] and re.fullmatch("node_car_[0-9]{4}",n[2])]
        disconnected=[i for i in stands if not ends[nodes[i][-1]]]
        require(len(stores)==58 and len(stands)==63 and disconnected==[525,552],"different road network")
        groups={name:trace(ARCHIVE/"lab"/f"{ed}-{name}",nodes,stores) for name in names}
        # Persist only derived controls. Paths and driver handles stay local.
        result[ed]=dict(way=way,stores=sorted([k,v] for k,v in stores.items()),stands=stands,
                        disconnected=disconnected,series=groups)
    return dict(hz=HZ,results=result)


def scan(command,start,initial,times):
    data=[str(start),str(len(initial)),str(len(times))]
    data.extend(str(v) for row in initial for v in row)
    data.extend(str(t) for t in times)
    r=subprocess.run(command,input=(" ".join(data)+"\n").encode(),capture_output=True,timeout=60)
    require(not r.returncode and not r.stderr,f"parking scan failed {r.stderr[:200]}")
    response=json.loads(r.stdout)
    require(response["profile"]=="parking-v1" and response["stores"]==58 and response["stands"]==61
            and len(response["samples"])==len(times),"wrong scan")
    for group in response["samples"]:
        require([row[:3] for row in group]==initial and all(len(row)==11 for row in group),"changed identity")
    return response["samples"]


def all_stands(command,source):
    # Independently exercise every enabled stand. Only the unconnected
    # pair may fail, and no departure can free the spot before movement.
    rows=[[n,76,1] for n in source["stands"]]
    result=[]
    for i in range(0,len(rows),12):
        before,after=scan(command,0,rows[i:i+12],[2400,2401])
        for a,b in zip(before,after):
            if a[0] in source["disconnected"]:
                require(a==b and a[3]=="unreachable" and a[4:8]==[None,0,0,0],"phantom exit")
            else:
                require(a[3]=="preparing" and a[5:8]==[0,0,0] and b[3]=="driving" and
                        b[4] in dict(source["stores"]) and b[5:7]==[2401,0] and 0<b[7]<150 and
                        0<math.dist(a[8:],b[8:])<150,"stand did not release on movement")
            result.append(b)
    return fingerprint(result)


def releases(command,case):
    # Probe the simulated driver on each side of its own deadline. This
    # timetable uses only the first saved roster, even for later departures.
    initial=case["initial"]
    times=sorted({row[2]+20*HZ+delta for row in initial for delta in (-1,0)})
    frames=scan(command,case["frames"][0]["tick"],initial,times)
    result=[]
    for i,(node,_,expires) in enumerate(initial):
        at=times.index(expires+20*HZ)
        a,b=frames[at-1][i],frames[at][i]
        require(a[3]=="preparing" and a[5:8]==[0,0,0] and b[3]=="driving" and
                b[5]==times[at] and b[6]==0 and 0<b[7]<150,"early, late or blocked departure")
        result.append([node,b[5]])
    return result


def compare(case,stores,actual,departures):
    require(len(case["frames"])==len(actual),"missing time")
    require(departures==[[n,until+20*HZ] for n,_,until in case["initial"]],"release clock mismatch")
    released=dict(departures)
    count=Counter()
    moving=[]
    orders=[]
    for f,group in zip(case["frames"],actual):
        require(len(f["rows"])==len(group)==12,"wrong driver count")
        for expect,got,initial in zip(f["rows"],group,case["initial"]):
            node,phase,goal,due,*xyz=expect
            require(got[:3]==initial and node==got[0] and len(got)==11,"wrong driver")
            count["states"]+=1
            count["correct"]+=got[3]==phase
            count["attached"]+=bool(not got[5])==(phase!="driving")
            if due is not None:
                count["timers"]+=1
                count["on_time"]+=abs(due-released[node])<=2
            if goal is not None:
                count["orders"]+=1
                count["town"]+=stores.get(got[4],-100)//100==stores[goal]//100
                count["door"]+=got[4]==goal
                orders.append([f["name"],node,goal,got[4]])
            miss=round(math.dist(xyz,got[8:]))
            if phase=="driving":
                moving.append([f["name"],node,miss])
            else:
                count["parked"]+=1
                count["stationary"]+=miss<=1 and not got[7]
    summary={k:count[k] for k in ("states","correct","attached","timers","on_time",
                                  "orders","town","door","parked","stationary")}
    summary["passed"]=(count["states"]==count["correct"]==count["attached"] and
                       count["timers"]==count["on_time"]>0 and count["orders"]==count["town"]>0 and
                       count["stationary"]==count["parked"] and all(r[-1]<=2000 for r in moving))
    return dict(summary=summary,moving=moving,orders=orders)

def campaign(program,root,files,ed):
    base=[program,"--data",root,"--goods",files["merchandise"],"--vehicles",files["evehicles"]]
    garage=[program,"--garage",files["vd"],*base[1:]]
    results=[]
    with TemporaryDirectory() as d:
        path=Path(d)/"parking.rhtc"
        state=launch(garage+["--owned","63","--opening-micro","100000000000",
                             "--populate","42","--company-save",path])
        for _ in range(3):
            old=state["market"]
            now=state["tick"]
            run=invoke(base+["--company-load",path,"--company-save",path,"--offer","AUTO_MECCANO","21",
                             "--traffic","--parking","--signals","--race"],ed)
            state=launch(garage+["--company-load",path])
            require(run["delivered"] and state["tick"]==now+run["tick"] and
                    run["balance_micro"]==state["balance_micro"],"unpaid campaign")
            race=run["race"]
            traffic=race["traffic"]
            require(traffic["created"]==traffic["removed"]+len(traffic["active"]) and
                    traffic["created"]==sum(traffic["classes"]) and traffic["peak"]<=12 and
                    all(r[0]<0x80000000 for r in traffic["active"]),"freight counted as through traffic")
            require([r[:3] for r in traffic["parking"]]==[[r[0],r[1],r[-1]] for r in old if r[2]!="sale"],
                    "stale or missing reservation")
            results.append(dict(drivers=20,start=now,end=state["tick"],world=now+race["world_tick"],balance=state["balance_micro"],
                commands=fingerprint(run["commands"]),save=digest(path),collisions=race["collisions"],
                contacts=traffic["contact_ticks"],parking=traffic["parking"],
                remaining=[r[0] for r in state["market"] if r[2]!="sale"],
                sellers=sum(r[2]=="sale" for r in state["market"])))
    return results


def validate_campaign(results,stores):
    require(len(results)==3,"missing load cycle")
    clock=0
    active=None
    count=20 if results[0].get("drivers")==20 else 12
    for row in results:
        require(clock==row["start"]<row["end"]<=row["world"] and row["balance"]>0 and
                row["sellers"]==35 and row["contacts"]==row["collisions"]==0,"bad parking career")
        clock=row["end"]
        require(all(len(row[k])==64 and int(row[k],16)>0 for k in ("commands","save")),"invalid career hash")
        before=[a[:3] for a in row["parking"]]
        if active is None:
            require(len(before)==len({r[0] for r in before})==count,"bad initial roster")
        else:
            require(before==active,"roster reset")
        active=[]
        for item in row["parking"]:
            node,_,until,mode,goal,release,blocked,travel,*point=item
            require(len(point)==3 and blocked==0,"unexpected blockade")
            if node in (525,552):
                require(mode=="unreachable" and goal is None and not release and not travel,"moved without exit")
            elif row["world"]<until+20*HZ:
                require(mode==("offer" if row["world"]<until else "preparing") and
                        not release and not travel,"early departure")
            else:
                require(mode in ("driving","arrived") and goal in stores and
                        release==until+20*HZ and travel>0,"missed release")
            if not release or release>clock:
                active.append(item[:3])
        require([a[0] for a in active]==row["remaining"],"wrong settlement date")
    sizes=[len(r["remaining"]) for r in results]
    if count==12:
        require(sizes==[12,2,1],"incomplete release test")
    else:
        require(all(r.get("drivers")==count for r in results) and sizes[0]==20 and
                sizes[0]>sizes[1]>=sizes[2] and sizes[2]<=2,"incomplete release test")


def run(program,tables,stage,source):
    files={k:tables/(k+".txt") for k in ("vd","evehicles","merchandise")}
    inputs={k:digest(f) for k,f in files.items()}
    require(inputs==ref.load(ref.EVIDENCE/"market-reht2.json")["inputs"],"different KB")
    results={}
    for ed,record in source["results"].items():
        root=ARCHIVE/ed/stage/"game"
        cmd=[program,"--parking-scan","--data",root,"--vehicles",files["evehicles"]]
        groups={}
        for name,case in record["series"].items():
            times=[f["tick"] for f in case["frames"]]
            actual=scan(cmd,times[0],case["initial"],times)
            departures=releases(cmd,case)
            groups[name]=dict(output=actual,departures=departures,
                              score=compare(case,dict(record["stores"]),actual,departures))
        results[ed]=dict(series=groups,exits=all_stands(cmd,record),career=campaign(program,root,files,ed))
    return dict(reference=digest(SOURCE),platform=ref.platform_of(program),program=digest(program),
                inputs=inputs,results=results)


def validate(report):
    source=ref.load(SOURCE)
    require(source["hz"]==HZ and report["reference"]==digest(SOURCE) and
            report["inputs"]==ref.load(ref.EVIDENCE/"market-reht2.json")["inputs"],"reference changed")
    require(set(report["results"])==set(SERIES)==set(EDITIONS),"missing edition")
    for ed,record in report["results"].items():
        control=source["results"][ed]
        require(set(record["series"])==set(SERIES[ed]),"missing record")
        require(len(record["exits"])==64 and int(record["exits"],16)>0,"exit digest")
        stores=dict(control["stores"])
        validate_campaign(record["career"],stores)
        for name,group in record["series"].items():
            case=control["series"][name]
            frames=case["frames"]
            require({f["name"] for f in frames}==set(FILES) and len(frames)==len(FILES)
                    and all(len(f["sha"])==64 and len(f["rows"])==12 for f in frames),"wrong series")
            for f,output in zip(frames,group["output"]):
                for r in output:
                    until=r[2]
                    mode="offer" if f["tick"]<until else "preparing" if f["tick"]<until+20*HZ else "driving"
                    require(r[3]==mode and r[6]==0 and (r[4] is None if mode=="offer" else r[4] in stores)
                            and (r[5]==until+20*HZ and r[7]>0 if mode=="driving" else r[5]==r[7]==0),
                            "unexpected simulated transition")
            require(group["score"]==compare(case,stores,group["output"],group["departures"]),"changed parking score")
    if "programs" in report:
        require(set(report["programs"])==TARGETS and report["programs"]==
                ref.load(ref.EVIDENCE/"traffic-reht2.json")["programs"],"different traffic builds")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    result={k:reports[0][k] for k in ("reference","inputs","results")}
    for r in reports:
        validate(r)
        require(all(r[k]==v for k,v in result.items()),"different parking result")
    return dict(programs={r["platform"]:r["program"] for r in reports},**result)


def passed(report,ed):
    return all(r["score"]["summary"]["passed"] for r in report["results"][ed]["series"].values())


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    mode=cli.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",type=Path,nargs=3)
    mode.add_argument("--audit",type=Path)
    mode.add_argument("--extract",action="store_true")
    cli.add_argument("--tables",type=Path)
    cli.add_argument("--stage",default="lab13")
    cli.add_argument("--out",type=Path)
    cli.add_argument("--strict",action="store_true")
    cli.add_argument("--verify-data",action="store_true")
    args=cli.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"wrong output mode or stage")
    if args.extract:
        value=reference(args.stage)
    else:
        if args.program or args.verify_data:
            require(reference(args.stage)==ref.load(SOURCE),"different saves or WAY data")
        if args.program:
            require(args.tables,"missing tables")
            value=run(args.program.resolve(),args.tables,args.stage,ref.load(SOURCE))
        else:
            value=ref.load(args.audit) if args.audit else merge(args.merge)
        validate(value)
        for ed,groups in value["results"].items():
            for name,series in groups["series"].items():
                print(ed,name,series["score"]["summary"])
            print(ed,"career",[len(r["remaining"]) for r in groups["career"]])
    if args.out:
        args.out.write_bytes((json.dumps(value,separators=(",",":"),allow_nan=False)+"\n").encode())
    if not args.extract and args.strict and not passed(value,PRIMARY):
        raise SystemExit(2)
