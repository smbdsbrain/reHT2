"""TRAFFIC-12. Verify independent worksite anchors, actors and event clocks."""
import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import re
import struct

from compare_radio import fingerprint
from compare_race import ARCHIVE, EDITIONS, HZ, SERIES, SOURCE, digest, ref, require, xai
from coverage_inventory import b3d
from probe_incidents import CONTROL as INCIDENTS, image
from probe_traffic_targets import catalogue
from reference.waybill import anm

CONTROL=ref.EVIDENCE/"roadworks-original.json"
ORDER=[f"OBST_{name}_{n+1}" for name,k in zip(("AB","AC","AW","AX","BB","BD","DA"),(5,3,1,2,1,2,3))
       for n in range(k)]
KEYS={"K_CLOSE_BB0":12,"CLOSE_BD_L":13,"CLOSE_BD_R":14,"CLOSE_BD_L_BE":13}
UNITS={12:[511,512],13:[539],14:[538]}
BASE=[759,760]


def rules(game,edition):
    known,u,match,ptr,real,target=image(game,edition)
    data=game.read_bytes()
    start={"steam":0x34a00,"gog":0x34ae0}[edition]
    task=start+0x52c
    for at,name in ((start,b"pos_work_dr_33"),(start+23,b"pos_work_dr_37"),(task,b"ObstaclesTask")):
        match(at,"68")
        require(data.startswith(name+b"\0",ptr(at+1)),"unrelated task or roller")
    require(target(start+14)==target(start+37),"changed roller placement")
    match(task+0x57,"b92c010000f7f1")
    match(task+0x60,"81c258020000")
    match(task+0x71,"68")
    pick=ptr(task+0x72)
    gate=target(pick+0x27)
    require(gate==target(pick+0xa8),"different candidate filter")
    match(pick+0xe2,"d9fadc1d")
    match(pick+0xea,"dfe0ddd8f6c441ddd87411")
    match(gate+0x68,"d9fadc1d")
    match(gate+0x70,"ddd8dfe0ddd8f6c441ddd875")
    match(pick+0xf6,"83fb050f8c")
    return dict(exe=known,task=task,selection=pick,gate=gate,activation=target(pick+0x107),
                period=u(task+0x62),modulus=u(task+0x58),player_m=real(gate+0x6c),
                prior_m=real(pick+0xe6),attempts=data[pick+0xf8])


def group(data,group_id,item):
    i=data.index(group_id)
    size=struct.unpack_from("<I",data,i+4)[0]
    end=i+8+size
    require(end<=len(data) and data.count(group_id)==1,"invalid event group")
    p=i+8
    while p<end:
        tag,n=struct.unpack_from("<4sI",data,p)
        require(tag==item and n and p+8+n<=end,"wrong event record")
        yield data[p+8:p+8+n]
        p+=(n+11)//4*4
    require(p==end,"bad padding")


def active(data):
    flags=[]
    for i,rec in enumerate(group(data,b"OBSS",b"OBST")):
        require(i<len(ORDER) and len(rec)==15 and rec[:4]==struct.pack("<I",10)
                and rec[4:14]==ORDER[i].encode()+b"\0" and rec[-1] in (0,1),"invalid obstacle")
        flags.append(rec[-1])
    require(len(flags)==17 and sum(flags)<=1,"overlapping closures")
    return flags.index(1)+1 if any(flags) else 0


def rollers(data,animation,nodes):
    units=[]
    for row in group(data,b"PRSS",b"PRNT"):
        if not struct.unpack_from("<I",row)[0]&1024:
            continue
        flags,a,b,n,uid,*point=struct.unpack_from("<5i3d",row)
        require(len(row)==89 and flags==1152 and (a,b)==(-1,-1) and 0<=n<len(nodes)
                and uid==272000+len(units) and struct.unpack_from("<I",row,85)[0]==58,
                "unexpected work unit")
        require(nodes[n][2].startswith("pos_work_") and math.dist(nodes[n][3],point)<.001,
                "displaced roller")
        units.append(n)
    records=[]
    for mark in re.finditer(rb"Katok\0",animation):
        require(mark.start()>=139,"truncated roller")
        records.append(struct.unpack_from("<II3s",animation,mark.start()-139))
    require(records==[(272000+i,3,nodes[n][1].encode()+b"\0") for i,n in enumerate(units)],
            "wrong animated unit")
    return units


