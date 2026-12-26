"""RIVAL-07. Can a single distance threshold distinguish physical and distant drivers?"""
import argparse
from collections import defaultdict
import json
import math
from pathlib import Path

from compare_rejoin import (ARCHIVE, CONTROL, EDITIONS, PLAYER, ROADS, SERIES, SOURCE, digest,
                            matrix, pose_from_matrix, ref, reference, require)


def sample(ed,name,entry,roads):
    rows=[]
    previous={}

    def collect(tick,current,ids):
        human=current[PLAYER]
        require(human["_flags"]==1,"unsupported player flags")
        point=pose_from_matrix(matrix(human["_standing"]))[:3]
        for actor in ids:
            if actor==PLAYER:
                continue
            r=current[actor]
            require(r["_flags"] in (128,129),"unsupported driver flags")
            body=matrix(r["_standing"])[9:]
            require(all(abs(x)<1e6 for x in body),"invalid translation")
            active=r["_flags"]&1
            changed=int(actor in previous and previous[actor]!=body)
            distance=round(1000*math.dist(point,r["xyz"]))
            rows.append([tick,actor,active,distance,changed])
            previous[actor]=body

    reference(ARCHIVE/"lab"/f"{ed}-{name}",entry,roads,collect)
    return rows


def extract():
    original=ref.load(SOURCE)
    roads=ref.load(ROADS)
    runs={}
    for ed in EDITIONS:
        runs[ed]={name:sample(ed,name,original["runs"][ed][name],roads["runs"][ed][name])
                  for name in SERIES}
    return runs


def best_radius(rows):
    # Start with every sample distant. On crossing each distance all
    # vehicles at that distance must change class together.
    changes=defaultdict(int)
    errors=0
    for distance,active in rows:
        errors+=active
        changes[distance]+=1-2*active
    best=errors
    starts=[-1]
    for distance,delta in sorted(changes.items()):
        errors+=delta
        if errors<best:
            best=errors
            starts=[]
        if errors==best:
            starts.append(distance)
    return dict(minimum_errors=best,starts_mm=starts)


def summarise(groups,observed):
    require(set(groups)==set(observed)==set(SERIES),"missing series")
    points=[]
    changes=[]
    for name,rows in groups.items():
        previous={}
        require(len(rows)==observed[name]["total"] and
                [r[:2] for r in rows if r[2]]==[r[:2] for r in observed[name]["rows"]],
                "different active set")
        for tick,actor,active,distance,changed in rows:
            require(0<=distance<10**10 and active in (0,1) and changed in (0,1),"invalid state")
            if actor in previous:
                before,was=previous[actor]
                require(before<tick,"invalid time order")
                if not was and not active and changed:
                    changes.append([name,actor,before,tick])
            else:
                require(not changed,"changed before first sample")
            previous[actor]=tick,active
            points.append((distance,active))
    near=[d for d,a in points if a]
    distant=[d for d,a in points if not a]
    require(near and distant,"one-sided measurement")
    return dict(active=len(near),distant=len(distant),farthest_active_mm=max(near),
                nearest_distant_mm=min(distant),radius=best_radius(points),
                close=sum(d<=80000 for d in near),close_distant=sum(d<=80000 for d in distant),
                far=sum(d>=250000 for d in distant),far_active=sum(d>=250000 for d in near),
                changed_while_distant=changes)


def summaries(runs):
    known=ref.load(CONTROL)
    require(set(runs)==set(EDITIONS) and known["roads"]==digest(ROADS) and
            ref.load(ROADS)["reference"]==digest(SOURCE),"different reference")
    return {ed:summarise(groups,known["runs"][ed]) for ed,groups in runs.items()}


def validate(report):
    require(report["reference"]==digest(CONTROL) and report["summary"]==summaries(report["runs"]),
            "invalid summary")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out",type=Path)
    mode.add_argument("--audit",type=Path)
    args=parser.parse_args()
    if args.audit:
        report=ref.load(args.audit)
    else:
        runs=extract()
        report=dict(reference=digest(CONTROL),runs=runs,summary=summaries(runs))
    validate(report)
    if args.out:
        args.out.write_bytes((json.dumps(report,separators=(",",":"))+"\n").encode())
    for ed,record in report["summary"].items():
        print(ed,record)


if __name__=="__main__":
    main()
