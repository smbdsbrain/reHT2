"""Independent AI traffic census and cab-space geometry from the archived F8 series."""
import argparse
import json
import math
import struct
from pathlib import Path

from compare_market import samples
from compare_navigation import CONTROL as ROADS, PLAYER
from compare_race import ARCHIVE, EDITIONS, SERIES, SOURCE, digest, ref, require
from compare_radio import fingerprint
from compare_rejoin import matrix, pose_from_matrix

CLASSES=("car","lorry","tractor")
CONTROL=ref.EVIDENCE/"traffic-original.json"


def vehicle_classes(vehicles):
    result={}
    for i,vehicle in enumerate(vehicles):
        roles=vehicle["ai_type"]
        roles={roles} if isinstance(roles,str) else set(roles)
        kind=vehicle["class"]
        if kind in CLASSES and not roles.intersection({"mafia","police"}) and (
                "dumb" if kind=="car" else "trucker") in roles:
            result[str(i)]=CLASSES.index(kind)
    return result


def view(eye,other):
    # Independent polar construction. Only physical axes contribute headings.
    dx,dy,dz=(other[i]-eye[i] for i in range(3))
    radius=math.hypot(dx,dy)
    bearing=math.atan2(dy,dx)-eye[3]
    along,side=radius*math.cos(bearing),radius*math.sin(bearing)
    angle=abs(math.remainder(other[3]-eye[3],math.tau))
    return [round(1000*along),round(1000*side),int(angle>math.pi/2),
            int(angle<math.acos(.7) and 0<along<=55 and abs(side)<3.3 and abs(dz)<=3)]


def destination(record):
    require(len(record)==48,"unexpected DSST size")
    tag,size,count,_,node,link,part,_,_,_,key=struct.unpack("<4sIIIiidiiii",record)
    require((tag,size,count,link,part,key)==(b"DSST",40,1,-1,0.,1) and 0<=node<10000,
            "unexpected traffic destination")
    return node


def collect(entities,classes):
    player=entities[0]
    require(player["vehicle"]==PLAYER and player["flags"]&1,"inactive player")
    eye=pose_from_matrix(matrix(player["_standing"]))
    rows=[]
    pairs=[]
    for item in entities:
        if item["kind"]!=8:
            continue
        variant=item["vehicle"]
        require(str(variant) in classes and item["flags"] in (0,1),"unexpected road user")
        distance=round(1000*math.dist(player["xyz"],item["xyz"]))
        # An inactive car may still contain a previous matrix.
        if item["flags"]:
            pose=pose_from_matrix(matrix(item["_standing"]))
            pairs.append(eye+pose)
            sight=view(eye,pose)
        else:
            sight=None
        rows.append([variant,distance,sight,destination(item["_destinations"])])
    return rows,pairs


def statistics(frames,classes):
    population=[]
    destinations={}
    types=[0]*3
    visible=facing=lead=0
    for _,rows in frames:
        population.append(len(rows))
        for variant,distance,sight,node in rows:
            require(type(node) is int and 0<=node<10000,"bad junction")
            destinations[str(node)]=destinations.get(str(node),0)+1
            require(type(distance) is int and 0<=distance<10000000 and str(variant) in classes,"bad car")
            types[classes[str(variant)]]+=1
            if sight is not None:
                require(len(sight)==4 and sight[2] in (0,1) and sight[3] in (0,1) and
                        sight[2]+sight[3]<=1,"invalid sight")
                visible+=1
                facing+=sight[2]
                lead+=sight[3]
    return dict(records=sum(population),classes=types,active=visible,facing=facing,lead=lead,
                minimum=min(population),maximum=max(population),destinations=destinations)


def ticks(ed,name,roads):
    return [t for t,v,*_ in roads["runs"][ed][name]["rows"] if v==PLAYER]


def extract(tables):
    models=tables.parent/"evehicles.json"
    classes=vehicle_classes(ref.load(models))
    variants=digest(tables/"evehicles.txt")
    require(variants==ref.load(ref.EVIDENCE/"company-reht2.json")["inputs"]["vehicles"],"wrong variants")
    roads=ref.load(ROADS)
    runs={}
    poses={}
    for ed,groups in ref.load(SOURCE)["runs"].items():
        runs[ed]={}
        for name,entry in groups.items():
            frames=[]
            pairs=[]
            marks=ticks(ed,name,roads)
            def capture(entities):
                observed,active=collect(entities,classes)
                frames.append([marks[len(frames)],observed])
                pairs.extend(active)
            samples(ARCHIVE/"lab"/f"{ed}-{name}",entry,capture,standing=True)
            require(len(frames)==len(marks),"different time grid")
            runs[ed][name]=dict(frames=frames,poses=fingerprint(pairs),summary=statistics(frames,classes))
            poses[ed,name]=pairs
    return dict(reference=digest(SOURCE),roads=digest(ROADS),models=digest(models),vehicles=variants,
                classes=classes,runs=runs),poses


def validate(report):
    roads=ref.load(ROADS)
    require(report["reference"]==digest(SOURCE)==roads["reference"] and report["roads"]==digest(ROADS)
            and report["vehicles"]==ref.load(ref.EVIDENCE/"company-reht2.json")["inputs"]["vehicles"]
            and set(report["runs"])==set(EDITIONS),"different archive")
    for ed,groups in report["runs"].items():
        require(set(groups)==set(SERIES),"missing series")
        for name,row in groups.items():
            frames=row["frames"]
            require([t for t,_ in frames]==ticks(ed,name,roads) and len(row["poses"])==64 and
                    row["summary"]==statistics(frames,report["classes"]),"invalid census")


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--tables",type=Path)
    cli.add_argument("--out",type=Path)
    args=cli.parse_args()
    require(not args.out or args.tables,"supply tables for extraction")
    value=extract(args.tables)[0] if args.tables else ref.load(CONTROL)
    validate(value)
    if args.out:
        args.out.write_bytes((json.dumps(value,separators=(",",":"),allow_nan=False)+"\n").encode())
    else:
        require(value==ref.load(CONTROL),"source has changed")
    for edition,series in value["runs"].items():
        for key,row in series.items():
            print(edition,key,row["summary"])
