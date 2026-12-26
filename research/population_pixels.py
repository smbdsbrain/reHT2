"""Headless GLES2 smoke test for four paint variants of a stationary ZIL."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess as sp
from tempfile import TemporaryDirectory

from atomic_build import stage_trip_files
from display_pixels import difference
from probe_depots import ARCHIVE, TARGETS, archived, digest, ref, require, supply
from probe_population import RUN

REPORT=ref.EVIDENCE/"population-pixels.json"


def verify(row):
    require(set(row["results"])=={"steam","gog"} and len(row["program"])==64,"pixels metadata")
    for edition,v in row["results"].items():
        require(set(v)=={"inside","outside","variants"} and v["variants"]==[63,64,65,66] and
                v["outside"]==[0]*6 and len(v["inside"])==6 and all(150<x<1200 for x in v["inside"]),
                ("incorrect paint extent",edition,v))


def capture(exe,tables):
    report=dict(program=digest(exe),results={})
    for edition in ("steam","gog"):
        with TemporaryDirectory(prefix="reht2-colours-") as tmp:
            directory=Path(tmp)
            root=ARCHIVE/edition/"lab13/game"
            if exe.suffix!=".exe":
                dst=directory/"data"
                dst.mkdir()
                stage_trip_files(root,dst)
                for name in ("vehicle.tech","merchandise.sch","WEATHER.INI","TRUCK.INI"):
                    shutil.copyfile(root/name,dst/name)
                root=dst
            stock=directory/"stock.rhto"
            stock.write_bytes(supply(list(archived(edition)),tables/"merchandise.txt")[0])
            variants=list(range(63,67))
            frames=[]
            positions=set()
            target=directory/"frame.bmp"
            for variant in variants:
                if target.exists():
                    target.unlink()
                args=[exe,"--data",root,"--tables",tables,"--supply",stock,"--career","0104","--seed",38,
                      "--vehicle",21,"--variant",variant,"--quality",2,"--visual-report","--capture",target,
                      "--world","--free","--population","--mute","--lite","--ticks",5]
                p=sp.run(list(map(str,args)),capture_output=True,timeout=60)
                require(not p.returncode,(variant,p.stderr[:200]))
                data=json.loads(p.stdout)
                require(data["company"]["variant"]==variant and data["graphics"] and data["ticks"]==5,
                        "wrong vehicle")
                positions.add(tuple(data[k] for k in ("x","y","z")))
                raw=target.read_bytes()
                require(raw[:2]==b"BM" and len(raw)==54+640*360*3 and
                        struct.unpack_from("<iiHH",raw,18)==(640,360,1,24),"invalid capture")
                frames.append((640,360,raw[54:]))
            require(len(positions)==1,"pose changed during colour test")
            inside=[]
            outside=[]
            for i,a in enumerate(frames):
                for b in frames[:i]:
                    inside.append(difference(a,b,272,68,234,196))
                    outside.append(difference(a,b,0,0,640,360)-inside[-1])
            report["results"][edition]=dict(variants=variants,inside=inside,outside=outside)
    verify(report)
    return {ref.platform_of(exe):report}


def check(data):
    require(data["run"]==RUN and set(data["targets"])==TARGETS,"missing GLES2 build")
    for row in data["targets"].values():
        verify(row)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group()
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",nargs=3,type=Path)
    parser.add_argument("--tables",type=Path)
    args=parser.parse_args()
    if args.program:
        if not args.tables:
            parser.error("--tables is required with --program")
        row=capture(args.program,args.tables)
        path=ARCHIVE.parent/f"population-pixels-{next(iter(row))}.json"
        path.write_bytes((json.dumps(row,indent=1)+"\n").encode())
        print(path)
    elif args.merge:
        targets={}
        for path in args.merge:
            targets.update(ref.load(path))
        data=dict(run=RUN,targets=targets)
        check(data)
        REPORT.write_bytes((json.dumps(data,indent=1)+"\n").encode())
    else:
        check(ref.load(REPORT))
        print("24 GLES2 frames, 36 pairwise paint checks passed")


if __name__=="__main__":
    main()
