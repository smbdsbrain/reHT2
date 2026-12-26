"""REF-37/38. Acquire the road from a cab and independently drive the rest of the route."""
import argparse
import bisect
import csv
import json
import math
from pathlib import Path
import struct
import subprocess

from compare_navigation import TOLERANCE, invoke, stable
from compare_north import sample_commands
from compare_rank import (ARCHIVE, EDITIONS, HZ, PLAYER, PRIMARY, ROADS, SERIES, SOURCE, TARGETS,
                          digest, fingerprint, ref, reference, require, standing_offset)

CONTROL=ref.EVIDENCE/"rejoin-original.json"
POSITION_MM=100
TRACK_MM=6000
COUNTS={"steam":{"wave14route":4,"ai02":1},"gog":{"wave14route":11,"ai02":6}}


def millimetres(point):
    require(len(point)==3 and all(abs(x)<1e6 for x in point),"invalid point")
    return [round(1000*x) for x in point]


def cab(flags,state):
    """Inactive matrices can be zero or the last frozen local pose."""
    require(flags in (128,129),"unsupported rival state")
    if not flags&1:
        return None
    return pose_from_matrix(matrix(state))


def matrix(state):
    pos=standing_offset(state)+20
    require(pos+96<=len(state),"short pose")
    return struct.unpack_from("<12d",state,pos)


def pose_from_matrix(m):
    for i in range(3):
        for j in range(i+1):
            product=sum(m[i*3+k]*m[j*3+k] for k in range(3))
            require(abs(product-int(i==j))<1e-4,"invalid axes")
    require(math.hypot(m[3],m[4])>.5 and all(abs(x)<1e6 for x in m[9:]),"invalid cab")
    return [*m[9:],math.atan2(m[4],m[3])]


def observations(ed,name,entry,roads):
    distances={(t,v):mm for t,v,mm,*_ in roads["rows"]}
    available=[]
    poses=[]
    rows=[]
    def record(tick,current,ids):
        for actor in ids:
            if actor==PLAYER:
                continue
            item=current[actor]
            pose=cab(item["_flags"],item["_standing"])
            point=[tick,actor,distances[tick,actor],*millimetres(item["xyz"])]
            rows.append(point)
            if pose:
                poses.append(pose)
                available.append(point)
    reference(ARCHIVE/"lab"/f"{ed}-{name}",entry,roads,record)
    require(len(poses)==COUNTS[ed][name],"incomplete physical sample")
    return dict(total=len(rows),pose_sha256=fingerprint(poses),rows=available),poses,rows


def extract():
    original=ref.load(SOURCE)
    roads=ref.load(ROADS)
    require(roads["reference"]==digest(SOURCE) and roads["hz"]==HZ,"wrong series index")
    out=dict(roads=digest(ROADS),runs={},departures={})
    batches={}
    for ed in EDITIONS:
        groups=out["runs"][ed]={}
        departures=[]
        for name in SERIES:
            entry=original["runs"][ed][name]
            sample,poses,rows=observations(ed,name,entry,roads["runs"][ed][name])
            groups[name]=sample
            batches[ed,name]=poses
            for index,(point,pose) in enumerate(zip(sample["rows"],poses)):
                # One physical sample more than twenty metres off its
                # projected road in each edition. No search by driver ID.
                if math.dist(millimetres(pose[:3]),point[3:])<=20000:
                    continue
                tick,actor=point[:2]
                slot=next(g["slot"] for g in entry["grid"] if g["vehicle"]==actor)
                later=[r for r in rows if r[0]>tick and r[1]==actor]
                departures.append(dict(series=name,index=index,slot=slot,later=later))
        require(len(departures)==1 and departures[0]["later"],"ambiguous departure")
        out["departures"][ed]=departures[0]
    return out,batches


