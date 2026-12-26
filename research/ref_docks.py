"""Exercise additional arrivals from a verified checkpoint of a fresh trip."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import subprocess

from ref_inputs import require
from ref_pilot import ROOT, LAB, EDITIONS, read, reduce_trip
from reference.dock_lab_plan import VALIDATION


def measure(ed, stage, route, label):
    require(ed in EDITIONS and all(re.fullmatch("[a-z0-9]+",s) for s in (stage,route,label)),
            "invalid edition, stage or label")
    require(not (LAB/(ed+"-"+label)).exists(), "existing dock observations")
    trip=reduce_trip(LAB/(ed+"-"+route),ed,ROOT/".local/ref0"/ed/stage/"game")
    env=dict(os.environ,REHT2_BRAKE_FROM=route,REHT2_BRAKE_SHA=trip["saves"]["before"]["sha256"])
    subprocess.run(["bash","research/reference/run.sh",ed,stage,"sim",label,
                    "--freight","dockmap","--reps",str(len(VALIDATION))],cwd=ROOT,env=env,check=True)


def summarize(ed, stage, route, label, archive):
    from road_checks import dock_cases,gate_case
    require(all(re.fullmatch("[a-z0-9]+",s) for s in (stage,route,label,archive) if s),
            "invalid session name")
    road=LAB/(ed+"-"+route)
    data=reduce_trip(road,ed,ROOT/".local/ref0"/ed/stage/"game")
    cases=[gate_case(road)]
    if archive:
        cases.extend(dock_cases(LAB/(ed+"-"+archive),ed,data))
    cases.extend(dock_cases(LAB/(ed+"-"+label),ed,data,True))
    return [dict(**info,paid=zero is not None,samples=len(rows),
                 first_zero=None if zero is None else [round(x,6) for x in rows[zero][:3]],
                 stopped=[round(x,6) for x in rows[-1][:3]])
            for rows,zero,info in cases]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage",required=True)
    parser.add_argument("--label",required=True)
    parser.add_argument("--edition",choices=EDITIONS)
    parser.add_argument("--summary",type=Path,help="reduce existing observations without running Wine")
    parser.add_argument("--archive",help="also include an earlier set of parked trials")
    source=parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--sessions",type=Path)
    source.add_argument("--route")
    args=parser.parse_args()
    routes=read(args.sessions) if args.sessions else dict.fromkeys(EDITIONS,args.route)
    targets=[args.edition] if args.edition else EDITIONS
    if args.summary:
        reports={ed:summarize(ed,args.stage,routes[ed],args.label,args.archive) for ed in targets}
        args.summary.write_bytes((json.dumps(reports,indent=1)+"\n").encode())
        return
    require(not args.archive,"--archive requires --summary")
    with ThreadPoolExecutor(len(targets)) as pool:
        list(pool.map(lambda ed:measure(ed,args.stage,routes[ed],args.label),targets))


if __name__=="__main__":
    main()
