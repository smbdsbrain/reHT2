"""REF-36. Compare the saved field and player's place with per-frame road projections."""
import argparse
import csv
import hashlib
import itertools
import json
from pathlib import Path
import struct
import subprocess

from compare_navigation import (ARCHIVE, CONTROL as ROADS, EDITIONS, HZ, PLAYER, PRIMARY, SERIES,
                                SOURCE, TARGETS, digest, fingerprint, manifests, ref, require, xai)
from reference.waybill import inspect

CONTROL=ref.EVIDENCE/"rank-original.json"
NAVIGATION=ref.EVIDENCE/"navigation-reht2.json"


def standing_offset(state):
    """Walk variable-length lists from the end of the label. No names are decoded."""
    def count(pos):
        require(pos+4<=len(state),"truncated length")
        n,=struct.unpack_from("<I",state,pos)
        require(n<=1024,"excessive length")
        return n

    pos=122+10*count(98)       # markers
    pos+=8+8*count(pos)        # licences and a scalar
    entries=count(pos)
    pos+=4
    for _ in range(entries+1):
        pos+=4+count(pos)
    pos+=48+3                  # six doubles and three flags
    require(pos+8<=len(state),"truncated standings")
    return pos


def display(state):
    pos=standing_offset(state)
    others,ahead=struct.unpack_from("<ii",state,pos)
    require(0<=ahead<=others<=12,"invalid player position")
    return [others+1,ahead+1]


def frames(rows):
    seen=set()
    for tick,group in itertools.groupby(rows,key=lambda row:row[0]):
        player,*rivals=group
        require(player[1]==PLAYER and PLAYER not in {p[1] for p in rivals},"ambiguous player")
        active={p[1] for p in rivals}
        require(len(active)==len(rivals),"duplicate rival")
        seen.update(active)
        yield tick,len(seen-active),len(rivals)


def reference(folder,entry,roads,observe=None,*,observe_save=None):
    files=[folder/"load.pl1",*sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:])),
           folder/"before.pl1"]
    provenance=hashlib.sha256()
    states=[]
    points=[]
    roster=list(frames(roads["rows"]))
    require(len(files)==len(roster)==entry["samples"],"missing rank capture")
    for f,(tick,done,active) in zip(files,roster):
        require(f.stat().st_size<=7000000,"file too large")
        raw=f.read_bytes()
        provenance.update(hashlib.sha256(raw).digest())
        data=xai(raw)
        lead=inspect(data)
        require(tick==round(HZ*(lead["duration"]-lead["remaining"])),"different clock")
        records=[item for item in manifests(data,positions=True,standing=True)
                 if (item["cargo"],item["source"],item["target"],item["node"])==(26,3,9,283)]
        current={item["vehicle"]:item for item in records}
        ids=[p[1] for p in roads["rows"] if p[0]==tick]
        require(len(current)==len(records)==active+1 and set(ids)==set(current),"changed roster")
        if observe:
            observe(tick,current,ids)
        if observe_save:
            observe_save(tick,current,ids,raw)
        points.extend(current[vid]["xyz"] for vid in ids)
        field,rank=display(current[PLAYER]["_standing"])
        states.append([tick,field,rank])
    require(provenance.hexdigest()==entry["chain"] and fingerprint(points)==roads["pose_sha256"],
            "wrong saves or pose order")
    require(states[-1][2]==entry["rank"],"different final order panel")
    return states,points


def extract():
    original=ref.load(SOURCE)
    roads=ref.load(ROADS)
    require(roads["reference"]==digest(SOURCE) and roads["hz"]==HZ,"wrong series index")
    out=dict(roads=digest(ROADS),runs={})
    points={}
    for ed in EDITIONS:
        runs=out["runs"][ed]={}
        for name in SERIES:
            runs[name],points[ed,name]=reference(ARCHIVE/"lab"/f"{ed}-{name}",
                    original["runs"][ed][name],roads["runs"][ed][name])
    return out,points


def request(rows,xyz):
    positions=iter(xyz)
    lines=[]
    for _,done,active in frames(rows):
        frame=list(itertools.islice(positions,1+active))
        require(len(frame)==1+active,"incomplete batch")
        lines.append(" ".join(map(str,[done,active,*itertools.chain.from_iterable(frame)])))
    require(next(positions,None) is None and 1<=len(lines)<=1024,"excess data")
    return (str(len(lines))+"\n"+"\n".join(lines)+"\n").encode()


def compare(observed,actual,rows,scores):
    roster=list(frames(rows))
    require(len(roster)==len(actual)==len(observed)>0 and len(rows)==len(scores),"wrong sample count")
    gaps=[]
    failures=[]
    index=0
    for (tick,done,active),sample,expected in zip(roster,actual,observed):
        require(tick==expected[0],"shifted observation")
        batch=scores[index:index+1+active]
        index+=1+active
        if None in batch:
            require(sample is None,"rank despite missing road")
        else:
            player,*opponents=batch
            require(isinstance(sample,list) and len(sample)==2 and all(type(v) is int for v in sample)
                    and 1+done<=sample[1]<=sample[0]==1+done+active,"invalid rank")
            delta=[abs(x-player) for x in opponents]
            gaps.extend(delta)
            # Outside the overlap interval the position is determined by
            # recorded arrivals and the strict ordering of road scores.
            if not delta or min(delta)>12000:
                require(sample[1]==1+done+sum(x<=player for x in opponents),"inconsistent road rank")
        if sample!=expected[1:]:
            failures.append([tick,expected[1:],sample])
    return dict(total=len(actual),matched=len(actual)-len(failures),differences=failures,
                min_gap_mm=min(gaps,default=None))