def scan(program,root,poses):
    require(0<len(poses)<=1024,"bad batch")
    text=str(len(poses))+"\n"+"\n".join(" ".join(map(str,p)) for p in poses)+"\n"
    command=[program,"--rejoin-scan","0900","--data",root]
    process=subprocess.run(command,input=text.encode(),capture_output=True,timeout=60)
    require(not process.returncode and not process.stderr,"rejoin scan failed")
    reply=json.loads(process.stdout)
    require(reply["profile"]=="rejoin-v1" and len(reply["samples"])==len(poses),"incomplete scan")
    return [acquisition(item) if item else None for item in reply["samples"]]


def acquisition(item):
    guide=item["guide"]
    return [guide["remaining_mm"],*millimetres(item["road"]),item["drive_mm"]]


def compare(records,scores):
    require(records and len(records)==len(scores),"wrong sample count")
    failures=[]
    peak=cost=0
    for (tick,actor,expected,*xyz),value in zip(records,scores):
        if value is None:
            failures.append([tick,actor,None])
            continue
        require(len(value)==5 and all(type(x) is int for x in value) and value[0]>=0 and
                0<value[-1]<=100000000,"invalid reentry")
        delta=math.ceil(math.dist(xyz,value[1:4]))
        error=abs(value[0]-expected)
        peak=max(peak,delta)
        cost=max(cost,error)
        if delta>POSITION_MM or error>TOLERANCE:
            failures.append([tick,actor,delta,error])
    return dict(matched=len(records)-len(failures),total=len(records),position_mm=peak,
                remaining_mm=cost,misses=failures)


def trace(program,root,goods,ed,slot,pose):
    """Only one initial XYZ and yaw are given to the driver. Replay the native player's keys."""
    base=[program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21",
          "--race","--fuel","--radars","--entrant-pose",str(slot),"1",*map(str,pose)]
    control=invoke(base+["--auto-rescue"],ed)
    for call in control["road_calls"]:
        base+=["--rescue-at",str(call["tick"])]
    text="\n".join(sample_commands(control["commands"],set()))+"\n"
    run=subprocess.run(base+["--player"],input=text.encode(),capture_output=True,timeout=120)
    require(not run.returncode and not run.stderr,"failed playback")
    *frames,receipt=run.stdout.splitlines()
    require(stable(json.loads(receipt))==stable(control),"different replay")
    rival,=control["race"]["rivals"]
    require(control["status"]=="paid" and rival["slot"]==slot and rival["start"]==1 and
            not rival["retired"] and 0<rival["joined"]<rival["finish"]<control["tick"] and
            rival["transaction_micro"]>0,"unfinished reentry")
    entry=acquisition(rival["reentry"])
    require(entry[0]==entry[4],"this probe needs a route with unweighted remaining length")
    path=[]
    for line in frames:
        snap=json.loads(line)
        tick=snap["tick"]
        if tick%HZ or tick>=rival["finish"]:
            continue
        truck,=snap["race"]["rivals"]
        require(tick==len(path)*HZ and not truck["finish"] and not truck["retired"],"missing second")
        path.append([tick,entry[4]-round(1000*truck["travel_m"]),*millimetres(truck["xyz"])])
    require(len(path)>1 and path[0][1:]==[entry[4],*entry[1:4]],"incorrect start")
    for a,b in zip(path,path[1:]):
        require(0<a[1]-b[1]<=30000 and math.dist(a[2:],b[2:])<=32000,"stalled or discontinuous drive")
    return dict(entry=entry,joined=rival["joined"],finish=rival["finish"],
                travel_mm=round(1000*rival["travel_m"]),payment=rival["transaction_micro"],
                integrity_ppb=round(1e9*rival["integrity"]),trace_sha256=fingerprint(path)),path


def brackets(rows,path):
    # Locate samples by remaining distance only AFTER the independent trip.
    # This prevents matching a parallel return lane on the wrong leg of a loop.
    distances=[-r[1] for r in path]
    result=[]
    for _,_,mm,*_ in rows:
        index=bisect.bisect_left(distances,-mm)
        if 0<index<len(path):
            result.append(path[index-1:index+1])
        else:
            result.append(None)
    return result


