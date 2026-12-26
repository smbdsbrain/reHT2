"""Read the congestion thresholds from two identified local builds and bound proximity in F8."""
import argparse
import json
import math
from pathlib import Path
import struct

from compare_market import samples
from compare_race import ARCHIVE, EDITIONS, HZ, SERIES, SOURCE, digest, ref, require
from compare_rejoin import matrix, pose_from_matrix

CONTROL=ref.EVIDENCE/"congestion-original.json"


def thresholds(game,edition):
    # These are file positions in two specific archived binaries. The engine
    # never opens a PE file. Refuse all other inputs before interpreting offsets.
    known=ref.load(ref.EVIDENCE/f"freight-{edition}.json")["inputs"]["king.exe"]
    require(game.stat().st_size<16*1024*1024 and digest(game)==known,"unrecognised executable")
    data=game.read_bytes()
    def u(p):
        return struct.unpack_from("<I",data,p)[0]
    pe=u(60)
    require(data[pe:pe+4]==b"PE\0\0","invalid header")
    base=u(pe+52)
    count,size=(struct.unpack_from("<H",data,pe+k)[0] for k in (6,20))
    sections=[struct.unpack_from("<3I",data,pe+24+size+40*i+12) for i in range(count)]
    def offset(pointer):
        for addr,length,start in sections:
            if 0<=pointer-base-addr<length:
                return pointer-base-addr+start
        raise ValueError("outside section")
    def constant(p):
        return struct.unpack_from("<d",data,offset(u(p)))[0]
    at={"steam":0x35494,"gog":0x35574}[edition]
    name=offset(u(at+7))
    require(data[name:name+11]==b"detectJams\0" and data[at-24]==0xbf,"wrong scheduler entry")
    seconds=struct.unpack("<d",struct.pack("<II",u(at-23),u(at)))[0]
    check=offset(u(at+14))
    require(data[check+0x57]==0xe8,"no slow list")
    slow=check+0x5c+struct.unpack_from("<i",data,check+0x58)[0]
    require(data[slow+115:slow+117]==b"\xdc\x1d" and data[slow+126]==0x74 and
            data[check+0x143:check+0x145]==b"\xdc\x1d" and data[check+0x152]==0x74,
            "changed comparisons")
    cmp=data.index(b"\x83\x7c\x24\x14",check+0x1af,check+0x1e0)
    require(data[cmp+5]==0x7e,"wrong count comparison")
    return dict(exe=known,period_ticks=round(seconds*HZ),radius_mm=round(1000*constant(check+0x145)),
                speed_mm_s=round(1000*constant(slow+117)),minimum=data[cmp+4]+1)


def bound(rows,limits):
    """No filtered speed is assumed available. Admit every active body as slow."""
    return sum(any(i!=j and math.dist(a[1:],b[1:])<limits["radius_mm"] for j,b in enumerate(rows))
               for i,a in enumerate(rows))


def extract(stage="lab13"):
    result={}
    for ed in EDITIONS:
        limits=thresholds(ARCHIVE/ed/stage/"game"/"king.exe",ed)
        groups={}
        for name,run in ref.load(SOURCE)["runs"][ed].items():
            frames=[]
            def capture(entities):
                rows=[]
                for entity in entities:
                    if entity.get("_flags",0)&5!=1:
                        continue
                    xyz=pose_from_matrix(matrix(entity["_standing"]))[:3]
                    rows.append([entity["kind"],*[round(1000*x) for x in xyz]])
                frames.append([bound(rows,limits),rows])
            samples(ARCHIVE/"lab"/f"{ed}-{name}",run,capture,standing=True)
            groups[name]=frames
        result[ed]=dict(limits=limits,groups=groups)
    return dict(source=digest(SOURCE),editions=result)


def validate(report):
    require(report["source"]==digest(SOURCE) and set(report["editions"])==set(EDITIONS),"different archive")
    for ed,data in report["editions"].items():
        limits=data["limits"]
        known=ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"]
        require(limits==dict(exe=known,period_ticks=1104,radius_mm=20000,speed_mm_s=5000,minimum=3),
                "different thresholds")
        require(set(data["groups"])==set(SERIES),"missing controls")
        for name,frames in data["groups"].items():
            require(len(frames)==ref.load(SOURCE)["runs"][ed][name]["samples"],"missing F8")
            for n,rows in frames:
                require(1<=len(rows)<=64 and rows[0][0]==1 and all(len(r)==4 and
                        all(type(k)==int and abs(k)<10**8 for k in r) for r in rows) and
                        n==bound(rows,limits),"wrong neighbourhood")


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
        print(ed,data["limits"],{name:[i for i,(n,_) in enumerate(rows) if n>=3]
                                  for name,rows in data["groups"].items()})