def census(ed,nodes):
    hashes=[]
    by_file={}
    events=Counter()
    units=0
    for save in sorted((ARCHIVE/"lab").glob(ed+"-*/*.pl1"),key=lambda p:p.as_posix().lower()):
        require(save.stat().st_size<=7000000,"unexpected save size")
        raw=save.read_bytes()
        hashes.append(hashlib.sha256(raw).hexdigest())
        data=xai(raw)
        t=round(struct.unpack_from("<d",data,64)[0]*HZ)
        site=active(data)
        machines=rollers(data,anm(raw),nodes)
        require(machines==BASE+UNITS.get(site,[]),"rollers disagree with event state")
        units+=len(machines)
        events[str(site)]+=1
        by_file[save]=(t,site)
    series={}
    for name in SERIES:
        folder=ARCHIVE/"lab"/f"{ed}-{name}"
        files=[folder/"load.pl1",*sorted(folder.glob("checkpoint*.pl1"),key=lambda p:int(p.stem[10:])),
               folder/"before.pl1"]
        known=ref.load(SOURCE)["runs"][ed][name]
        chain=hashlib.sha256()
        for f in files:
            chain.update(bytes.fromhex(digest(f)))
        require(len(files)==known["samples"] and chain.hexdigest()==known["chain"],"wrong event series")
        frames=[by_file[f] for f in files]
        require(frames[0][1]==0 and all(a[0]<b[0] for a,b in zip(frames,frames[1:])),"wrong world clock")
        changes=[[t,s,left,right] for (t,left),(s,right) in zip(frames,frames[1:]) if left!=right]
        series[name]=dict(count=len(frames),changes=changes,chain=fingerprint(frames))
    return dict(frames=len(hashes),chain=fingerprint(hashes),counts=dict(sorted(events.items())),
                rollers=units,series=series)


def mm(x):
    return [int(math.copysign(math.floor(abs(a)*1000+.5),a)) for a in x]


def markers(folder):
    result={str(k):dict(signs=[],workers=[],welds=[],barriers=0) for k in UNITS}
    hashes={}
    doors=[]
    for zone in ("bb","bd","be"):
        f=folder/(zone+".b3d")
        hashes[zone]=digest(f)
        rows=b3d(f)[0]
        b=f.read_bytes()
        def string(at):
            return b[at:at+32].split(b"\0",1)[0].decode("ascii")
        def number(at):
            return struct.unpack_from("<I",b,at)[0]
        def point(at):
            return mm(struct.unpack_from("<3f",b,at))
        spaces={s:point(a+76) for d,s,k,a in rows if not d and k==24}
        roots={s:i for i,(d,s,k,a) in enumerate(rows) if not d and k==4}
        parents=[]
        for d,s,k,a in rows:
            parents=parents[:d]+[(s,k)]
            name=next((x.removeprefix("refer_") for x,t in parents if t==21
                       and x.removeprefix("refer_") in KEYS),None)
            if not name:
                continue
            entry=result[str(KEYS[name])]
            if k==21 and s in KEYS:
                require(number(a+56)==2,"wrong selector size")
                doors.append(s)
            if k==40:
                effect=string(a+88)
                if effect=="$$People":
                    entry["workers"].append(point(a+40))
                if effect=="$$WeldingSparkles":
                    require(number(a+128)==6,"missing spark origin")
                    entry["welds"].append(point(a+132))
            if k==18:
                anchor,model=string(a+56),string(a+88)
                if model.startswith("e_"):
                    continue
                require(anchor==model+"Space" and anchor in spaces and model in roots,"orphan sign")
                _,_,kind,t=rows[roots[model]+2]
                require(kind==8 and 2<=number(t+56)<=4,"unknown sign mesh")
                faces=[]
                pos=t+72
                for _ in range(number(t+56)):
                    require(number(pos)<number(24) and number(pos+4) in (3,4),"unknown sign face")
                    faces.append(string(28+32*number(pos)))
                    pos+=20+number(pos+4)*4
                require("mat_Zclosed" in faces,"wrong sign face")
                entry["signs"].append(spaces[anchor])
            if k==20 and (parents[0][0].startswith("hit_obj_") or s=="sharp_hfence_"):
                count=number(a+56)
                require(2<=count<=32,"invalid barrier")
                entry["barriers"]+=count-1
    require(sorted(doors)==sorted(KEYS),"missing keys")
    for row in result.values():
        for key in ("workers","welds","signs"):
            row[key]=sorted(row[key])
    return dict(files=hashes,sites=result)

