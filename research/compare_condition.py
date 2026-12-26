"""Run two paid jobs with saved condition and a live garage across native executables."""
import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from compare_market import (ARCHIVE, EDITIONS, TARGETS, digest, expect_error, launch,
                            ref, require)


def condition(run):
    return {k:run[k] for k in ("fuel_ppm","tyres_ppm","brakes_ppm","heat_ppm","odometer_mm",
                                "capacity_ul","equipment")}


def card(run):
    return dict(condition=condition(run),cash=run["balance_micro"],tick=run["company"]["tick"],
                consumed_ul=run["consumed_ul"],travel_mm=run["trip_mm"],calls=run["road_calls"])


def peek(args):
    p=subprocess.run([*args,"--player"],input=b"Num+\nNum-\n",capture_output=True,timeout=60)
    require(p.returncode==3 and not p.stderr,"unexpected cancellation")
    opened,loaded,cancelled=map(json.loads,p.stdout.splitlines())
    require(not opened["trip_mm"] and not opened["consumed_ul"] and
            condition(opened)==condition(loaded)==condition(cancelled),"load or cancellation reset truck")
    return condition(opened)


def sample(program,root,files,dest,external,ed):
    common=["--data",root,"--goods",files["merchandise"],"--vehicles",files["evehicles"]]
    garage=[program,"--garage",files["vd"],*common]
    road=[program,*common,"--offer","AUTO_MECCANO","21","--solo"]
    with TemporaryDirectory() as work:
        new=Path(work)/"depot.rhtc"
        initial=launch(garage+["--owned","63","--opening-micro","40000000000","--populate","42",
                               "--company-save",new])
        require(initial["owned"]["slot"]==21 and len(initial["market"])==55,"bad setup")
        local=dest/f"{ed}.rhtc"
        first=launch(road+["--pilot","--company-load",new,"--company-save",local,"--extra-tank"])
        require(first["delivered"] and first["capacity_ul"]==510000031 and first["equipment"]==1
                and 0<first["fuel_ppm"]<1000000 and 0<first["brakes_ppm"]<1000000 and
                0<first["tyres_ppm"]<1000000 and not first["road_calls"] and
                first["odometer_mm"]==first["trip_mm"]>0,"invalid saved job")
        path=external/f"{ed}.rhtc" if external else local
        require(path.read_bytes()==local.read_bytes() and
                path.read_bytes()[:8]==b"RHTC\x04\0\0\0","export differs")
        after=Path(work)/"after.rhtc"
        load=["--company-load",path]
        require(peek(road+load)==condition(first),"condition reset at load")
        expect_error(road+load+["--pilot","--fuel-ppm","1000000"],"condition_override",2)
        second=launch(road+load+["--pilot","--auto-rescue","--company-save",after])
        require(second["delivered"] and second["opening_micro"]==first["balance_micro"] and
                second["company"]["tick"]==first["tick"]+second["tick"] and
                second["odometer_mm"]==first["odometer_mm"]+second["trip_mm"] and
                second["equipment"]==1 and len(second["road_calls"])==1 and
                second["service_spent_micro"]==1306000018 and
                second["balance_micro"]==second["opening_micro"]+second["transaction_micro"]-
                second["service_spent_micro"],"job continuity")
        resume=["--company-load",after]
        check=launch(garage+resume)
        require(len(check["market"])==55 and check["owned"]==initial["owned"],"market or owner lost")
        before=digest(after)
        booking=launch(garage+resume+["--company-save",after,"--reserve","72","120000000"])
        require(booking["status"]=="reserved" and peek(road+resume)==condition(second),"lost on booking")
        bought=launch(garage+resume+["--company-save",after,"--collect"])
        require(bought["owned"]["slot"]==19 and after.read_bytes()[4]==3,"stale condition after sale")
        return dict(first=card(first),second=card(second),snapshot=digest(path),continued=before,
                    exchanged=digest(after),parked=len(check["market"]),drivers=20,new_slot=bought["owned"]["slot"])


