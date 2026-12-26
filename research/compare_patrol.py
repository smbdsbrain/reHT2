"""TRAFFIC-11. Compare duty decisions, observed patrol paths and paired driving trials."""
import argparse
from itertools import product
import json
from pathlib import Path
import subprocess

from compare_radio import fingerprint, stable
from compare_race import ARCHIVE, EDITIONS, HZ, PRIMARY, SERIES, TARGETS, digest, invoke, ref, require
from compare_traffic_routes import scan, score
from probe_patrol import CONTROL, TRAFFIC, model, pairs, validate as original
from probe_traffic_targets import catalogue, selection

REPORT=ref.EVIDENCE/"patrol-reht2.json"
SEEDS=(42,13,31)


def cases():
    for name,start,clear in (("normal",0,0),("priority",1,0),("cancel",1,480)):
        yield name,[734,1,10000,45,8,16000,start,clear,720,0,1000,28,0]
    yield "comply",[734,1,10000,28,8,0,1,0,720,0,1000,28,0]
    yield "escape",[734,1,10000,45,8,25000,1,0,1440,0,1000,0,0]
    for name,speed,health in (("post",20000,1000),("legal",18000,1000),("disabled",20000,300)):
        yield name,[734,1,0,42,7,speed,0,0,1200,65,health,0,0]
    for link in (223,225):
        for name,start,clear,offset in (("red",0,0,1800),("pass",1,0,1800),("abort",1,180,1800),
                                        ("green",0,0,0),("lit",1,0,0),("late",780,0,1800)):
            yield f"{link}-{name}",[link,1,10000,45,0,14000,start,clear,1350,0,1000,0,offset]


def grid():
    # Probe both sides and exact equality at the role, distance, speed,
    # post and condition boundaries. Use integer inputs to the oracle.
    for w,h,d,front,v,p in product((0,1,19,20),(300,301,1000),
            (0,19999,20000,20001,39999,40000,40001,49999,50000,99999,100000,100001),
            (0,1),(999,1000),(999,1000,19999,20000,20001)):
        yield [w,h,d,front,v,p,72,20000 if front else 0]
    for s in (0,13888,13889,13890,20000,30117,80000):
        yield [0,1000,0,1,0,30000,0,s]


def decision(g,r):
    warning,condition,gap,ahead,velocity,player,post,pace=g
    available=condition>r["condition"]
    active=available and 0<warning<r["limit"] and gap<r["range_m"]*1000
    close=active and gap<r["close_m"]*1000
    still=player<r["stop_mm_s"]
    brake=not available or close and (still or bool(ahead) and gap>r["brake_m"]*1000)
    detected=available and post!=0 and gap<r["post_m"]*1000 and player*round(r["kmh"]*10)>post*10000
    nominal=max(pace,r["pace_floor_kmh"]*1000/r["kmh"])
    return [int(active),int(brake),int(close and still and velocity<r["stop_mm_s"]),
            int(not available),int(detected),int(nominal*r["factor"]+.5)]


def query(args,rows):
    request=("\n".join(" ".join(map(str,row)) for row in rows)+"\n").encode()
    p=subprocess.run(args,input=request,capture_output=True,timeout=60)
    require(not p.returncode and not p.stderr,f"patrol check failed {p.stderr[:120]}")
    return json.loads(p.stdout)