def extract(stage="lab13"):
    result={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        nodes,_,way=catalogue(root/"ENV")
        anchors={str(i):[n,mm(p)] for i,(_,_,n,p) in enumerate(nodes)
                 if n.startswith(("pos_work_","debris_"))}
        result[ed]=dict(rules=rules(root/"king.exe",ed),way=way,markers=markers(root/"ENV"),
                        anchors=anchors,saves=census(ed,nodes))
    return dict(source=digest(SOURCE),editions=result)


def validate(report):
    require(report["source"]==digest(SOURCE) and set(report["editions"])==set(EDITIONS),"unrelated archive")
    for ed,data in report["editions"].items():
        known=ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"]
        steam=ed=="steam"
        shift=0 if steam else 0xe0
        require(data["rules"]==dict(exe=known,task=0x34f2c+shift,selection=0x2b3a0+shift,
                gate=0x2b2d0+shift,activation=0x2b170+shift,period=600,modulus=300,player_m=500.,
                prior_m=500.,attempts=5),"different schedule")
        require(data["way"]==ref.load(ref.EVIDENCE/"patrol-original.json")["editions"][ed]["way"],
                "unrelated road data")
        for idx,name in zip(BASE+[511,512,538,539],("dr_33","dr_37","bb0","bb1","bd0","bd1")):
            require(data["anchors"][str(idx)][0]=="pos_work_"+name,"lost roller")
        sites=data["markers"]["sites"]
        require(set(sites)=={"12","13","14"} and len(data["markers"]["files"])==3,"missing scene")
        for i in UNITS:
            s=sites[str(i)]
            require(s["barriers"]==(19 if i==12 else 32) and len(s["signs"])==(2 if i==12 else 1)
                    and len(s["welds"])==(2 if i==12 else 0) and len(s["workers"])==(4 if i==12 else 0)
                    and len(set(map(tuple,s["workers"])))==len(s["welds"]),"incomplete work area")
        saved=data["saves"]
        require(saved["chain"]==ref.load(INCIDENTS)["editions"][ed]["saves"]["chain"] and
                saved["frames"]==sum(saved["counts"].values())==(161 if steam else 143),"wrong F8 selection")
        n=saved["counts"]
        require([n.get(str(i),0) for i in (0,12,13,14)]==([53,0,5,38] if steam else [52,0,32,0])
                and saved["rollers"]==2*saved["frames"]+n["13"]+n.get("14",0),"different roller census")
        require(set(saved["series"])==set(SERIES),"missing route")
        for name,run in saved["series"].items():
            lo,hi,before,after=run["changes"][0]
            require(lo<600*HZ<=hi and not before and after==(14 if steam else
                    (9 if name=="wave14route" else 4)),"first event outside bracket")
            require(run["count"]==ref.load(SOURCE)["runs"][ed][name]["samples"],"missing event sample")


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--out",type=Path)
    cli.add_argument("--stage",default="lab13")
    cli.add_argument("--audit",action="store_true")
    args=cli.parse_args()
    require(args.stage.isalnum() and not (args.out and args.audit),"bad mode")
    report=ref.load(CONTROL) if args.audit else extract(args.stage)
    validate(report)
    if args.out:
        args.out.write_bytes((json.dumps(report,separators=(",",":"))+"\n").encode())
    else:
        require(report==ref.load(CONTROL),"source changed")
    for ed,data in report["editions"].items():
        print(ed,data["saves"]["frames"],"saves,",data["saves"]["rollers"],"rollers",
              [r["changes"] for r in data["saves"]["series"].values()])