def run(program,tables,stage,dest,external):
    platform=ref.platform_of(program)
    dest.mkdir(exist_ok=True,parents=True)
    require(not external or dest.resolve()!=external.resolve(),"source and destination overlap")
    files={k:tables/f"{k}.txt" for k in ("merchandise","vd","evehicles")}
    inputs={k:digest(f) for k,f in files.items()}
    recorded=ref.load(ref.EVIDENCE/"dealer-reht2.json")["inputs"]
    require(all(v==recorded[k] for k,v in inputs.items()),"different tables")
    source=None
    if external:
        other=ref.load(external.with_suffix(".json"))
        source=other["platform"]
        require(source in TARGETS-{platform} and not other["source"],"expected a foreign writer")
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(ref.EVIDENCE/f"pilot-{ed}.json")["inputs"])
        results[ed]=sample(program,root,files,dest,external,ed)
    return dict(platform=platform,program=digest(program),inputs=inputs,source=source,results=results)


def validate(results):
    require(set(results)==set(EDITIONS) and results["gog"]["snapshot"]!=results["steam"]["snapshot"],
            "missing edition identity")
    for run in results.values():
        first,second=run["first"],run["second"]
        require(run["parked"]==(55 if run.get("drivers")==20 else 47) and run["new_slot"]==19 and
                len({run[k] for k in ("snapshot","continued","exchanged")})==3,"missing garage transition")
        distance=0
        for trip in (first,second):
            cond=trip["condition"]
            distance+=trip["travel_mm"]
            require(trip["travel_mm"]>0 and trip["consumed_ul"]>0 and cond["equipment"]==1 and
                    cond["capacity_ul"]==510000031 and cond["odometer_mm"]==distance and
                    all(0<cond[key]<1000000 for key in ("fuel_ppm","brakes_ppm","tyres_ppm")) and
                    0<=cond["heat_ppm"]<=1000000,"invalid condition")
        require(0<first["tick"]<second["tick"] and not first["calls"] and len(second["calls"])==1,
                "unexpected service")
        call=second["calls"][0]
        require(call["before_ppm"]==0 and call["after_ppm"]==300000 and call["placed"] and
                call["price_micro"]==call["paid_micro"]==1306000018 and
                0<call["tick"]<=second["tick"]-first["tick"] and
                first["cash"]-40000000000==second["cash"]-first["cash"]+call["paid_micro"],
                "inconsistent account")


def merge(paths):
    rows=[ref.load(p) for p in paths]
    require(len(rows)==6 and {(r["platform"],bool(r["source"])) for r in rows}==
            {(p,ex) for p in TARGETS for ex in (True,False)},"missing platform")
    expected=rows[0]["results"]
    validate(expected)
    programs={r["platform"]:r["program"] for r in rows if not r["source"]}
    sources={r["platform"]:r["source"] for r in rows if r["source"]}
    require(set(sources.values())==TARGETS and all(k!=v for k,v in sources.items()),"incomplete exchange")
    for r in rows:
        require(programs[r["platform"]]==r["program"] and r["inputs"]==rows[0]["inputs"]
                and r["results"]==expected,"different condition results")
    return dict(inputs=rows[0]["inputs"],programs=programs,read_from=sources,results=expected)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",type=Path,nargs=6)
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--dest",type=Path)
    parser.add_argument("--exchange",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.program:
        require(args.tables and args.dest,"missing directory")
        result=run(args.program.resolve(),args.tables,args.stage,args.dest,args.exchange)
    else:
        result=merge(args.merge)
    args.out.write_bytes((json.dumps(result,indent=1,allow_nan=False)+"\n").encode())
    for ed,r in result["results"].items():
        print(ed,r["second"]["condition"],r["second"]["cash"])


if __name__=="__main__":
    main()