def compare_path(rows,windows):
    require(rows and len(rows)==len(windows),"incomplete trace")
    last=0
    peak=0
    misses=[]
    for (tick,actor,mm,*point),window in zip(rows,windows):
        if not window:
            misses.append([tick,None])
            continue
        require(len(window)==2 and all(len(r)==5 and all(type(x) is int for x in r) for r in window),
                "bad sample")
        a,b=window
        require(a[0]>=last and a[0]%HZ==0 and b[0]==a[0]+HZ and a[1]>mm>=b[1] and
                0<a[1]-b[1]<=30000 and math.dist(a[2:],b[2:])<=32000,"wrong interval")
        last=b[0]
        u=(a[1]-mm)/(a[1]-b[1])
        location=[x+u*(y-x) for x,y in zip(a[2:],b[2:])]
        distance=math.ceil(math.dist(location,point))
        peak=max(peak,distance)
        if distance>TRACK_MM:
            misses.append([tick,distance])
    return dict(matched=len(rows)-len(misses),total=len(rows),position_mm=peak,misses=misses)


def exercise(program,root,goods,ed,slot,pose):
    record,path=trace(program,root,goods,ed,slot,pose)
    # A/B check on the divided road. Only the heading changes.
    if ed==PRIMARY:
        def crossing(points):
            i=next(i for i,row in enumerate(points) if row[3]>=900000)
            return [points[i][0],min(p[3] for p in points[:i+1])]
        other,straight=trace(program,root,goods,ed,slot,[*pose[:3],math.pi/2])
        record["north"]=crossing(path)
        other["north"]=crossing(straight)
        record["opposite"]=other
    return record,path


def check_input(program,root):
    command=[program,"--rejoin-scan","0900","--data",root]
    for bad in (b"0",b"1025",b"1 348 720 5",b"1 348 720 5 -10",
                b"1 348 720 5 0 extra",b"1 348 720 5 NaN"):
        run=subprocess.run(command,input=bad,capture_output=True,timeout=60)
        require(run.returncode and not run.stdout and run.stderr,"malformed pose accepted")
    south,north,missing=scan(program,root,[(373,720,5,-.56),(373,720,5,1.57),(373,720,505,0)])
    require(south and north and missing is None and south[4]-north[4]>3000000,"ambiguous lane")


def run(program,stage,goods):
    control,batches=extract()
    require(control==ref.load(CONTROL),"different saves")
    original=ref.load(SOURCE)
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        check_input(program,root)
        groups={}
        for name,location in SERIES.items():
            pilot=location/f"pilot-{ed}.json"
            require(digest(pilot)==original["runs"][ed][name]["evidence"],"changed archive")
            ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(pilot)["inputs"])
            scores=scan(program,root,batches[ed,name])
            groups[name]=dict(scores=scores,verdict=compare(control["runs"][ed][name]["rows"],scores))
        entry=control["departures"][ed]
        pose=batches[ed,entry["series"]][entry["index"]]
        drive,path=exercise(program,root,goods,ed,entry["slot"],pose)
        windows=brackets(entry["later"],path)
        results[ed]=dict(groups=groups,drive=drive,windows=windows,verdict=compare_path(entry["later"],windows))
    return dict(platform=ref.platform_of(program),program=digest(program),reference=digest(CONTROL),
                goods=digest(goods),results=results)


def check_trip(row):
    require(0<row["joined"]<row["finish"] and row["payment"]>0 and
            0<row["entry"][4]-row["travel_mm"]<15000 and 0<row["integrity_ppb"]<=10**9 and
            len(bytes.fromhex(row["trace_sha256"]))==32,"broken trip")


