"""Check the RNOD target selector against DSST and nearby changes in adjacent F8 saves."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import struct

from coverage_inventory import chunks
from compare_market import samples
from compare_race import ARCHIVE, EDITIONS, SERIES, SOURCE, digest, ref, require
from compare_radio import fingerprint
from probe_traffic import CONTROL, destination, validate as census

EVIDENCE=ref.EVIDENCE/"traffic-targets.json"


def catalogue(folder):
    nodes=[]
    endpoints=Counter()
    hashes={}
    for file in sorted(folder.iterdir(),key=lambda f:f.name.lower()):
        if file.suffix.lower()!=".way":
            continue
        require(file.stat().st_size<=1024*1024,"oversized WAY")
        hashes[file.name.lower()]=digest(file)
        tower=dict(chunks(file.read_bytes()))["WTWR"]
        for tag,room in chunks(dict(chunks(tower))["GDAT"]):
            require(tag=="GROM","wrong room")
            for kind,data in chunks(room):
                if kind=="RNOD":
                    fields=dict(chunks(data))
                    flag,=struct.unpack("<I",fields["FLAG"])
                    point=struct.unpack("<3d",fields["POSN"])
                    require(all(abs(x)<1e6 for x in point),"invalid point")
                    name=fields["NNAM"].rstrip(b"\0").decode("ascii")
                    nodes.append((flag,file.stem.lower(),name,point))
                if kind=="RSEG":
                    path=dict(chunks(data))["VDAT"]
                    count,=struct.unpack_from("<I",path)
                    require(2<=count<=4096 and len(path)==4+24*count,"invalid RSEG")
                    endpoints.update([struct.unpack_from("<3d",path,4),struct.unpack_from("<3d",path,len(path)-24)])
    require(len(nodes)==762 and sum(endpoints.values())==4518,"unexpected road inventory")
    return nodes,endpoints,fingerprint(hashes)


def selection(nodes,endpoints):
    return [[i,region,name,endpoints[point]] for i,(flag,region,name,point) in enumerate(nodes) if flag==2]


def compare_rows(frames,nodes,selected,archive):
    require(len(archive)==len(frames),"missing observations")
    previous={}
    same=reused=0
    switches=[]
    for entities,(tick,saved) in zip(frames,archive):
        current={}
        require([(v,k) for v,_,_,k in saved]==[(v,k) for _,v,k,_ in entities],"changed observation")
        for serial,variant,goal,point in entities:
            require(serial not in current and goal in selected,"duplicate or unknown target")
            current[serial]=(variant,goal,point)
            if serial not in previous:
                continue
            before,prior,origin=previous[serial]
            if before!=variant:
                reused+=1
                continue
            if goal==prior:
                same+=1
                continue
            # A matching slot and colour do not prove continuous identity.
            # Report both bounds, without inferring the point of the switch.
            old=nodes[prior][3]
            switches.append([tick,variant,prior,goal,round(1000*math.dist(origin,old)),
                             round(1000*math.dist(point,old))])
        previous=current
    return dict(same=same,reused=reused,switches=switches)


def extract(stage="lab13"):
    known=ref.load(CONTROL)
    census(known)
    data={}
    for ed in EDITIONS:
        nodes,endpoints,sha=catalogue(ARCHIVE/ed/stage/"game"/"ENV")
        chosen=selection(nodes,endpoints)
        selected={i for i,*_ in chosen}
        runs={}
        for name,run in ref.load(SOURCE)["runs"][ed].items():
            frames=[]
            def capture(entities):
                frames.append([(r["_serial"],r["vehicle"],destination(r["_destinations"]),r["xyz"])
                               for r in entities if r["kind"]==8])
            samples(ARCHIVE/"lab"/f"{ed}-{name}",run,capture,standing=True)
            runs[name]=compare_rows(frames,nodes,selected,known["runs"][ed][name]["frames"])
        data[ed]=dict(way=sha,nodes=chosen,runs=runs)
    return dict(census=digest(CONTROL),editions=data)


def validate(report):
    known=ref.load(CONTROL)
    require(report["census"]==digest(CONTROL) and set(report["editions"])==set(EDITIONS),"different census")
    for ed,result in report["editions"].items():
        rows=result["nodes"]
        selected={i for i,_,_,_ in rows}
        require(len(selected)==len(rows)==7 and all(n>=2 for _,_,_,n in rows) and
                set(result["runs"])==set(SERIES),"invalid WAY selection")
        for name,run in result["runs"].items():
            observed=known["runs"][ed][name]
            times={t for t,_ in observed["frames"]}
            require(selected==set(map(int,observed["summary"]["destinations"])),"missing or extra target")
            require(run["same"]>0 and run["reused"]>=0 and run["switches"] and all(
                t in times and str(v) in known["classes"] and a in selected and b in selected and
                a!=b and start>=0 and end>=0 for t,v,a,b,start,end in run["switches"]),"bad transition")
    require(report["editions"]["steam"]["nodes"]==report["editions"]["gog"]["nodes"],"different nodes")


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--out",type=Path)
    cli.add_argument("--stage",default="lab13")
    cli.add_argument("--audit",action="store_true")
    args=cli.parse_args()
    require(args.stage.isalnum() and not (args.out and args.audit),"bad mode")
    value=ref.load(EVIDENCE) if args.audit else extract(args.stage)
    validate(value)
    if args.out:
        args.out.write_bytes((json.dumps(value,separators=(",",":"))+"\n").encode())
    else:
        require(value==ref.load(EVIDENCE),"changed source")
    for edition,r in value["editions"].items():
        print(edition,r["nodes"],r["runs"])
