"""Drive the wave 0 load, dashboard, radar and save checks without the original executables."""
import argparse
import csv
import json
from pathlib import Path

import compare_condition as condition
import compare_hud as hud
import compare_north as north
import compare_radar as radar
import compare_rescue as rescue
import compare_transmission as transmission
from compare_race import EDITIONS, PRIMARY, SERIES, TARGETS, digest, ref, require


PLATFORMS=("win64","win32","linux64")
READ_FROM=dict(win64="linux64",win32="win64",linux64="win32")


def save(path,data):
    path.parent.mkdir(parents=True,exist_ok=True)
    raw=(json.dumps(data,indent=1,allow_nan=False)+"\n").encode()
    if path.exists():
        require(path.read_bytes()==raw,f"result already exists with different content: {path}")
    else:
        with path.open("xb") as f:
            f.write(raw)
    return path


def local(work,stem):
    return [work/k/(stem+".json") for k in PLATFORMS]


def execute(work,program,tables,stage,exchange):
    key=ref.platform_of(program)
    dest=work/key
    if not exchange:
        for name,run in (("transmission",lambda:transmission.run(program,stage)),
                         ("hud",lambda:hud.run(program,tables,stage)),
                         ("rescue",lambda:rescue.run(program,tables,stage)),
                         ("record",lambda:condition.run(program,tables,stage,dest/"record",None))):
            save(dest/(name+".json"),run())
            print(key,name,flush=True)
    else:
        # Keep a private copy on each host so that simultaneous exchanges
        # can never consume one another's partially written aggregate.
        joint=save(dest/"combined.json",rescue.merge(local(work,"rescue")))
        other=work/READ_FROM[key]/"record"
        save(dest/"exchange.json",condition.run(program,tables,stage,dest/"exchange",other))
        print(key,"read",READ_FROM[key],flush=True)
        save(dest/"north.json",north.run(program,tables/"merchandise.txt",stage,joint))
        print(key,"north",flush=True)


def merge(work):
    out=work/"reports"
    for name,api in (("transmission",transmission),("hud",hud),("rescue",rescue)):
        save(out/(name+"-reht2.json"),api.merge(local(work,name)))
    save(out/"condition-reht2.json",condition.merge(local(work,"record")+local(work,"exchange")))
    save(out/"radar-reht2.json",radar.compare(out/"hud-reht2.json"))
    save(out/"north-power.json",north.merge(local(work,"north"),out/"rescue-reht2.json"))
    return out


def reconcile(h,r):
    trip=r["full"]
    calls=[{k:v for k,v in c.items() if k!="mm"} for c in trip["calls"]]
    require(h["calls"]==calls and trip["service_micro"]==h["service_micro"] and
            trip["fines_micro"]==h["fines_micro"]==sum(t["cost_micro"] for t in h["tickets"]) and
            trip["balance_micro"]==h["paid"]["cash_micro"]==h["accepted"]["cash_micro"]+
            trip["receipt_micro"]-trip["service_micro"]-trip["fines_micro"] and
            trip["frames"]==h["frames"],"dashboard and trip are inconsistent")


def audit(path):
    panel=ref.load(path/"hud-reht2.json")
    trip=ref.load(path/"rescue-reht2.json")
    gearbox=ref.load(path/"transmission-reht2.json")
    tickets=ref.load(path/"radar-reht2.json")
    garage=ref.load(path/"condition-reht2.json")
    midway=ref.load(path/"north-power.json")
    require(set(panel["programs"])==TARGETS and all(r["programs"]==panel["programs"]
            for r in (trip,gearbox,tickets,garage,midway)),"mixed binaries")
    require(all(panel["inputs"][k]==garage["inputs"][k] for k in ("merchandise","vd","evehicles"))
            and panel["inputs"]["merchandise"]==trip["inputs"]["goods"],"mixed tables")
    hud.validate(panel)
    rescue.validate(trip)
    transmission.validate(gearbox)
    condition.validate(garage["results"])
    require(garage["read_from"]==READ_FROM,"missing exchange")
    north.validate(midway,path/"rescue-reht2.json")
    require(tickets==radar.compare(path/"hud-reht2.json"),"invalid camera report")
    output={}
    for ed in EDITIONS:
        runs=output[ed]={}
        for name in SERIES:
            h=panel["results"][ed][name]
            r=trip["results"][ed][name]
            reconcile(h,r)
            flags={**h["checks"],**r["checks"],**r["joint"],
                   "ref30":gearbox["results"][ed][name]["ref30"],
                   "ref33":tickets["results"][ed][name]["ref33"]}
            verdicts={f"REF-{k}":flags[f"ref{k}"] for k in range(25,35)}
            crossings=midway["results"][ed][name]["verdict"]
            runs[name]=dict(checks=verdicts,rank=r["full"]["race"]["rank"],
                            winner=r["joint"]["winner"],finish_ok=r["joint"]["intervals_ok"],
                            north_ok=sum(p["result"]=="inside" for p in crossings),
                            balance_micro=r["full"]["balance_micro"])
    return output


def verify_matrix(summary,tsv):
    with tsv.open(encoding="utf-8") as file:
        data={(s["id"],s["edition"],s["platform"]):s["verdict"]
              for s in csv.DictReader(file,delimiter="\t") if s["mode"]=="sim"}
    for ed,runs in summary.items():
        for k in range(25,35):
            task=f"REF-{k}"
            passed=all(row["checks"][task] for row in runs.values())
            # No GOG F8 establishes a dry tank at the time of the request.
            expected="match" if passed else "blocked" if (ed,k)==("gog",27) else "different"
            for platform in PLATFORMS:
                require(data.get((task,ed,platform))==expected,f"stale matrix {task} {ed} {platform}")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase",choices=("record","exchange","merge","audit"))
    parser.add_argument("--program",type=Path)
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--work",type=Path)
    parser.add_argument("--matrix",action="store_true",help="verify the checked-in sim rows")
    parser.add_argument("--strict",action="store_true",help="require REF-25 through REF-34 on Steam")
    args=parser.parse_args()
    require(args.stage.isalnum() and (args.phase=="audit" or args.work),"missing work folder or bad stage")
    if args.phase in ("record","exchange"):
        require(args.program and args.tables and not (args.strict or args.matrix),
                "native phase requires program and tables, use strict or matrix at merge")
        execute(args.work,args.program.resolve(),args.tables,args.stage,args.phase=="exchange")
        return
    path=merge(args.work) if args.phase=="merge" else args.work or ref.EVIDENCE
    summary=audit(path)
    if args.matrix:
        verify_matrix(summary,ref.EVIDENCE.parent/"results.tsv")
    failed=False
    for ed,runs in summary.items():
        for name,r in runs.items():
            lost=[k for k,v in r["checks"].items() if not v]
            print(ed,name,"rank",r["rank"],"winner",r["winner"],"north",r["north_ok"],
                  "finish",r["finish_ok"],"balance_micro",r["balance_micro"],"unmatched",lost)
            failed |= ed==PRIMARY and bool(lost)
    if failed and args.strict:
        raise SystemExit(2)


if __name__=="__main__":
    main()
