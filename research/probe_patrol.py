"""TRAFFIC-11. Read police duty thresholds, asset metadata and independent F8 samples."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path

from compare_market import samples
from compare_race import ARCHIVE, EDITIONS, SERIES, SOURCE, digest, manifests, ref, require, xai
from compare_radio import fingerprint
from coverage_inventory import b3d
from probe_incidents import CONTROL as INCIDENTS, image
from probe_traffic import CONTROL as TRAFFIC, destination
from probe_traffic_targets import catalogue

CONTROL=ref.EVIDENCE/"patrol-original.json"


def rules(game,edition):
    known,u,match,_,real,target=image(game,edition)
    driver,far,lights={"steam":(0xd1360,0x1ac4c,0xce3f6),"gog":(0xd12c0,0x1ad1c,0xce426)}[edition]
    # The driver tests condition, then the post flag and the speed of the target.
    def at(offset,pattern):
        match(driver+offset,pattern)
        return driver+offset+2
    condition=real(at(0x148,"dc1d"))
    at(0x14e,"dfe0f6c4410f85")
    at(0x159,"83bd6855000005")
    at(0x179,"a900000800")
    post=real(at(0x214,"dc1d"))
    at(0x21a,"dfe0f6c4010f84")
    speed=real(at(0x235,"dc0d"))
    at(0x23b,"ded9dfe0f6c4010f84")
    # Role, warning interval and range precede a write to the signal flag.
    at(0x32b,"8b8d6855000083f9050f85")
    at(0x33a,"8b073bc60f8e")
    at(0x344,"83f8140f8d")
    distance=real(at(0x351,"dc1d"))
    at(0x357,"dfe0f6c4010f84")
    at(0x37c,"c7859455000001000000")
    first=real(at(0x3c6,"dc05"))
    repeat=real(at(0x439,"dc05"))
    close=real(at(0x62f,"dc1d"))
    require(close==real(at(0x8b2,"dc1d")),"different close range")
    at(0x8b8,"dfe0f6c4010f84")
    slow=real(at(0x8d3,"d81d"),"<f")
    at(0x8d9,"dfe0f6c40175")
    require(real(at(0x8e4,"d81d"),"<f")==0.,"changed longitudinal test")
    brake=real(at(0x8f9,"dc1d"))
    at(0x8ff,"dfe0f6c4410f85")
    at(0x914,"83c902")
    at(0x108b,"89b594550000")
    at(0x10a6,"898d94550000")
    # In the effects consumer the structure is addressed from ESP before
    # pushing two arguments, then read while both arguments are still there.
    match(lights,"8d8424a80000005051")
    info=target(lights+27)
    match(info+200,"8b505c895608")
    match(lights+32,"8b8424b800000083c40883f805750e8b83a455000085c00f85")
    offset=u(lights+35)-u(lights+3)-8
    require(u(lights+49)==u(driver+0x37e)+16,"different signal field")
    match(far,"83785c05750edd05")
    match(far-0x1ba,"dd05")
    match(far-0x1b4,"dc1d")
    match(far-0x167,"dc0d")
    return dict(exe=known,role=5,info_offset=offset,condition=round(1000*condition),post_m=post,
                kmh=round(1/speed,8),limit=20,range_m=distance,first=first,repeat=repeat,close_m=close,
                stop_mm_s=round(slow*1000),brake_m=brake,factor=real(far+8),
                pace_floor_kmh=real(far-0x1b8)/speed,initial=real(far-0x1b2),half=real(far-0x165))


def model(file):
    found={}
    stack=[]
    for depth,name,kind,_ in b3d(file)[0]:
        stack=stack[:depth]+[(kind,name)]
        if name in ("CopSirenKey","CopLightKey"):
            require(stack[0]==(5,"BmwM5police") and kind==21 and name not in found,"invalid duty key")
            found[name]=kind
    require(len(found)==2,"missing police controls")
    return dict(trucks=digest(file),keys=sorted(found))


def patrol(entities):
    result={}
    for e in entities:
        if e["kind"]!=5:
            continue
        serial=e["_serial"]
        require(e["vehicle"]==54 and serial not in result,"unexpected police roster")
        goal=bytes(e["_destinations"])
        require((len(goal)==12 and e["_flags"]&0x80000) or len(goal) in (48,84),"bad destination")
        result[serial]=(goal,e["xyz"],e["_flags"])
    require(set(result)==set(range(100051,100066)),"different police identities")
    return result


def census(ed,sites):
    hashes=[]
    flags=Counter()
    units=set()
    nearby=0
    for save in sorted((ARCHIVE/"lab").glob(ed+"-*/*.pl1"),key=lambda p:p.as_posix().lower()):
        require(save.stat().st_size<=7000000,"unexpected save size")
        hashes.append(digest(save))
        entities=manifests(xai(save.read_bytes()),positions=True,parking=True,standing=True)
        for serial,(goal,p,f) in patrol(entities).items():
            flags[f]+=1
            if f&0x80000:
                require(len(goal)==12,"post with route")
                nearby+=min(math.dist(p[:2],s[:2]) for s in sites)<=20.
            if f&5==1:
                units.add(serial)
    require(fingerprint(hashes)==ref.load(INCIDENTS)["editions"][ed]["saves"]["chain"],"different F8 set")
    return dict(frames=len(hashes),chain=fingerprint(hashes),units=15,variant=54,
                active=sum(n for f,n in flags.items() if f&5==1),active_ids=sorted(units),
                flagged=sum(n for f,n in flags.items() if f&0x80000),nearby=nearby,
                flags={str(k):flags[k] for k in sorted(flags)})


def adjacent(frames):
    rows=[]
    local=[]
    for (t,a),(z,b) in zip(frames,frames[1:]):
        require(t<z and a.keys()==b.keys(),"different patrol roster or clock")
        for j,(g,p,f) in sorted(a.items()):
            goal,q,h=b[j]
            if len(g)==48 and goal==g:
                if (f&5)==1 or (h&5)==1:
                    local.append(len(rows))
                rows.append([t,z,j,54,destination(g),*(round(x*1000) for x in (*p,*q))])
    return rows,dict(count=len(rows),chain=fingerprint(rows),local=local)


def pairs(ed,name):
    snapshots=[]
    samples(ARCHIVE/"lab"/f"{ed}-{name}",ref.load(SOURCE)["runs"][ed][name],
            lambda entities:snapshots.append(patrol(entities)),standing=True)
    records=ref.load(TRAFFIC)["runs"][ed][name]["frames"]
    require(len(records)==len(snapshots),"missing police snapshots")
    return adjacent([(t,row) for (t,_),row in zip(records,snapshots)])


def extract(stage="lab13"):
    result={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        nodes,_,way=catalogue(root/"ENV")
        sites=[p for _,_,name,p in nodes if name.startswith("polamb")]
        result[ed]=dict(rules=rules(root/"king.exe",ed),model=model(root/"COMMON"/"TRUCKS.B3D"),
                        way=way,sites=len(sites),saves=census(ed,sites),
                        runs={name:pairs(ed,name)[1] for name in SERIES})
    return dict(source=digest(SOURCE),traffic=digest(TRAFFIC),editions=result)


def validate(report):
    require(report["source"]==digest(SOURCE) and report["traffic"]==digest(TRAFFIC) and
            set(report["editions"])==set(EDITIONS),"unrelated archive")
    for ed,data in report["editions"].items():
        known=ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"]
        require(data["rules"]==dict(exe=known,role=5,info_offset=8,condition=300,post_m=50,kmh=3.6,
                limit=20,range_m=100,first=30000,repeat=20000,close_m=40,stop_mm_s=1000,brake_m=20,
                factor=1.3,pace_floor_kmh=50,initial=20,half=.5),"different driver rules")
        require(data["sites"]==34 and data["model"]["keys"]==["CopLightKey","CopSirenKey"] and
                len(data["model"]["trucks"])==len(data["way"])==64,"missing duty assets")
        saved=data["saves"]
        require(saved["units"]==15 and saved["variant"]==54 and saved["active"]==4 and
                saved["chain"]==ref.load(INCIDENTS)["editions"][ed]["saves"]["chain"] and
                sum(saved["flags"].values())==15*saved["frames"],"wrong F8 selection")
        require((saved["frames"],saved["flagged"],saved["nearby"])==
                ((161,46,12) if ed=="steam" else (143,20,6)),"incomplete patrol census")
        require(set(data["runs"])==set(SERIES),"missing route")
        for name,(n,k) in zip(("wave14route","ai02"),((429,2),(452,0)) if ed=="steam" else ((439,4),(470,0))):
            route=data["runs"][name]
            require(route["count"]==n and len(route["chain"])==64 and
                    len(route["local"])==len(set(route["local"]))==k and
                    all(0<=i<n for i in route["local"]),"incomplete pair set")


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
        print(ed,data["saves"]["frames"],"saves,",sum(r["count"] for r in data["runs"].values()),"pairs")
