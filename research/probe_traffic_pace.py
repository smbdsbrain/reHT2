"""TRAFFIC-03. Compare like-for-like arc speeds over adjacent F8 intervals."""
import argparse
import json
from pathlib import Path

from compare_race import EDITIONS, HZ, SERIES, digest, ref, require
from compare_traffic import CONTROL, validate as validate_drive
from compare_traffic_routes import ACTUAL, ORIGINAL, validate as validate_paths

DRIVE=ref.EVIDENCE/"traffic-reht2.json"
REPORT=ref.EVIDENCE/"traffic-pace.json"


def speeds(anchors,projections,snapshots,classes):
    # Restrict both sides to intervals seen before payment by both players.
    # No filtering by apparent speed. A reused serial can produce an outlier.
    common={t for t,_,_ in snapshots}
    original=[[] for _ in range(3)]
    simulated=[[] for _ in range(3)]
    rejected=later=renewed=0
    require(len(anchors)==len(projections),"missing projections")
    for row,p in zip(anchors,projections):
        a,b,_,v=row[:4]
        require(a<b,"bad source interval")
        if a not in common or b not in common:
            later+=1
        elif p is None or p[5]>12000:
            rejected+=1
        else:
            original[classes[str(v)]].append(round(p[4]*HZ/(b-a)))
    previous={}
    at=0
    for tick,_,stream in snapshots:
        require(tick>at,"bad simulation interval")
        current={}
        for car in stream["active"]:
            ident,v,_,s=car[:4]
            if ident in previous:
                before,old,prior=previous[ident]
                require(old==v and s>=before,"changed driver")
                if prior==car[6]:
                    simulated[classes[str(v)]].append(round((s-before)*HZ/(tick-at)))
                else:
                    renewed+=1
            current[ident]=(s,v,car[6])
        previous=current
        at=tick
    return dict(observed=original,native=simulated,unbound_or_miss=rejected,after=later,renewed=renewed)


def quantiles(xs):
    rows=sorted(xs)
    require(rows and all(type(v)==int and v>=0 for v in rows),"empty or negative speed")
    return [len(rows),*[rows[(len(rows)-1)*q//100] for q in (10,50,90,100)]]


def measure():
    paths=ref.load(ACTUAL)
    profile=ref.load(DRIVE)
    validate_paths(paths)
    validate_drive(profile)
    require(paths["programs"]==profile["programs"],"different builds")
    anchor=ref.load(ORIGINAL)
    classes=ref.load(CONTROL)["classes"]
    results={}
    for ed in EDITIONS:
        runs={}
        for name in SERIES:
            runs[name]=speeds(anchor["runs"][ed][name],paths["results"][ed][name]["samples"],
                              profile["results"][ed][name]["drive"]["samples"],classes)
        tables={key:[quantiles([v for r in runs.values() for v in r[key][kind]]) for kind in range(3)]
                for key in ("observed","native")}
        results[ed]=dict(runs=runs,tables=tables)
    return dict(paths=digest(ACTUAL),drives=digest(DRIVE),results=results)


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--out",type=Path)
    args=cli.parse_args()
    data=measure()
    if args.out:
        args.out.write_bytes((json.dumps(data,separators=(",",":"))+"\n").encode())
    else:
        require(ref.load(REPORT)==data,"changed traffic pace")
    for edition,r in data["results"].items():
        print(edition,r["tables"])
