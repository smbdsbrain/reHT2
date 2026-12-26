"""Local stability probe, without changing the reference or any tolerances."""
import argparse
from pathlib import Path
import json

from compare_race import (APPROACH, ARCHIVE, AWARDS, PRIMARY, SOURCE, SERIES, TARGETS, award_result,
                          approach_result, approach_trace,
                          digest, grid_args, invoke, measured, ref, require, verdict)


def run(program,goods,stage="lab13",joint=False):
    source=ref.load(SOURCE)
    require(source["goods"]==digest(goods),"different goods")
    awards=ref.load(AWARDS)
    require(awards["reference"]==digest(SOURCE),"different reference")
    root=ARCHIVE/PRIMARY/stage/"game"
    base=[program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21"]
    if joint:
        base+=["--auto-rescue","--radars"]
    approach_source=ref.load(APPROACH)
    require(approach_source["reference"]==digest(SOURCE),"different approach source")
    result={}
    for s in SERIES:
        observed=source["runs"][PRIMARY][s]
        points=approach_source["runs"][PRIMARY][s]
        reports=[]
        for axis in ("x","y","late"):
            for sign in (-1,1):
                grid=[]
                for i,row in enumerate(observed["grid"]):
                    position=list(row["xyz"])
                    start=row["start"]
                    if axis=="late":
                        if i==len(observed["grid"])-1:
                            start+=120*sign
                    else:
                        position[0 if axis=="x" else 1]+=.5*sign
                    grid.append(dict(row,start=start,xyz=position))
                trial=invoke(base+grid_args(grid),PRIMARY)
                data=measured(trial,dict(observed,grid=grid))
                trace=approach_trace(trial["standings"],points)
                approach=approach_result(trace,observed,data["finish"],points)
                status=verdict(data,observed)
                prize=award_result(data,observed,awards["runs"][PRIMARY][s])
                reports.append(dict(axis=axis,sign=sign,finish=data["finish"],player=status["outcome"],
                                    intervals=status["intervals_ok"],winner=prize["winner"],
                                    award=prize["award_match"],approach_trace=trace,**approach))
                if joint:
                    reports[-1].update(gate_mm_s=[round(r["speed_m_s"]*1000) for r in trial["race"]["rivals"]],
                                       balance_micro=trial["balance_micro"],radars=len(trial["tickets"]),
                                       repairs=len(trial["road_calls"]))
        result[s]=reports
    return dict(reference=digest(SOURCE),approach_reference=digest(APPROACH),
                program=digest(program),platform=ref.platform_of(program),
                probes=result,**({"joint":True} if joint else {}))


def validate(probes,joint=False):
    source=ref.load(SOURCE)["runs"][PRIMARY]
    awards=ref.load(AWARDS)["runs"][PRIMARY]
    require(set(probes)==set(SERIES),"missing probes")
    for s,rows in probes.items():
        points=ref.load(APPROACH)["runs"][PRIMARY][s]
        combinations={(axis,sign) for axis in ("x","y","late") for sign in (-1,1)}
        require(len(rows)==6 and {(r["axis"],r["sign"]) for r in rows}==combinations,"bad perturbations")
        for r in rows:
            require(("gate_mm_s" in r)==joint,"wrong drive profile")
            if joint:
                require(len(r["gate_mm_s"])==5 and all(0<v<3000 for v in r["gate_mm_s"]) and
                        r["radars"]==r["repairs"]==1 and r["balance_micro"]==45187540887,
                        "unexpected gate speed, service or settlement")
            expected=source[s]
            finish=r["finish"]
            require(len(finish)==5 and all(t>0 for t in finish),"missing competitor")
            result=approach_result(r["approach_trace"],expected,finish,points)
            require(all(r[k]==value for k,value in result.items()),"incorrect approach verdict")
            winner=expected["grid"][finish.index(min(finish))]["vehicle"]
            require(r["winner"]==winner and r["award"]==(winner==awards[s]["winner"]) and
                    r["intervals"]==verdict(dict(expected,finish=finish),expected)["intervals_ok"],
                    "incorrect probe verdict")


def merge(paths,joint=False):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    probes=reports[0]["probes"]
    for r in reports:
        require(r.get("joint",False)==joint and r["reference"]==digest(SOURCE) and r["approach_reference"]==digest(APPROACH) and
                r["probes"]==probes,"different simulation results")
    return dict(reference=digest(SOURCE),approach_reference=digest(APPROACH),
                programs={r["platform"]:r["program"] for r in reports},probes=probes,
                **({"joint":True} if joint else {}))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",type=Path,nargs=3)
    parser.add_argument("--goods",type=Path)
    parser.add_argument("--strict",action="store_true")
    parser.add_argument("--joint",action="store_true",help="exercise the REF-34 profile and depot approach")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    if args.program and not args.goods:
        parser.error("--program requires --goods")
    result=merge(args.merge,args.joint) if args.merge else run(args.program.resolve(),args.goods,joint=args.joint)
    validate(result["probes"],args.joint)
    args.out.write_bytes((json.dumps(result,indent=1)+"\n").encode())
    for name,rows in result["probes"].items():
        print(name,len(rows),"winner",sum(r["award"] for r in rows),
              "all intervals",sum(r["intervals"]==5 for r in rows),"player",sum(r["player"] for r in rows),
              "approach",sum(r["approach_match"] for r in rows))
    if args.strict and any(not r["award"] or not r["player"] or not r["approach_match"] or r["intervals"]!=5
                           for rows in result["probes"].values() for r in rows):
        raise SystemExit(2)


if __name__=="__main__":
    main()
