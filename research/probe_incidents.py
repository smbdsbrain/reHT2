"""Offline evidence for TRAFFIC-10. No game code is executed or exported."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import struct

from compare_radio import fingerprint
from compare_race import ARCHIVE, EDITIONS, HZ, digest, manifests, ref, require, xai
from compare_rejoin import matrix, pose_from_matrix
from coverage_inventory import b3d

CONTROL=ref.EVIDENCE/"incidents-original.json"


def image(game,edition):
    """Read constants only after identifying the specific archived image."""
    known=ref.load(ref.EVIDENCE/f"freight-{edition}.json")["inputs"]["king.exe"]
    require(game.stat().st_size<16*1024*1024 and digest(game)==known,"unknown king.exe")
    data=game.read_bytes()
    def u(p):
        return struct.unpack_from("<I",data,p)[0]
    def match(p,pattern):
        require(data.startswith(bytes.fromhex(pattern),p),"unexpected control flow")
    pe=u(60)
    match(pe,"50450000")
    base=u(pe+52)
    header=pe+24+(u(pe+20)&65535)
    sections=[struct.unpack_from("<3I",data,header+40*i+12) for i in range(u(pe+6)&65535)]
    def ptr(p):
        for addr,length,start in sections:
            if 0<=u(p)-base-addr<=length-8:
                return start+u(p)-base-addr
        raise ValueError("unmapped constant")
    def real(p,fmt="<d"):
        return struct.unpack_from(fmt,data,ptr(p))[0]
    def target(p):
        match(p,"e8")
        return p+5+struct.unpack_from("<i",data,p+1)[0]
    return known,u,match,ptr,real,target


def rules(game,edition):
    known,u,match,ptr,real,target=image(game,edition)
    # The driver samples speed, a hold flag, a signed speed request and
    # proximity behind. The same proximity check can end the manoeuvre.
    driver,world,own,population={
        "steam":(0xd6f43,0xce329,0xcfe9b,0x34e58),
        "gog":(0xd6ea3,0xce359,0xcfebb,0x34f38)}[edition]
    match(driver,"d9852c330000d81d")
    match(driver+12,"dfe0f6c4010f84")
    match(driver+42,"f6857040000008")
    match(driver+61,"dc1d")
    require(real(driver+63)==0 and target(driver+80)==target(driver+0x33f),"missing rear probe")
    for pos in (driver+80,driver+0x33f):
        match(pos+5,"83c408a808")
    match(driver+124,"dd8538400000dc1d")
    match(driver+136,"dfe0f6c44175")
    match(driver+155,"c7853c400000")
    reverse=struct.unpack("<d",struct.pack("<II",0,u(driver+161)))[0]
    match(driver+165,"66c7854627000014")
    match(driver+0x2c9,"dc0d")
    match(driver+0x2f3,"dc0d")
    match(driver+0x32a,"dd9538400000dc1d")
    require(real(driver+0x332)==0,"changed countdown")
    match(driver+0x34f,"66c7854627000064")
    # Both the explicit discard event and the strict water-height test
    # call the same deferred removal path.
    match(world,"3dc00c000075")
    match(world+21,"83f810")
    match(world+0x7d,"d825")
    match(world+0x97,"d9402cd85c2410dfe0f6c4010f84")
    remove=target(world+11)
    require(remove==target(world+170),"different water action")
    flag=target(remove+15)
    match(flag+82,"0d00000200894660")
    # In the accident accounting path only the current vehicle may
    # reach the write. This says nothing about unrelated police events.
    match(own,"8b8868020000573bd90f85")
    match(own+0x160,"dd9ed0000000")
    skip=own+15+u(own+11)
    require(skip>own+0x166,"unexpected accounting branch")
    match(skip,"8b550cf60201")
    update=ptr(population)
    for pos in (0x13d,0x1fe,0x23b,0x29d):
        match(update+pos,"dc1d")
    return dict(exe=known,slow_mm_s=round(real(driver+8,"<f")*1000),
                delay_ticks=round(real(driver+132)*HZ),reverse_ticks=round(reverse*HZ),
                throttle_mm_s=round(real(driver+0x2f5)*1000),brake_mm_s=round(real(driver+0x2cb)*1000),
                taper_ticks=round(real(driver+0x2a2)*HZ),rear_cancel=True,player_gate=True,
                lower_mm=round(real(world+0x7f,"<f")*1000),deferred_removal=True,
                near_m=real(update+0x13f),far_m=real(update+0x200),
                expiry_ticks=round(real(update+0x23d)*HZ),limit_m=real(update+0x29f))


def zones(root):
    """Recover the rooms, frame numbers and clip boundaries independently of C++."""
    found={}
    hashes={}
    for file in sorted((root/"ENV").iterdir(),key=lambda f:f.name.lower()):
        if file.suffix.lower()!=".b3d":
            continue
        hashes[file.name.lower()]=digest(file)
        rows=b3d(file)[0]
        raw=file.read_bytes()
        stack=[]
        indices=Counter()
        for depth,name,kind,at in rows:
            stack=stack[:depth]
            if stack:
                indices[stack[-1][2]]+=1
            stack.append((name,kind,at))
            if kind!=13:
                continue
            action,arg,n=struct.unpack_from("<III",raw,at+56)
            require(action!=3264,"new discard event")
            if action!=16:
                continue
            require((arg,n)==(0,1) and stack[0][1]==19 and stack[-2][1]==9,"unknown water event")
            z=struct.unpack_from("<f",raw,at+68)[0]
            clip=stack[-2][2]
            require(clip+76==at and struct.unpack_from("<4fI",raw,clip+56)==(0,0,-1,z,1)
                    and abs(z)<1e5,"bad water level")
            gate=stack[1:-2]
            frame=-1
            if gate and gate[0][1]==21:
                frame=indices[gate[0][2]]-1
                require(frame in (0,1),"bad flood switch")
                gate=gate[1:]
            plane=None
            if gate:
                require(len(gate)==1 and gate[0][1]==9,"unknown water gate")
                where=gate[0][2]
                nx,ny,nz,offset=struct.unpack_from("<4f",raw,where+56)
                require((nx,ny) in ((0,-1),(1,0)) and nz==0,"unexpected axis")
                plane=[nx,ny,offset,indices[where]-1]
            found.setdefault(stack[0][0],[]).append((z,frame,plane))
    require(len(hashes)==39,"different map count")
    return found,fingerprint(hashes)


def water_cases(rooms,lower_mm):
    # Query both sides of each lateral partition, and the height on
    # either side of the strict inequality including exact equality.
    rows=[]
    values=[]
    for room,zones_in_room in sorted(rooms.items()):
        for z,frame,side in zones_in_room:
            for dist in ((-1,0,1) if side else (0,)):
                x,y=0.,0.
                if side:
                    u,v,k,_=side
                    x,y=u*(dist-k),v*(dist-k)
                for mode in ([frame] if frame>=0 else [0,1]):
                    for lower in (0,1):
                        for delta in (-.001,0.,.001):
                            threshold=z-lower*lower_mm/1000.
                            height=threshold+delta
                            rows.append(f"{room} {x} {y} {height:.9f} {mode} {lower}")
                            def selected(level,phase,bounds):
                                if phase not in (-1,mode):
                                    return False
                                if bounds:
                                    a,b,c,i=bounds
                                    if int(a*x+b*y+c<0)!=i:
                                        return False
                                return height<level-lower*lower_mm/1000.
                            values.append(int(any(selected(*zone) for zone in zones_in_room)))
    return str(len(rows))+"\n"+"\n".join(rows)+"\n",dict(profile="water-v1",rooms=len(rooms),
                                                        zones=sum(map(len,rooms.values())),samples=values)


def saves(edition):
    """Sparse positions constrain possible contacts but cannot establish impact times."""
    hashes=[]
    distances=[]
    active=0
    for save in sorted((ARCHIVE/"lab").glob(edition+"-*/*.pl1"),key=lambda p:p.as_posix().lower()):
        require(save.stat().st_size<=7000000,"unexpected save size")
        hashes.append(digest(save))
        entities=manifests(xai(save.read_bytes()),positions=True,parking=True,standing=True)
        points=[pose_from_matrix(matrix(r["_standing"]))[:3] for r in entities
                if r["kind"]==8 and r["_flags"]&5==1]
        active+=len(points)
        distances.extend(round(1000*math.dist(a,b)) for i,a in enumerate(points) for b in points[:i])
    return dict(frames=len(hashes),chain=fingerprint(hashes),active=active,pairs=len(distances),
                nearest_mm=min(distances))


def extract(stage="lab13"):
    result={}
    for edition in EDITIONS:
        root=ARCHIVE/edition/stage/"game"
        config=rules(root/"king.exe",edition)
        water,env=zones(root)
        tx,expected=water_cases(water,config["lower_mm"])
        result[edition]=dict(rules=config,saves=saves(edition),env=env,rooms=len(water),
                             zones=expected["zones"],probes=len(expected["samples"]),
                             request=fingerprint(tx),response=fingerprint(expected))
    return dict(editions=result)


def validate(report):
    require(set(report["editions"])==set(EDITIONS),"missing original")
    for edition,row in report["editions"].items():
        known=ref.load(ref.EVIDENCE/f"freight-{edition}.json")["inputs"]["king.exe"]
        require(row["rules"]==dict(exe=known,slow_mm_s=2000,delay_ticks=600,reverse_ticks=360,
                throttle_mm_s=4000,brake_mm_s=8000,taper_ticks=120,rear_cancel=True,player_gate=True,
                lower_mm=1000,deferred_removal=True,near_m=100,far_m=330,expiry_ticks=8640,limit_m=700),
                "different original gates")
        require(row["rooms"]==156 and row["zones"]==163 and row["probes"]>1800,"missing water")
        saves=row["saves"]
        require((saves["frames"],saves["active"],saves["pairs"],saves["nearest_mm"])==
                ((161,46,12,11011) if edition=="steam" else (143,39,7,41045)),"different F8 set")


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
        print(ed,data["probes"],"height probes",data["saves"])
