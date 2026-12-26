"""Compare queue detection and drive three vehicles through a controlled two-lane closure."""
import argparse
import json
import math
from pathlib import Path
import subprocess

from compare_radio import fingerprint
from compare_race import ARCHIVE, EDITIONS, HZ, PRIMARY, TARGETS, digest, ref, require
from probe_congestion import CONTROL, validate as source_checks
from probe_traffic import CONTROL as FLEET

REPORT=ref.EVIDENCE/"congestion-reht2.json"
# Seconds of occupancy on the left and right, then end of the run.
SCENES={"hold":(90,90,90),"free":(35,35,65),"right":(65,35,65),"left":(35,90,90)}
VARIANTS=(28,110,40)
STEP=HZ//10
RELEASE=35*HZ


def groups(data):
    limits=data["limits"]
    radius,slow=limits["radius_mm"],limits["speed_mm_s"]
    cases=[]
    for frames in data["groups"].values():
        for n,bodies in frames:
            cases.append(([[x,y,z,0,1] for kind,x,y,z in bodies],n))
    for height in (0,100,20000):
        for gap in (radius-1,radius,radius+1):
            for speed in (0,slow-1,slow,slow+1):
                for present in (0,1):
                    bodies=[[0,0,0,0,1],[gap,0,height,speed,present],[gap+1000,0,height,0,1]]
                    close=gap**2+height**2<radius**2
                    count=(3 if close else 2) if present and speed<slow else 0
                    cases.append((bodies,count))
    cases.extend([([],0),([[0,0,0,0,1]],0),
                  ([[x,0,0,0,1] for x in (0,500,50000,51000)],4)])
    expected=[[n,int(n>=limits["minimum"])] for _,n in cases]
    request=[str(len(cases))]
    for rows,n in cases:
        request.append(str(len(rows)))
        request.extend(" ".join(map(str,row)) for row in rows)
    return "\n".join(request)+"\n",dict(period=limits["period_ticks"],groups=expected)


def invoke(args,request):
    reply=subprocess.run(args,input=request.encode(),capture_output=True,timeout=30)
    require(not reply.returncode and not reply.stderr,"queue scan failed")
    return json.loads(reply.stdout)


