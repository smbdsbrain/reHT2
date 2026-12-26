"""Exercise GLES2 on a hidden surface, keep metrics and discard all pixels."""
import argparse
from collections import Counter
import json
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

from probe_depots import ARCHIVE, TARGETS, digest, ref, require
from probe_sport import RUN

REPORT=ref.EVIDENCE/"sport-pixels.json"
SCENES={"circuit":1100,"trial":860,"ball":510}


def pixels(path):
    raw=path.read_bytes()
    require(raw[:2]==b"BM" and len(raw)==54+960*540*3 and struct.unpack_from("<I",raw,10)[0]==54
            and struct.unpack_from("<iiHH",raw,18)==(960,540,1,24),"invalid capture")

    def block(x,y,w,h):
        for j in range(y,y+h):
            offset=54+3*(960*j+x)
            for i in range(offset,offset+3*w,3):
                yield raw[i:i+3]

    panel=Counter(block(778,16,166,166))
    header=Counter(block(16,484,404,40))
    return dict(colours=len(set(block(205,96,490,300))),text=header[bytes.fromhex("edf0ea")],
                panel=[panel[bytes.fromhex(c)] for c in ("171106","bddf55","45b3ff","3442ff","edf0ea")])


def verify(row):
    require(set(row["results"])=={"steam","gog"} and len(row["program"])==64,"pixels metadata")
    for group in row["results"].values():
        require(set(group)==set(SCENES),"missing frame")
        for mode,values in group.items():
            dark,road,player,others,goal=values["panel"]
            require(values["colours"]>4000 and values["text"]>100 and dark>20000 and
                    road>(730 if mode=="ball" else 550) and player>40 and others>20 and goal>20,
                    ("missing scene or markers",mode,values))


def capture(exe):
    report=dict(program=digest(exe),results={})
    with TemporaryDirectory() as tmp:
        for edition in ("steam","gog"):
            frames=report["results"][edition]={}
            for mode,tick in SCENES.items():
                target=Path(tmp)/f"{edition}-{mode}.bmp"
                p=subprocess.run([exe,"--data",ARCHIVE/edition/"lab13/game","--mode",mode,"--pilot",
                                  "--players","4","--ticks",str(tick),"--capture",target],
                                 capture_output=True,timeout=60)
                require(not p.returncode,(mode,p.stderr))
                data=json.loads(p.stdout)
                require(data["sport"]==mode and data["tick"]==tick and len(data["cars"])==4,"frame time")
                frames[mode]=pixels(target)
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
    args=parser.parse_args()
    if args.program:
        row=capture(args.program)
        path=ARCHIVE.parent/f"sport-pixels-{next(iter(row))}.json"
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
        print("18 GLES2 captures, HUD and scene checks passed")


if __name__=="__main__":
    main()
