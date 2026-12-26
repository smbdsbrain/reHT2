"""Run one axis of wave 0 without launching Wine, starting a trip or rebuilding."""
import argparse
import json
from pathlib import Path
import subprocess
import time

import ref_compare as ref
from ref_inputs import digest, require
from road_checks import approaches, dock_cases, steering, LAB, EDITIONS
from tolerances import stopping_errors


def probes(build,config):
    suffix=".exe" if (build/config/"reht2_delivery.exe").exists() else ""
    target=(build/"tests"/config if suffix else build/"tests")/("test_steering"+suffix)
    game=(build/config if suffix else build)/("reht2_delivery"+suffix)
    return target.resolve(),game.resolve()


def brakes(probe, root, data, version=2):
    rows=[]
    for r in data["trials"]:
        a,b,c,d=r["edges"]
        require(0<a<=b<c<d,"bad command boundaries")
        rows.append((0,a,b-a,c-b,d-c))
    for group in ("coast","rolling"):
        for r in data.get(group,[]):
            rows.append((r["speed_mm_s"],0,0,r["ticks"],60))
    payload="".join(f"{version} {data['kg']} "+" ".join(map(str,row))+"\n" for row in rows)
    out=subprocess.run([probe,"stops",root],input=payload,text=True,capture_output=True,check=True,timeout=30)
    pairs=[[round(float(x),6) for x in line.split()] for line in out.stdout.splitlines()]
    require(len(pairs)==len(rows) and all(len(p)==2 for p in pairs),"missing stop")
    i=len(data["trials"])
    result=dict(predicted=pairs[:i])
    for group in ("coast","rolling"):
        if group in data:
            j=i+len(data[group])
            result[group]=dict(predicted=[p[1] for p in pairs[i:j]])
            i=j
    return result


def same_stops(a,b):
    return all(a[k]["predicted"]==b[k]["predicted"] for k in ("coast","rolling") if k in a) and (
            a["predicted"]==b["predicted"])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build",type=Path)
    parser.add_argument("--config",default="Release")
    parser.add_argument("--axis",choices=("atomic","brakes","dock","steering","all"),default="atomic")
    parser.add_argument("--edition",choices=EDITIONS)
    parser.add_argument("--keyboard",choices=("keys-v2","keys-v1"),default="keys-v2",
                        help="keys-v1 is a historical control for --axis brakes")
    parser.add_argument("--stage",default="xl")
    parser.add_argument("--evidence",type=Path,default=ref.EVIDENCE)
    parser.add_argument("--route",default="ai02")
    parser.add_argument("--dock",default="dmap01")
    parser.add_argument("--fresh-dock",help="additional checks from the current route")
    parser.add_argument("--report",type=Path,help="also require identical stops to a complete run")
    parser.add_argument("--out",type=Path)
    args=parser.parse_args()
    require(args.stage.isalnum() and args.route.isalnum() and
            all(x.isalnum() for x in (args.dock,args.fresh_dock) if x),"bad label")
    require(args.keyboard=="keys-v2" or args.axis=="brakes","historical keyboard is for brakes only")
    start=time.monotonic()
    probe,game=probes(args.build,args.config)
    if args.axis in ("atomic","all"):
        subprocess.run(["ctest","--test-dir",args.build,"-C",args.config,"-L","atomic",
                        "--no-tests=error","--output-on-failure"],check=True)
    if args.axis=="atomic":
        return 0
    full=ref.load(args.report) if args.report else None
    names=args.evidence/"sessions.json"
    labels=ref.load(names) if names.exists() else dict.fromkeys(EDITIONS,args.route)
    results={}
    for ed in ([args.edition] if args.edition else EDITIONS):
        path=args.evidence/f"pilot-{ed}.json"
        data=ref.load(path)
        root=ref.ROOT/".local/ref0"/ed/args.stage/"game"
        require(data["edition"]==ed and labels[ed].isalnum(),"wrong source")
        result={"reference":digest(path)}
        ok=True
        if args.axis in ("brakes","all"):
            ref.identify({k:digest(root/k) for k in ref.DATA},data["inputs"])
            predicted=brakes(probe,root,data["braking"],1 if args.keyboard=="keys-v1" else 2)
            if full:
                record=full["results"][ed]
                require(record["reference"]==digest(path) and same_stops(predicted,record["braking"]),
                        "batch differs from full replay")
            scores=stopping_errors(data["braking"],predicted)
            result["brakes"]=scores
            ok &= all(r["accepted"] for r in scores.values())
            print(ed,"brakes",args.keyboard,scores)
        if args.axis in ("dock","all"):
            cmd=[game,"--data",root,"--from","0302","--to","0900","--waybill",
                 "AUTO_MECCANO","21","285440625","1000000000","40000000000","1","--plan"]
            zone=json.loads(subprocess.check_output(cmd,timeout=30))["warehouse"]
            cases=[]
            if args.dock:
                cases.extend(dock_cases(LAB/(ed+"-"+args.dock),ed,data))
            if args.fresh_dock:
                cases.extend(dock_cases(LAB/(ed+"-"+args.fresh_dock),ed,data,True))
            require(cases,"no approaches selected")
            gates=approaches(probe,zone,cases)
            ok &= all(g["accepted"] for g in gates)
            result["gates"]=gates
            print(ed,"entries",len(gates),"failed",[g["id"] for g in gates if not g["accepted"]])
        if args.axis in ("steering","all"):
            motion=steering(probe,LAB/(ed+"-"+labels[ed]),data)
            result["steering"]=motion
            ok &= all(motion[k]["accepted"] and motion[k]["mae"]<motion["straight_"+k]
                      for k in ("heading","lateral"))
            print(ed,"steering",motion)
        result["accepted"]=ok
        results[ed]=result
    if args.out:
        args.out.write_bytes((json.dumps(results,indent=1)+"\n").encode())
    print(round(time.monotonic()-start,3),"seconds")
    return 0 if all(value["accepted"] for value in results.values()) else 2


if __name__=="__main__":
    raise SystemExit(main())
