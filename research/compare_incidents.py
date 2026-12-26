"""Reproduce background collisions, backouts, return to the scene and water gates."""
import argparse
import json
import math
from pathlib import Path
import subprocess

from compare_radio import fingerprint
from compare_race import ARCHIVE, EDITIONS, HZ, PRIMARY, TARGETS, digest, ref, require
from probe_incidents import CONTROL, validate as original, water_cases, zones
from probe_traffic import CONTROL as FLEET

REPORT=ref.EVIDENCE/"incidents-reht2.json"
STEP=HZ//10


def trials():
    # Vehicle variants, start speeds, obstruction and observer schedule.
    # No contact tick, impulse or action is provided to the engine.
    for variant in (28,40,110):
        for key,hold,away,leave,back in [
                ("free",0,0,0,0),("held",1800,0,0,0),
                ("return",1800,300,480,1440),("far",1800,720,300,1440)]:
            yield f"{variant}-{key}",[variant,variant,0,20000,hold,away,leave,back,3600]
    yield "miss",[28,28,0,17500,0,0,0,0,3600]
    yield "light",[28,28,0,19700,0,0,0,0,3600]
    yield "heavy-rear",[28,110,0,22000,1800,0,0,0,3600]
    yield "heavy-front",[110,28,0,22000,1800,0,0,0,3600]
    yield "moving",[40,40,2000,23500,1800,0,0,0,3600]


def invoke(cmd,request):
    run=subprocess.run(cmd,input=request.encode(),capture_output=True,timeout=60)
    require(not run.returncode and not run.stderr,"incident scan failed")
    return json.loads(run.stdout)


def measure(trace,setup):
    require(trace["profile"]=="incident-v1" and trace["walls"]==22786 and trace["goal"]==208,
            "different test road")
    samples=trace["samples"]
    counts=trace["incidents"]
    require(counts["episodes"]==counts["pairs"] and counts["episodes"]<=1,"multiple impact episodes")
    require(not trace["observer_hits"] and not trace["obstacle_hits"] and
            not counts["barriers"] and not counts["submerged"],"unrelated impact or loss")
    _,_,lead,follow,until,away,leave,back,end=setup
    require([r[4] for r in samples[0][6:]]==[lead,follow],"wrong entry velocity")
    hit=counts["last"]
    contact=hit[0] if hit else 0
    ticks=set(range(0,end+1,STEP))|{contact,leave,back,until,end}
    require([row[0] for row in samples]==sorted(ticks),"missing or duplicate samples")
    stopped=[None,None]
    reversed_at=[]
    start_xy=None
    reverse_mm=0
    end_ids=[]
    leave_ids=[]
    back_ids=[]
    previous=None
    for row in samples:
        tick,pairs,walls,removed,water,distance,front,rear=row
        require(pairs==int(bool(contact) and tick>=contact) and walls==water==0 and
                distance==(away if leave<=tick<back else 0),"unreported incident")
        far=away>700 and tick>=leave
        require(removed==(2 if far else 0),"wrong retirement")
        for i,v in enumerate((front,rear)):
            serial,live,local,s,speed,phase,partner,x,y=v
            require(all(type(k)==int for k in v) and live in (0,1) and local in (0,1)
                    and -8500<=speed<=28000 and 0<=phase<=5 and s>=0,"invalid car")
            if far:
                require((not live or serial>2) and not phase and not partner,"resurrected participant")
                continue
            require(serial==i+1 and live and (partner==2-i if phase else partner==0),
                    "lost identity or wrong collision partner")
            require(not phase or (contact and tick>=contact),"reaction before impact")
            if not previous:
                require(not s and not phase,"incorrect initial state")
                continue
            prior=previous[6+i]
            dt=tick-previous[0]
            require(abs(s-prior[3])<=28000*dt/HZ+2 and math.dist(v[-2:],prior[-2:])<4200,
                    "discontinuous displacement")
            if speed<0 or s<prior[3]:
                require(i==1 and phase in (3,5) and speed<=0,"unexpected reverse")
            if contact and tick>=contact and abs(speed)<=200 and stopped[i] is None:
                stopped[i]=tick
            if phase==3:
                require(i==1 and speed<=0,"wrong reversing vehicle")
                if not reversed_at:
                    start_xy=prior[3],prior[-2:]
                reversed_at.append(tick)
            if start_xy and i==1 and speed<0:
                require(abs(math.dist(start_xy[1],(x,y))-(start_xy[0]-s))<=4,"cab did not back up")
                reverse_mm=max(reverse_mm,start_xy[0]-s)
        if away and tick==leave:
            leave_ids=[v[0] if v[1] else 0 for v in (front,rear)]
        if away and tick==back:
            back_ids=[v[0] if v[1] else 0 for v in (front,rear)]
        if away and leave<=tick<back:
            require(not front[2] and not rear[2],"observer is still local")
        if away==300 and tick==back:
            require(front[2]==rear[2]==1,"not reactivated on return")
        previous=row
    for car in samples[-1][6:]:
        end_ids.append(car[0] if car[1] else 0)
    require(not reversed_at or reversed_at==list(range(reversed_at[0],reversed_at[-1]+1,STEP)),
            "reverse was interrupted")
    return dict(masses_g=trace["masses_g"],impact=hit,touches=trace["contact_ticks"],
                stops=counts["stops"],stopped=stopped,backouts=counts["backouts"],
                reverse_at=reversed_at[0] if reversed_at else 0,reverse_ticks=len(reversed_at)*STEP,
                reverse_mm=reverse_mm,interrupted=counts["interrupted"],resumed=counts["resumed"],
                withdrawn=counts["withdrawn"],leave=leave_ids,back=back_ids,ids=end_ids,
                distance=[v[3] for v in samples[-1][6:]],speed=[v[4] for v in samples[-1][6:]],
                pairs=counts["pairs"],episodes=counts["episodes"],trace=fingerprint(trace))