def validate(report):
    known=ref.load(CONTROL)
    require(report["reference"]==digest(CONTROL) and known["roads"]==digest(ROADS) and
            ref.load(ROADS)["reference"]==digest(SOURCE),"different reference")
    programs=report.get("programs") or {report["platform"]:report["program"]}
    require((set(programs)==TARGETS if "programs" in report else set(programs)<=TARGETS) and
            all(len(bytes.fromhex(v))==32 for v in [*programs.values(),report["goods"]]),"bad program")
    require(set(report["results"])==set(EDITIONS),"missing edition")
    for ed,record in report["results"].items():
        groups=record["groups"]
        require(set(groups)==set(SERIES),"missing run")
        for name,row in groups.items():
            rows=known["runs"][ed][name]["rows"]
            require(len(rows)==COUNTS[ed][name] and row["verdict"]==compare(rows,row["scores"]),
                    "invalid projection verdict")
        entry=known["departures"][ed]
        drive=record["drive"]
        check_trip(drive)
        require(drive["entry"]==groups[entry["series"]]["scores"][entry["index"]] and
                record["verdict"]==compare_path(entry["later"],record["windows"]),"different route")
        if ed==PRIMARY:
            other=drive["opposite"]
            check_trip(other)
            require(drive["entry"][4]-other["entry"][4]>3000000 and
                    drive["north"][1]<-500000 and other["north"][1]>700000 and
                    drive["joined"]<drive["north"][0]<drive["finish"] and
                    other["joined"]<other["north"][0]<drive["north"][0] and
                    drive["finish"]>other["finish"] and
                    drive["integrity_ppb"]==other["integrity_ppb"]==10**9,"heading invariant")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"] and r["goods"]==reports[0]["goods"],"different simulation")
    return dict(programs={r["platform"]:r["program"] for r in reports},reference=digest(CONTROL),
                goods=reports[0]["goods"],results=reports[0]["results"])


def status(record):
    projections=all(not g["verdict"]["misses"] for g in record["groups"].values())
    return {"REF-37":"match" if projections else "different",
            "REF-38":"different" if record["verdict"]["misses"] else "match"}


def verify_matrix(report,tsv):
    if "programs" in report:
        require(report["programs"]==ref.load(ref.EVIDENCE/"rank-reht2.json")["programs"],
                "different program set")
    with tsv.open(encoding="utf-8") as file:
        rows=[r for r in csv.DictReader(file,delimiter="\t") if r["id"] in ("REF-37","REF-38")
              and r["mode"]=="sim"]
    have={(r["id"],r["edition"],r["platform"]):r["verdict"] for r in rows}
    expected={(key,ed,p):result for ed,record in report["results"].items()
              for key,result in status(record).items() for p in TARGETS}
    require("programs" in report and len(rows)==len(expected) and have==expected,"stale REF-37/38")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--extract",action="store_true")
    mode.add_argument("--merge",nargs=3,type=Path)
    mode.add_argument("--audit",type=Path)
    parser.add_argument("--goods",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--matrix",action="store_true")
    parser.add_argument("--strict",action="store_true")
    parser.add_argument("--out",type=Path)
    args=parser.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out) and
            bool(args.program)==bool(args.goods),"bad stage, goods or output mode")
    if args.extract:
        require(not args.matrix and not args.strict,"no native result to verify")
        result=extract()[0]
    else:
        if args.program:
            result=run(args.program.resolve(),args.stage,args.goods)
        else:
            result=ref.load(args.audit) if args.audit else merge(args.merge)
        validate(result)
        if args.matrix:
            verify_matrix(result,ref.EVIDENCE.parent/"results.tsv")
    if args.out:
        args.out.write_bytes((json.dumps(result,allow_nan=False,separators=(",",":"))+"\n").encode())
    if not args.extract:
        for ed,record in result["results"].items():
            for name,row in record["groups"].items():
                print(ed,name,row["verdict"])
            print(ed,"drive",record["verdict"])
        if args.strict and "different" in status(result["results"][PRIMARY]).values():
            raise SystemExit(2)


if __name__=="__main__":
    main()