def check_input(program,root):
    for mode,cases in {
        "rank":[b"0",b"1 1 12",b"1 0 1 348 720 5"],
        "route":[b"1025",b"1 0 0 0 extra",b"1 0 1.5e9 0"]
    }.items():
        command=[program,"--"+mode+"-scan","0900","--data",root]
        for text in cases:
            result=subprocess.run(command,input=text,capture_output=True,timeout=60)
            require(result.returncode and not result.stdout and result.stderr,"invalid sample not rejected")
        probes=[b"1 0 0 9999"] if mode=="route" else [b"1 0 0 0 0 9999",b"1 0 1 348 720 5 0 0 9999"]
        for text in probes:
            result=subprocess.run(command,input=text,capture_output=True,timeout=60)
            require(not result.returncode and not result.stderr and
                    json.loads(result.stdout)["samples"]==[None],"off-road estimate")


def run(program,stage,navigation):
    source,points=extract()
    require(source==ref.load(CONTROL),"different saves")
    roads=ref.load(ROADS)
    nav=ref.load(navigation)
    require(nav["programs"][ref.platform_of(program)]==digest(program),"different program")
    original=ref.load(SOURCE)
    check_input(program,ARCHIVE/PRIMARY/stage/"game")
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        groups=results[ed]={}
        for name,location in SERIES.items():
            path=location/f"pilot-{ed}.json"
            require(digest(path)==original["runs"][ed][name]["evidence"],"changed archive")
            ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(path)["inputs"])
            rows=roads["runs"][ed][name]["rows"]
            command=[program,"--rank-scan","0900","--data",root]
            process=subprocess.run(command,input=request(rows,points[ed,name]),capture_output=True,timeout=60)
            require(not process.returncode and not process.stderr,"rank scan failed")
            reply=json.loads(process.stdout)
            require(reply["profile"]=="road-rank-v1","unexpected profile")
            samples=reply["samples"]
            verdict=compare(source["runs"][ed][name],samples,rows,nav["results"][ed][name]["scores"])
            groups[name]=dict(samples=samples,verdict=verdict)
    return dict(platform=ref.platform_of(program),program=digest(program),
                reference=digest(CONTROL),navigation=digest(navigation),results=results)


def validate(report,navigation):
    known=ref.load(CONTROL)
    roads=ref.load(ROADS)
    nav=ref.load(navigation)
    require(report["reference"]==digest(CONTROL) and report["navigation"]==digest(navigation) and
            known["roads"]==nav["reference"]==digest(ROADS) and roads["reference"]==digest(SOURCE),
            "different control")
    programs=nav["programs"]
    require(report["programs"]==programs and set(programs)==TARGETS if "programs" in report else
            report["program"]==programs[report["platform"]],"different executable")
    require(set(report["results"])==set(EDITIONS),"missing edition")
    for ed,groups in report["results"].items():
        require(set(groups)==set(SERIES),"missing run")
        for name,record in groups.items():
            verdict=compare(known["runs"][ed][name],record["samples"],roads["runs"][ed][name]["rows"],
                            nav["results"][ed][name]["scores"])
            require(verdict==record["verdict"],"invalid verdict")


def merge(paths,navigation):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r,navigation)
        require(r["results"]==reports[0]["results"],"different simulation")
    return dict(programs={r["platform"]:r["program"] for r in reports},reference=digest(CONTROL),
                navigation=digest(navigation),results=reports[0]["results"])


def verify_matrix(report,tsv):
    with tsv.open(encoding="utf-8") as file:
        rows=[r for r in csv.DictReader(file,delimiter="\t") if r["id"]=="REF-36" and r["mode"]=="sim"]
    require("programs" in report and len(rows)==len(EDITIONS)*len(TARGETS),"incomplete REF-36")
    have={(r["edition"],r["platform"]):r["verdict"] for r in rows}
    for ed,groups in report["results"].items():
        status="different" if any(r["verdict"]["differences"] for r in groups.values()) else "match"
        for platform in TARGETS:
            require(have.get((ed,platform))==status,f"stale REF-36 {ed} {platform}")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--extract",action="store_true")
    mode.add_argument("--merge",nargs=3,type=Path)
    mode.add_argument("--audit",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--navigation",type=Path,default=NAVIGATION)
    parser.add_argument("--matrix",action="store_true")
    parser.add_argument("--strict",action="store_true")
    parser.add_argument("--out",type=Path)
    args=parser.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"bad stage or output mode")
    if args.extract:
        require(not args.matrix and not args.strict,"no native result to verify")
        result=extract()[0]
    else:
        if args.program:
            result=run(args.program.resolve(),args.stage,args.navigation)
        else:
            result=ref.load(args.audit) if args.audit else merge(args.merge,args.navigation)
        validate(result,args.navigation)
        if args.matrix:
            verify_matrix(result,ref.EVIDENCE.parent/"results.tsv")
    if args.out:
        args.out.write_bytes((json.dumps(result,allow_nan=False,separators=(",",":"))+"\n").encode())
    if not args.extract:
        failed=False
        for ed,groups in result["results"].items():
            for series,row in groups.items():
                v=row["verdict"]
                print(ed,series,v["matched"],"/",v["total"],"wrong place",v["differences"])
                failed |= ed==PRIMARY and bool(v["differences"])
        if args.strict and failed:
            raise SystemExit(2)


if __name__=="__main__":
    main()