def passed(name,row,limits):
    hit=row["impact"]
    mild=name in ("miss","light")
    far=name.endswith("-far")
    if row["interrupted"] or not row["pairs"]==row["touches"]==row["episodes"]==int(name!="miss"):
        return False
    if name!="miss":
        if not hit or not 0<hit[0]<300 or hit[1:3]!=[1,2] or hit[3]<=0:
            return False
        for mass,dv in zip(row["masses_g"],hit[4:6]):
            if abs(hit[3]*1000/mass-dv)>.51 or (dv>2000)==mild:
                return False
    elif hit is not None:
        return False
    if far:
        return (row["withdrawn"]==2 and not row["resumed"] and not row["backouts"] and
                not row["reverse_ticks"] and not row["reverse_mm"] and not row["reverse_at"] and
                row["leave"]==[0,0] and all(i==0 or i>2 for i in row["ids"]+row["back"]))
    if name.endswith("-return") and not row["leave"]==row["back"]==[1,2]:
        return False
    if row["ids"]!=[1,2] or row["withdrawn"] or min(row["distance"])<120000 or min(row["speed"])<=0:
        return False
    if row["stops"]!=row["resumed"] or row["stops"]!=(0 if mild else 2):
        return False
    if not mild and not all(s and 0<s-hit[0]<3*HZ for s in row["stopped"]):
        return False
    if name.endswith(("-held","-return")) or name in ("heavy-rear","moving"):
        return (row["backouts"]==1 and row["reverse_at"]-row["stopped"][1]>=limits["delay_ticks"]-STEP
                and row["reverse_ticks"]==limits["reverse_ticks"] and 2000<row["reverse_mm"]<20000)
    return row["backouts"]==row["reverse_mm"]==row["reverse_ticks"]==row["reverse_at"]==0


def run(program,tables,stage):
    vehicles=tables/"evehicles.txt"
    require(digest(vehicles)==ref.load(FLEET)["vehicles"],"different fleet")
    control=ref.load(CONTROL)
    original(control)
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        base=control["editions"][ed]
        water,env=zones(root)
        tx,expected=water_cases(water,base["rules"]["lower_mm"])
        require(env==base["env"] and fingerprint(tx)==base["request"] and
                fingerprint(expected)==base["response"],"changed event data")
        check=invoke([program,"--water-scan","--data",root],tx)
        require(check==expected,"water-level mismatch")
        tests={}
        for name,setup in trials():
            request=" ".join(map(str,[734,1,*setup]))+"\n"
            trace=invoke([program,"--incident-scan","--data",root,"--vehicles",vehicles],request)
            result=measure(trace,setup)
            tests[name]=dict(result=result,passed=passed(name,result,base["rules"]))
        results[ed]=dict(probes=len(check["samples"]),water=fingerprint(check),
                         triggered=sum(check["samples"]),cases=tests)
    return dict(reference=digest(CONTROL),platform=ref.platform_of(program),program=digest(program),results=results)


def validate(report):
    control=ref.load(CONTROL)
    original(control)
    require(set(report["results"])==set(EDITIONS) and report["reference"]==digest(CONTROL),"wrong archive")
    if "programs" in report:
        require(set(report["programs"])==TARGETS and len(set(report["programs"].values()))==3,"missing build")
    else:
        require(report["platform"] in TARGETS and len(report["program"])==64,"invalid build")
    for edition,group in report["results"].items():
        source=control["editions"][edition]
        require(group["probes"]==source["probes"] and group["water"]==source["response"] and
                group["triggered"]==660,"missing water samples")
        rows=group["cases"]
        require(set(rows)==set(dict(trials())),"missing trial")
        for name,trial in rows.items():
            r=trial["result"]
            require(len(r["trace"])==64 and all(c in "0123456789abcdef" for c in r["trace"]),
                    "bad trace hash")
            require(all(type(r[k])==int and r[k]>=0 for k in ("pairs","episodes","touches","stops","backouts",
                    "reverse_at","reverse_ticks","reverse_mm","interrupted","resumed","withdrawn")),"bad counter")
            require(all(len(r[k])==2 for k in ("masses_g","ids","distance","speed","stopped")) and
                    all(100000<=n<=100000000 for n in r["masses_g"]) and
                    (not r["impact"] or len(r["impact"])==8),"invalid trial fields")
            require(trial["passed"] is passed(name,r,source["rules"]),"wrong recovery verdict")
        for variant in (28,40,110):
            normal,away=[rows[f"{variant}-{mode}"]["result"] for mode in ("held","return")]
            require(normal["impact"]==away["impact"] and normal["trace"]!=away["trace"],
                    "changing the observer affected an earlier crash")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for report in reports:
        validate(report)
        require(report["results"]==reports[0]["results"],"different incident replay")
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
        print(ed,group["probes"],"height probes, failures",[k for k,r in group["cases"].items() if not r["passed"]])
    if args.strict and not all(r["passed"] for r in value["results"][PRIMARY]["cases"].values()):
        raise SystemExit(2)
