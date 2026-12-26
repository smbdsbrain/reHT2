"""Exercise GLES2 on a hidden surface, keep metrics and discard all pixels."""
import argparse
import json
from pathlib import Path
import struct
import shutil
import subprocess
from tempfile import TemporaryDirectory

from probe_depots import ARCHIVE, TARGETS, digest, ref, require
from probe_display import RUN, TEST, FONTS
from atomic_build import stage_trip_files

REPORT=ref.EVIDENCE/"display-pixels.json"

def block(frame,x,y,w,h):
    width,_,pixels=frame
    return [pixels[3*(width*j+i):3*(width*j+i+1)] for j in range(y,y+h) for i in range(x,x+w)]


def difference(a,b,*rect):
    return sum(x!=y for x,y in zip(block(a,*rect),block(b,*rect)))


def verify(row):
    require(set(row["results"])=={"steam","gog"} and len(row["program"])==64,"pixels metadata")
    for edition,v in row["results"].items():
        require(set(v)=={"left","right","centre","outside","water","text","preview","road","hood","texture"},
                "capture set")
        require(v["left"]>4000 and v["right"]>4000 and v["centre"]>9500 and v["outside"]==0 and
                v["water"]>12000 and v["road"]>150 and v["hood"]>120 and v["text"]>300 and
                v["preview"]>300 and v["texture"]>1000,("missing pixels",edition,v))


def capture(exe):
    report=dict(program=digest(exe),results={})
    for edition in ("steam","gog"):
        with TemporaryDirectory() as tmp:
            root=ARCHIVE/edition/"lab13/game"
            # Limit cross-mount I/O during repeated GLES captures.
            if exe.suffix!=".exe":
                dst=Path(tmp)/"data"
                dst.mkdir()
                stage_trip_files(root,dst)
                for name in (*FONTS,"vehicle.tech","merchandise.sch","WEATHER.INI","TRUCK.INI"):
                    shutil.copyfile(root/name,dst/name)
                root=dst

            def frame(name,w,h,*opts):
                target=Path(tmp)/(name+".bmp")
                p=subprocess.run([exe,"--data",root,"--visual-report",*map(str,opts),"--capture",target],
                                 capture_output=True,timeout=60)
                require(not p.returncode,(name,p.stderr))
                data=json.loads(p.stdout)
                if "world" in data:
                    require(data["ticks"]==35 and data["graphics"] and data["display"]["size"]==[w,h],"drive capture")
                else:
                    require(len(data["display"]["fonts"])==7 and data["menu"]=="waiting","menu capture")
                raw=target.read_bytes()
                require(raw[:2]==b"BM" and len(raw)==54+w*h*3 and struct.unpack_from("<I",raw,10)[0]==54
                        and struct.unpack_from("<iiHH",raw,18)==(w,h,1,24),"invalid capture")
                return w,h,raw[54:]

            drive=("--world","--from","room_aa_000","--vehicle",21,"--quality",2,"--lite","--ticks",35)
            cab=(*drive,"--bonnet")
            base=frame("none",640,360,*cab)
            pair=frame("sides",640,360,*cab,"--mirrors",2)
            centre=frame("centre",640,360,*cab,"--mirrors",1)
            low=frame("small",640,360,*cab,"--texture-mib",2)
            shore=(*drive,"--pose",2440.625,-4203.125,450.782,0)
            lake=frame("lake",640,360,*shore,"--effects",3)
            still=frame("still",640,360,*shore,"--effects",1)
            tip=frame("tip",960,540,"--fonts","--menu-input","WAIT,HOVER=50:245,HOVER=450:279,WAIT=650")
            trial=frame("trial",1600,1200,"--fonts","--menu-input",TEST+"WAIT=9999")
            def bright(f,y,h):
                return sum(min(pixel)>155 for pixel in block(f,0,y,f[0],h))
            report["results"][edition]=dict(
                left=difference(base,pair,8,228,106,60),right=difference(base,pair,526,228,106,60),
                centre=difference(base,centre,214,291,212,60),outside=difference(base,pair,120,0,400,360),
                water=difference(lake,still,0,128,245,80),text=bright(tip,20,24),preview=sum(r>225 and 135<g<215 and b<100
                    for b,g,r in block(trial,0,180,1600,44)),
                road=len(set(block(pair,165,155,300,150))),hood=len(set(block(lake,290,95,210,149))),
                texture=difference(low,base,150,0,400,185))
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
        path=ARCHIVE.parent/f"display-pixels-{next(iter(row))}.json"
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
        print("48 GLES2 captures, mirrors, water, texture and menu checks passed")


if __name__=="__main__":
    main()
