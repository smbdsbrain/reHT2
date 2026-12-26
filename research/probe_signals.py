"""Independent ENV half-space, lamp and cycle probes for both supplied editions."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import struct
import subprocess

from compare_radio import fingerprint
from compare_race import ARCHIVE, EDITIONS, HZ, PRIMARY, SOURCE, TARGETS, digest, invoke, ref, require
from compare_north import sample_commands
from compare_radio import stable
from coverage_inventory import b3d
from probe_traffic import CONTROL

REPORT=ref.EVIDENCE/"signals-reht2.json"
LAMPS=[["R","R","RY","G","","Y"],["G","","Y","R","R","RY"]]


def switches(rows,raw):
    for i,(depth,name,kind,at) in enumerate(rows):
        if kind!=21 or not name.startswith("refer_TrafficLightKey"):
            continue
        require(struct.unpack_from("<3I",raw,at+56)==(6,0,18),"unexpected switch layout")
        group=-1
        lamps=[""]*6
        for d,label,k,_ in rows[i+1:]:
            if d<=depth:
                break
            if d==depth+1:
                group+=1
                require(group<18 and k==5,"unexpected lamp")
            if k==40 and label.startswith("TLGlow"):
                require(group>=0,"lamp outside switch")
                lamps[group//3]+=label[-1]
        require(group==17 and lamps in LAMPS,"unknown sequence")
        yield int(name[-1]),LAMPS.index(lamps)


def time_scale(king,edition):
    # A read-only check at the clock operator in the two archived builds.
    # Require the divisor and file-backed PE section before reading the double.
    data=king.read_bytes()
    op={"steam":0xce190,"gog":0xce1c0}[edition]
    pe,=struct.unpack_from("<I",data,60)
    require(data[pe:pe+4]==b"PE\0\0" and struct.unpack_from("<I",data,op+15)==(12,),"wrong clock")
    count,=struct.unpack_from("<H",data,pe+6)
    size,=struct.unpack_from("<H",data,pe+20)
    base,=struct.unpack_from("<I",data,pe+52)
    source,=struct.unpack_from("<I",data,op+4)
    for i in range(count):
        addr,length,start=struct.unpack_from("<3I",data,pe+24+size+i*40+12)
        pos=source-base-addr
        if 0<=pos<=length-8:
            factor,=struct.unpack_from("<d",data,start+pos)
            require(factor==.4,"unexpected clock rate")
            return round(HZ/factor)
    raise ValueError("unmapped clock")


def catalogue(root,ed):
    common=root/"COMMON"/"COMMON.B3D"
    names={name for _,name,k,_ in b3d(common)[0] if k==21 and name.startswith("TrafficLightKey")}
    require(names=={"TrafficLightKey0","TrafficLightKey1"},"unknown light set")
    hashes={}
    arms=[]
    visual=Counter()
    changed=[]
    for f in sorted((root/"ENV").glob("*"),key=lambda p:p.name.lower()):
        if f.suffix.lower()!=".b3d":
            continue
        hashes[f.name.lower()]=digest(f)
        raw=f.read_bytes()
        rows=b3d(f)[0]
        visual.update(switches(rows,raw))
        stack=[]
        prior=None
        for depth,name,kind,at in rows:
            stack=stack[:depth]+[(name,kind,at)]
            if kind!=13 or struct.unpack_from("<I",raw,at+56)!=(29,):
                continue
            room=stack[0][0]
            require(depth==8 and [r[1] for r in stack]==[19]+[9]*7+[13],"invalid split depth")
            code,n=struct.unpack_from("<II",raw,at+60)
            if code>=40:
                require(prior is None and code in (40,41) and not n,"invalid exit")
                prior=stack[-2][2],code
                continue
            require(prior==(stack[-2][2],40+code%10) and n==4,"missing exit")
            prior=None
            *bounds,line=[struct.unpack_from("<4f",raw,pos+56) for _,_,pos in stack[1:-1]]
            parameter=struct.unpack_from("<4f",raw,at+68)
            require(line[:3]==parameter[:3] and abs(math.hypot(*line[:2])-1)<1e-5,"wrong orientation")
            if parameter!=line:
                changed.append([room,code,round(parameter[3]-line[3])])
            arms.append((room,code,bounds,line,parameter))
        require(prior is None,"dangling exit")
    require(len(hashes)==39,"wrong map set")
    rooms=Counter(room for room,*_ in arms)
    step=time_scale(root/"king.exe",ed)
    evidence=dict(king=digest(root/"king.exe"),env=fingerprint(hashes),common=digest(common),step=step,
                  rooms=len(rooms),arms=len(arms),changed=sorted(changed),lamps=LAMPS,
                  channels=[[visual[c,i] for i in range(2)] for c in range(2)])
    require(set(rooms.values())=={4},"missing arm")
    return arms,evidence


def schedule(tick,step,code):
    phase=int(tick//step)%12
    flash=int(tick//(HZ//2))%2
    frames=[(0,3)]*4+[(flash,3+flash),(2,5)]+[(3,0)]*4+[(3+flash,flash),(5,2)]
    direct=code in (0,11,20,31)
    return [phase,*frames[phase]],int((6<=phase<=10)==direct)


def point(bounds,line,distance):
    # Intersect the two sector boundaries, then go back along the normal.
    (a,b,_,c),(d,e,_,f)=bounds[-2:]
    x,y=(b*f-e*c)/(a*e-d*b),(c*d-a*f)/(a*e-d*b)
    nx,ny,_,w=line
    scale=(x*nx+y*ny+w+distance)/(nx*nx+ny*ny)
    x,y=x-scale*nx,y-scale*ny
    require(all(ax*x+ay*y+k>.001 for ax,ay,_,k in bounds),"synthetic ray outside approach")
    return x,y


def rays(arms,step):
    # Check both sides of every flash boundary, including the wrap.
    edges=sorted({t+delta for t in range(0,12*step+1,HZ//2) for delta in (-1,0) if t+delta>=0})
    for room,code,bounds,line,parameter in arms:
        yaw=math.atan2(line[1],line[0])
        x,y=point(bounds,line,5)
        for t in edges:
            frames,allowed=schedule(t,step,code)
            signed=round(1000*(5+line[3]-parameter[3]))
            yield (room,x,y,0,yaw,t),frames+[code,5000,signed,allowed]
        before=schedule(0,step,code)[0]
        yield (room,x,y,0,yaw+math.pi,0),before
        yield (room,*point(bounds,line,-1),0,yaw,0),before
        yield ("unknown",x,y,0,yaw,0),before
        yield (room,x-2000*line[0],y-2000*line[1],0,yaw,0),before


def reference(root,ed):
    arms,evidence=catalogue(root,ed)
    entries,expected=zip(*rays(arms,evidence["step"]))
    evidence.update(samples=len(expected),inputs=fingerprint(entries),outputs=fingerprint(expected))
    return evidence,entries,expected


def scan(program,root,ed):
    evidence,entries,expected=reference(root,ed)
    data=str(len(entries))+"\n"+"\n".join(" ".join(map(str,row)) for row in entries)+"\n"
    child=subprocess.run([program,"--signal-scan","--data",root],input=data.encode(),capture_output=True,timeout=60)
    require(not child.returncode and not child.stderr,"scan failed")
    result=json.loads(child.stdout)
    require(result["rooms"]==evidence["rooms"] and result["profile"]=="signal-v1" and
            len(result["samples"])==len(expected),"wrong sample count")
    for row,want,actual in zip(entries,expected,result["samples"]):
        if actual!=want:
            raise ValueError(f"{row}: expected {want}, got {actual}")
    return evidence

ROLES=("player","rivals","traffic")
TRIALS={mode+str(offset):(mode,offset) for mode in ("solo","race") for offset in range(0,3600,900)}


def check_time(state,tick,offset):
    expected=schedule(tick+offset,300,0)[0]
    require(state["rooms"]==54 and state["offset"]==offset and
            [state["phase"],*state["frames"]]==expected,"wrong lamp time")


def replay(args,pilot,offset):
    base=list(args)
    for call in pilot["road_calls"]:
        base+=["--rescue-at",str(call["tick"])]
    tx="\n".join(sample_commands(pilot["commands"],set()))+"\n"
    child=subprocess.run(base+["--player"],input=tx.encode(),capture_output=True,timeout=120)
    require(child.returncode==0 and not child.stderr,"failed signal replay")
    *frames,last=child.stdout.splitlines()
    require(stable(json.loads(last))==stable(pilot),"different keyboard replay")
    rows=[]
    previous=[0,0,0]
    for s in map(json.loads,frames):
        tick=s["race"]["world_tick"]
        state=s["race"]["traffic"]["signals"]
        check_time(state,tick,offset)
        player=state["player"]
        now=[player[k] for k in ("stops","restarts","crossed")]
        if now!=previous:
            rows.append([tick,*now,round(s["speed_m_s"]*1000),s["progress_mm"]])
            previous=now
    return rows


def verdict(key,row):
    mode,offset=TRIALS[key]
    state=row["signals"]
    check_time(state,row["world_tick"],offset)
    require(row["mode"]==mode and row["paid"] and 0<row["tick"]<=row["world_tick"] and
            len(row["controls"])==64 and 0<=row["integrity"]<=10**9 and
            len(row["finishes"])==(5 if mode=="race" else 0) and
            all(0<=t<=row["world_tick"] for t in row["finishes"]) and
            0<=row["contacts"]<=row["contact_ticks"] and row["collisions"]>=0,"wrong signal run")
    for role in ROLES:
        r=state[role]
        require(0<=r["forbidden"]<=r["crossed"] and
                0<=r["restarts"]<=r["stops"]<=r["waiting_ticks"] and
                all(type(n)==int for n in r.values()),"impossible signal counts")
        if role=="rivals" and mode=="solo":
            require(not any(r.values()),"rival in solo run")
    p=state["player"]
    if offset==0:
        prior=[0]*6
        for line in row["replay"]:
            require(len(line)==6 and prior[0]<line[0]<=row["tick"] and
                    all(0<=line[k]-prior[k]<=1 for k in range(1,4)) and
                    0<=line[2]<=line[1] and -5000<line[4]<50000 and
                    line[5]>=prior[5]-10 and line[1:4]!=prior[1:4],"invalid replay event")
            prior=line
        require(prior[1:4]==[p["stops"],p["restarts"],p["crossed"]],"truncated replay")
    else:
        require("replay" not in row,"wrong replay trial")
    return (not row["collisions"] and row["integrity"]==10**9 and row["contact_ticks"]<HZ and
            all(row["finishes"]) and all(state[k]["forbidden"]==0 for k in ROLES) and
            p["crossed"]==5 and p["stops"]==p["restarts"]>0 and
            state["traffic"]["crossed"]>0 and state["traffic"]["restarts"]>0 and
            (mode=="solo" or (state["rivals"]["crossed"]==22 and state["rivals"]["restarts"]>0)))


def run(program,tables,stage):
    goods=tables/"merchandise.txt"
    vehicles=tables/"evehicles.txt"
    require(digest(goods)==ref.load(SOURCE)["goods"] and digest(vehicles)==ref.load(CONTROL)["vehicles"],
            "different vehicle tables")
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        groups={}
        results[ed]=dict(scan=scan(program,root,ed),runs=groups)
        for key,(mode,offset) in TRIALS.items():
            args=[program,"--data",root,"--goods",goods,"--vehicles",vehicles,"--offer","AUTO_MECCANO","21",
                  "--"+mode,"--traffic","--signals","--signal-offset",str(offset),"--fuel","--radars","--seed","42"]
            pilot=invoke(args+["--auto-rescue"],ed)
            race=pilot["race"]
            traffic=race["traffic"]
            row=groups[key]=dict(mode=mode,tick=pilot["tick"],paid=pilot["delivered"],world_tick=race["world_tick"],
                                 finishes=[r["finish"] for r in race["rivals"]],controls=fingerprint(pilot["commands"]),
                                 integrity=pilot["integrity_ppb"],collisions=race["collisions"],
                                 contacts=traffic["contacts"],contact_ticks=traffic["contact_ticks"],
                                 signals=traffic["signals"])
            if not offset:
                row["replay"]=replay(args,pilot,offset)
            row["passed"]=verdict(key,row)
    return dict(platform=ref.platform_of(program),program=digest(program),results=results)


def validate(report):
    results=report["results"]
    require(set(results)==set(EDITIONS),"missing edition")
    for ed,record in results.items():
        control=record["scan"]
        original=ref.load(ref.EVIDENCE/f"freight-{ed}.json")
        require(control["king"]==original["inputs"]["king.exe"],"wrong reference executable")
        require(control["rooms"]==54 and control["arms"]==216 and control["samples"]==27000 and
                control["lamps"]==LAMPS and control["step"]==300 and control["channels"]==[[69,72],[20,20]]
                and control["changed"]==[["room_dq_013",0,-500],["room_dq_013",20,500]],"unexpected dataset")
        for field in ("king","env","common","inputs","outputs"):
            require(len(control[field])==64 and int(control[field],16)>0,"invalid source hash")
        require(set(record["runs"])==set(TRIALS),"missing phase control")
        for key,row in record["runs"].items():
            require(row["passed"]==verdict(key,row),"changed verdict")
    if "programs" in report:
        require(set(report["programs"])==TARGETS and
                report["programs"]==ref.load(ref.EVIDENCE/"traffic-reht2.json")["programs"],"different builds")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"different signal result")
    return dict(programs={r["platform"]:r["program"] for r in reports},results=reports[0]["results"])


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
    cli.add_argument("--verify-data",action="store_true",help="Rebuild static probes from the two local data sets.")
    args=cli.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"wrong output mode or stage")
    if args.program:
        require(args.tables,"missing tables")
        value=run(args.program.resolve(),args.tables,args.stage)
    else:
        value=ref.load(args.audit) if args.audit else merge(args.merge)
    validate(value)
    if args.verify_data:
        for edition,record in value["results"].items():
            control,_,_=reference(ARCHIVE/edition/args.stage/"game",edition)
            require(record["scan"]==control,"signal data or reference probes changed")
    if args.out:
        args.out.write_bytes((json.dumps(value,separators=(",",":"),allow_nan=False)+"\n").encode())
    failed=False
    for ed,groups in value["results"].items():
        runs=list(groups["runs"].values())
        print(ed,groups["scan"]["samples"],"probes",sum(row["passed"] for row in runs),"/",len(runs),
              "trips, crossings",[sum(row["signals"][k]["crossed"] for row in runs) for k in ROLES])
        failed |= ed==PRIMARY and not all(row["passed"] for row in runs)
    if args.strict and failed:
        raise SystemExit(2)