def measure(trace,setup):
    require(trace["profile"]=="patrol-v1" and trace["walls"]==22786 and
            trace["variant"]==54 and trace["mass_g"]==1950000 and trace["goal"]==208 and
            trace["lights"]==54,"different fleet or road")
    rows=trace["samples"]
    start,clear,end=setup[6:9]
    require([r[0] for r in rows]==sorted(set(range(0,end+1,HZ//10))|{start,clear,end}),"bad sampling grid")
    require(rows[0][5:7]==[0,setup[2]],"different initial state")
    require(not trace["contacts"] and not trace["player_hits"] and not trace["forbidden"],"unsafe scene")
    previous=rows[0]
    for row in rows:
        t,local,active,brake,warning,station,speed,tail,follow=row
        require(all(type(x)==int for x in row) and local in (0,1) and active in (0,1) and
                (not active or local and (start and t>=start or setup[9]) and (not clear or t<clear)) and
                brake in (0,1) and 0<=warning<=4,"impossible priority")
        dt=t-previous[0]
        require(0<=station-previous[5]<=28000*dt/HZ+2 and 0<=speed<=28000,"discontinuous patrol")
        if setup[11]:
            require(0<=tail-previous[7]<=28000*dt/HZ+2 and 0<=follow<=28000 and
                    30000+station-tail>9000,"unsafe follower")
        else:
            require(tail==follow==-1,"unrequested traffic")
        previous=row
    log=trace["patrols"]
    require(log["deployed"]==1 and not log["retired"] and len(log["units"])==1 and
            log["units"][0][6:10]==[rows[-1][i] for i in (5,6,1,2)],"lost patrol")
    return dict(trace=fingerprint(trace),log={k:v for k,v in log.items() if k!="units"},
                stops=trace["stops"],crossed=trace["crossed"],last=rows[-1],
                peak=max(r[6] for r in rows))


def scene_ok(name,row,all_rows):
    log=row["log"]
    last=row["last"]
    t,local,active,brake,warning,station,speed,tail,follow=last
    issue=name not in ("normal","disabled","legal") and not name.endswith(("-red","-green"))
    if not (log["calls"]==log["alerts"]==log["activations"]==int(issue) and
            log["releases"]==int(issue)-active and log["detected"]==int(name=="post") and
            log["complied"]==int(name=="comply") and log["approaches"]==1):
        return False
    if "-" in name:
        road,mode=name.split("-")
        held=mode in ("red","abort")
        return (row["stops"]==int(held) and row["crossed"]==int(mode=="green") and
                log["crossed_red"]==int(mode in ("pass","late")) and active==int(mode in ("pass","lit","late"))
                and (speed==0 and 90000<station<110000 if held else speed>0 and station>130000)
                and (mode!="abort" or (log["active_ticks"]==179 and last==all_rows[road+"-red"]["last"]))
                and (mode!="late" or log["active_ticks"]==t-780+1))
    normal=all_rows["normal"]["last"]
    if name=="normal":
        return not warning and speed==row["peak"]==20000 and tail>0
    if name=="priority":
        return active and log["active_ticks"]==t and speed>normal[6] and tail>normal[7] and follow>normal[8]
    if name=="cancel":
        return not warning and not active and log["active_ticks"]==479 and row["peak"]>speed==normal[6]
    if name=="comply":
        return not active and not warning and log["braking"]>HZ and speed>0 and tail<normal[7]
    if name in ("post","escape"):
        return not active and warning and 0<log["active_ticks"]<t and station>100000 and speed>0
    return not warning and not station and not speed and brake==int(name=="disabled")


def path_checks(program,root,ed,base):
    nodes,ends,way=catalogue(root/"ENV")
    require(way==base["way"] and model(root/"COMMON"/"TRUCKS.B3D")==base["model"],"different road or model")
    args=[program,"--traffic-route-scan","--data",root]
    goals=[k for k,*_ in selection(nodes,ends)]
    result={}
    for name in SERIES:
        rows,metadata=pairs(ed,name)
        require(metadata==base["runs"][name],"different F8 route pairs")
        observed=scan(args,rows,goals)
        group=score(observed)
        good=[i for i in range(len(rows)) if i not in group["outside"] and i not in metadata["local"]]
        speeds=sorted(round(observed[i][4]*HZ/(rows[i][1]-rows[i][0])) for i in good)
        result[name]=dict(**group,trace=fingerprint(observed),moving_set=len(speeds),
                          median_mm_s=speeds[len(speeds)//2] if speeds else 0)
    return result


def drive(program,root,tables,ed,seed):
    args=[program,"--data",root,"--goods",tables/"merchandise.txt","--vehicles",tables/"evehicles.txt",
          "--offer","AUTO_MECCANO","21","--race","--traffic","--seed",str(seed),
          "--radars","--fuel","--patrols","--signals"]
    trip=invoke(args+["--auto-rescue"],ed)
    for call in trip["road_calls"]:
        args.extend(["--rescue-at",str(call["tick"])])
    replay=invoke(args,ed,trip["commands"])
    require(stable(trip)==stable(replay) and trip["trajectory"]==replay["trajectory"],"patrol replay diverged")
    race=trip["race"]
    traffic=race["traffic"]
    group=traffic["patrols"]
    units=group["units"]
    require(traffic["created"]==traffic["removed"]+len(traffic["active"]) and
            traffic["created"]==sum(traffic["classes"]) and all(r[0]<0x40000000 for r in traffic["active"]),
            "police counted in traffic")
    require([u[0] for u in units]==list(range(0x40000000,0x4000000f)) and
            all(u[1]==54 and 0<=u[3]<2259 and u[5] in (-1,1) and u[6]>0 for u in units),
            "lost or stationary units")
    return dict(tick=trip["tick"],status=trip["status"],place=race["place"],paid=trip["paid_cents"],
                balance=trip["balance_micro"],integrity=trip["integrity_ppb"],hits=race["collisions"],
                tickets=len(trip["tickets"]),fines=trip["fines_micro"],rescue=len(trip["road_calls"]),
                contacts=traffic["contact_ticks"],commands=fingerprint(trip["commands"]),
                replay=fingerprint(trip["trajectory"]),fleet=fingerprint(units),min_mm=min(u[6] for u in units),
                log={k:v for k,v in group.items() if k!="units"})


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
        probes=list(grid())
        trace=query([program,"--patrol-rules"],[[len(probes)],*probes])
        expected=[decision(g,base["rules"]) for g in probes]
        require(trace==dict(profile="patrol-rules-v1",samples=expected),"different decision gates")
        paths=path_checks(program,root,ed,base)
        args=[program,"--patrol-scan","--data",root,"--vehicles",vehicles]
        scenes={name:measure(query(args,[setup]),setup) for name,setup in cases()}
        for name,row in scenes.items():
            row["passed"]=bool(scene_ok(name,row,scenes))
        runs={str(seed):drive(program,root,tables,ed,seed) for seed in SEEDS}
        results[ed]=dict(probes=len(probes),decisions=fingerprint(trace["samples"]),paths=paths,
                         scenes=scenes,runs=runs)
    return dict(program=digest(program),platform=ref.platform_of(program),reference=digest(CONTROL),results=results)


def trip_ok(row):
    log=row["log"]
    return (row["status"]=="paid" and row["place"]==4 and row["paid"]==659054 and
            row["balance"]==45187540887 and row["integrity"]==1000000000 and
            row["contacts"]==row["hits"]==0 and row["tickets"]==row["rescue"]==1 and
            row["fines"]==250000000 and row["min_mm"]>15000000 and
            log["deployed"]==15 and log["retired"]==0 and log["approaches"]>0 and log["renewed"]>0 and
            log["alerts"]==log["calls"]==log["repeats"]==log["ignored"]==1 and log["complied"]==0 and
            log["releases"]==log["activations"]>0 and 0<log["braking"]<=log["active_ticks"])


def passed(report,ed):
    group=report["results"][ed]
    return (all(r["passed"] for r in group["paths"].values()) and
            all(r["passed"] for r in group["scenes"].values()) and
            all(trip_ok(r) for r in group["runs"].values()))


def valid_hash(value):
    return isinstance(value,str) and len(value)==64 and all(c in "0123456789abcdef" for c in value)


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
        decisions=[decision(g,base["rules"]) for g in grid()]
        require(data["probes"]==len(decisions) and data["decisions"]==fingerprint(decisions),"changed gates")
        require(set(data["paths"])==set(SERIES),"missing path")
        for name,path in data["paths"].items():
            reference=base["runs"][name]
            outside=path["outside"]
            count=path["count"]
            require(count==reference["count"] and valid_hash(path["trace"]) and
                    outside==sorted(set(outside)) and all(0<=idx<count for idx in outside) and
                    0<=path["unbound"]<=len(outside) and path["within"]==count-len(outside) and
                    0<=path["stationary"]<=count and path["passed"] is (len(outside)*20<=count) and
                    path["moving_set"]==count-len(set(outside+reference["local"])) and
                    0<path["median_mm_s"]<=70000,"bad path statistics")
        scenes=data["scenes"]
        require(set(scenes)==set(dict(cases())),"missing trial")
        for name,setup in cases():
            row=scenes[name]
            require(valid_hash(row["trace"]) and len(row["last"])==9 and row["last"][0]==setup[8] and
                    all(type(x)==int and x>=0 for x in row["log"].values()) and
                    row["log"]["deployed"]==1 and row["log"]["retired"]==0 and
                    row["passed"] is bool(scene_ok(name,row,scenes)),"wrong scene verdict")
        require(set(data["runs"])==set(map(str,SEEDS)) and
                len({row["fleet"] for row in data["runs"].values()})==len(SEEDS),"missing fleet")
        for row in data["runs"].values():
            require(all(valid_hash(row[k]) for k in ("commands","replay","fleet")) and
                    all(type(x)==int and x>=0 for x in row["log"].values()) and
                    0<row["tick"] and row["log"]["active_ticks"]<=15*row["tick"],"bad replay")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for report in reports:
        validate(report)
        require(report["results"]==reports[0]["results"],"different patrol replay")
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
        print(ed,group["probes"],"decisions, paths",
              [(r["within"],r["count"]) for r in group["paths"].values()],
              "scene failures",[n for n,r in group["scenes"].items() if not r["passed"]],
              "trip failures",[n for n,r in group["runs"].items() if not trip_ok(r)])
    if args.strict and not passed(value,PRIMARY):
        raise SystemExit(2)