def measure(trace,mode):
    """Test progress on each original identity, even after it passes the obstacle."""
    end=SCENES[mode][2]*HZ
    require(len(trace)==end//STEP+1,"shortened queue")
    last=None
    phases=[[],[],[]]
    peak=[0,0,0]
    starts=[None]*3
    moved=[None]*3
    clear=[None]*3
    alert=[None]*3
    for index,row in enumerate(trace):
        tick,samples,near,episodes,horns,detours,returns,contacts,*vehicles=row
        require(tick==index*STEP and samples==tick//1104 and 0<=near<=5 and
                0<=episodes<=samples and len(vehicles)==3 and 0<=returns<=detours and
                all(type(n)==int and n>=0 for n in row[:8]),"invalid queue counters")
        if last:
            require(all(row[k]>=last[k] for k in range(3,8)) and
                    (tick%1104==0 or row[2:4]==last[2:4]),"counter or scheduler drift")
        for i,car in enumerate(vehicles):
            serial,live,travel,speed,wait,signal,offset,x,y=car
            require(all(type(n)==int for n in car) and serial==i+1 and live==1 and
                    0<=speed<=28000 and 0<=wait<=tick and signal in (0,1,-1) and 0<=offset<=4000,
                    "changed queue participant")
            if last:
                before=last[8+i]
                require(0<=travel-before[2]<=2802 and abs(before[6]-offset)<=255 and
                        math.dist(car[-2:],before[-2:])<4200,"discontinuous motion")
            if wait>=5*HZ and alert[i] is None:
                alert[i]=tick
            if not phases[i] or phases[i][-1]!=signal:
                phases[i].append(signal)
            peak[i]=max(peak[i],offset)
            if tick>=20*HZ and (tick<=RELEASE or mode=="hold"):
                require(speed==offset==signal==0 and travel==trace[20*HZ//STEP][8+i][2],
                        "movement into closure")
            if tick>RELEASE:
                advance=travel-trace[RELEASE//STEP][8+i][2]
                if starts[i] is None and advance>=100:
                    starts[i]=tick-RELEASE
                if moved[i] is None and advance>=12000:
                    moved[i]=tick-RELEASE
                # Start coordinates are 60, 38 and 16 m. Require all cabs
                # 15 m past the obstruction and back in the right lane.
                if clear[i] is None and travel>=(80+22*i)*1000 and not offset:
                    clear[i]=tick-RELEASE
        last=row
    require(trace[1104//STEP][2:4]==[5,1] and trace[RELEASE//STEP][3:8]==[1,3,0,0,0] and
            all(t and t<=RELEASE for t in alert),"missing alert or early bypass")
    return dict(horns=last[4],detours=last[5],returns=last[6],contacts=last[7],
                neighbours=last[2],episodes=last[3],alerts=alert,starts=starts,
                moved=moved,clear=clear,peak=peak,signals=phases)


def passed(mode,r):
    if r["contacts"] or r["episodes"]!=1:
        return False
    if mode=="hold":
        return (r["horns"]==3 and r["neighbours"]==5 and all(v is None for v in r["starts"]) and
                not r["detours"] and not any(r["peak"]) and r["signals"]==[[0]]*3)
    if r["neighbours"]>2 or not all(r["moved"]) or not all(r["clear"]):
        return False
    if mode=="left":
        return (r["signals"]==[[0,1,0,-1,0]]*3 and r["peak"]==[4000]*3 and
                r["detours"]==r["returns"]==3 and max(r["clear"])<=50*HZ)
    return (not r["detours"] and not any(r["peak"]) and r["signals"]==[[0]]*3 and
            max(r["moved"])<=10*HZ and max(r["clear"])<=20*HZ)


def run(program,tables,stage):
    vehicles=tables/"evehicles.txt"
    require(digest(vehicles)==ref.load(FLEET)["vehicles"],"different fleet")
    control=ref.load(CONTROL)
    source_checks(control)
    results={}
    for ed in EDITIONS:
        tx,expected=groups(control["editions"][ed])
        observed=invoke([program,"--congestion-scan"],tx)
        require(observed==expected,"threshold or geometry mismatch")
        tests={}
        for variant in VARIANTS:
            for mode,times in SCENES.items():
                request=" ".join(map(str,[734,1,variant,*[t*HZ for t in times]]))+"\n"
                sample=invoke([program,"--jam-scan","--data",ARCHIVE/ed/stage/"game","--vehicles",vehicles],request)
                require(sample["profile"]=="queue-v1" and sample["walls"]==22786 and
                        sample["goal"]==208,"different test road")
                trace=sample["samples"]
                result=measure(trace,mode)
                tests[f"{variant}-{mode}"]=dict(result=result,passed=passed(mode,result),trace=fingerprint(trace))
        results[ed]=dict(probes=len(expected["groups"]),geometry=fingerprint(observed),cases=tests)
    return dict(reference=digest(CONTROL),platform=ref.platform_of(program),program=digest(program),results=results)


def validate(report):
    control=ref.load(CONTROL)
    source_checks(control)
    require(set(report["results"])==set(EDITIONS) and report["reference"]==digest(CONTROL),"wrong archive")
    if "programs" in report:
        require(set(report["programs"])==TARGETS,"missing build")
    for ed,record in report["results"].items():
        _,expected=groups(control["editions"][ed])
        require(record["probes"]==len(expected["groups"]) and record["geometry"]==fingerprint(expected),
                "different congestion tests")
        cases=record["cases"]
        require(set(cases)=={f"{v}-{key}" for v in VARIANTS for key in SCENES},"missing closure")
        for key,row in cases.items():
            mode=key.split("-")[1]
            r=row["result"]
            require(len(row["trace"])==64 and int(row["trace"],16)>0 and
                    all(len(r[x])==3 for x in ("alerts","starts","clear","moved","peak","signals")) and
                    all(5*HZ<=t<=RELEASE and t%STEP==0 for t in r["alerts"]) and
                    0<=r["returns"]<=r["detours"]<=r["horns"] and r["horns"]>=3 and
                    r["contacts"]>=0 and 0<=r["neighbours"]<=5,"invalid queue metrics")
            for a,b,c in zip(r["starts"],r["moved"],r["clear"]):
                require((a is None and b is None and c is None) or
                        (a and b and c and 0<a<=b<=c<=HZ*SCENES[mode][2]-RELEASE and
                         all(v%STEP==0 for v in (a,b,c))),"unordered progress")
            require(row["passed"]==passed(mode,r),"wrong closure verdict")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for report in reports:
        validate(report)
        require(report["results"]==reports[0]["results"],"different queue replay")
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
        rows=group["cases"]
        print(ed,group["probes"],"groups, failures",[k for k,r in rows.items() if not r["passed"]])
    if args.strict and not all(r["passed"] for r in value["results"][PRIMARY]["cases"].values()):
        raise SystemExit(2)
