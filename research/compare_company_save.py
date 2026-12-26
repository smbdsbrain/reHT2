"""Cross-process and cross-platform checks for the RHTC economic snapshot."""
import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from compare_company import (ARCHIVE, EDITIONS, TARGETS, SOURCE, FEE, PERIOD, check_work,
                             launch, ref, digest, require)

COMPANY = ref.EVIDENCE/"company-reht2.json"


def expect_error(cmd, text, code=1):
    p = subprocess.run(cmd, capture_output=True, timeout=60)
    require(p.returncode==code and text.encode() in p.stderr, f"missing refusal {text}")


def verify_second(r, first):
    company = r["company"]
    work = company["work"]
    require(r["delivered"] and r["opening_micro"]==first["balance_micro"] and
            company["status"]=="continued" and company["logo"]==first["logo"] and
            company["employees"]==1 and company["driver"]==first["driver"] and
            company["licences_before"]==company["licences_after"]==company["licences"]==0 and
            company["first_expiry"]==0 and all(company[k]==first[k] for k in
                ("profile","candidate","slot","price","fee_micro","capacity_kg","hp")) and
            company["tick"]==first["tick"]+r["tick"]+work["ticks"],"lost owner or time")
    distance = first["used_mm"]+work["distance_mm"]
    due = (distance-1)//PERIOD
    require(work["ticks"]>0 and work["distance_mm"]>0 and work["transaction_micro"]>0 and
            work["delivered"] and not work["left"] and work["renewals"]==due==2 and
            work["wages_micro"]==due*FEE and company["used_mm"]==distance-due*PERIOD and
            company["worker_micro"]==first["worker_micro"]+work["wages_micro"] and
            company["after_hire_micro"]==r["opening_micro"]+r["transaction_micro"] and
            company["balance_micro"]==company["after_hire_micro"]+work["transaction_micro"]-due*FEE,
            "lost contract remainder or repeated debit")
    return company


def run(program, tables, stage, dest, exchange):
    platform = ref.platform_of(program)
    dest.mkdir(exist_ok=True,parents=True)
    reference = ref.load(COMPANY)
    source = None
    if exchange:
        source = ref.load(exchange.with_suffix(".json"))
        require(source["platform"] in TARGETS-{platform} and not source["exchange"] and
                source["reference"]==digest(COMPANY), "expected independent source platform")
    goods, vehicles = [tables/n for n in ("merchandise.txt","evehicles.txt")]
    require(digest(goods)==reference["inputs"]["goods"] and digest(vehicles)==reference["inputs"]["vehicles"]
            and digest(SOURCE)==reference["inputs"]["start"],"different tables")
    path = ref.load(SOURCE)["runs"]["steam"]["ai02"]["grid"][-1]["xyz"]
    start = ["--race","--entrant","19","90000",*map(str,path)]
    report = {}
    for ed in EDITIONS:
        root = ARCHIVE/ed/stage/"game"
        cmd = [program,"--data",root,"--goods",goods,"--vehicles",vehicles,
               "--offer","AUTO_MECCANO","21","--pilot"]
        prior = (exchange or dest)/f"{ed}.rhtc"
        first = reference["results"][ed]["scenario"]["hired"]
        if not exchange:
            r = launch(cmd+start+["--hire","72",str(FEE),"--work","--company-save",prior])
            require(r["company"]==first and prior.stat().st_size==180 and prior.read_bytes()[:8]==b"RHTC\x08\0\0\0","unexpected first snapshot")
            check_work(first)
        initial = digest(prior)
        if source:
            require(source["results"][ed]["initial"]==initial, "different source snapshot")
        output = dest/f"{ed}-next.rhtc"
        load = cmd+["--solo","--company-load",prior]
        r = launch(load+["--worker","2","--company-save",output])
        final = verify_second(r,first)
        require(digest(prior)==initial and digest(output)!=initial,"source snapshot changed")
        report[ed] = dict(initial=initial,continued=digest(output),result=final)
        if exchange:
            continue
        with TemporaryDirectory(dir=dest) as tmp:
            copy = Path(tmp)/"copy.rhtc"
            copy.write_bytes(prior.read_bytes())
            launch(cmd+["--solo","--company-load",copy,"--worker","2","--company-save",copy])
            require(digest(copy)==digest(output),"in-place resume mismatch")
            foreign = b"unrelated user file"
            copy.write_bytes(foreign)
            expect_error(load+["--worker","2","--company-save",copy],"foreign_output")
            require(copy.read_bytes()==foreign,"overwrote a foreign file")
            broken = bytearray(prior.read_bytes())
            broken[-1] ^= 1
            copy.write_bytes(broken)
            expect_error(cmd+["--solo","--company-load",copy],"invalid_company_file")
            expect_error(load+["--worker","1"],"unknown_employee",2)
            expect_error(load+["--opening-micro","1000"],"incompatible_options",2)
            other = cmd.copy()
            other[2]=ARCHIVE/("gog" if ed=="steam" else "steam")/stage/"game"
            expect_error(other+["--solo","--company-load",prior],"company_dataset")
    return dict(reference=digest(COMPANY),platform=platform,program=digest(program),
                exchange=exchange is not None,source=source["platform"] if source else None,results=report)


def merge(paths):
    reports = [ref.load(path) for path in paths]
    require(len(reports)==6 and {(r["platform"],r["exchange"]) for r in reports}==
            {(p,ex) for p in TARGETS for ex in (True,False)},"missing platform")
    expected = reports[0]["results"]
    require(set(expected)==set(EDITIONS) and expected["steam"]["initial"]!=expected["gog"]["initial"],
            "unexpected edition keys")
    programs = {r["platform"]:r["program"] for r in reports if not r["exchange"]}
    sources = {r["platform"]:r["source"] for r in reports if r["exchange"]}
    require(set(sources.values())==TARGETS and all(k!=v for k,v in sources.items()),
            "incomplete exchange")
    for r in reports:
        require(r["program"]==programs[r["platform"]] and r["reference"]==digest(COMPANY) and
                r["results"]==expected,"economic snapshot mismatch")
    return dict(reference=digest(COMPANY),programs=programs,read_from=sources,results=expected)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",type=Path,nargs=6)
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--dest",type=Path)
    parser.add_argument("--exchange",type=Path,help="read files in DIR with source report DIR.json")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.program:
        require(args.tables and args.dest,"missing directory")
        report=run(args.program.resolve(),args.tables,args.stage,args.dest,args.exchange)
    else:
        report=merge(args.merge)
    args.out.write_bytes((json.dumps(report,indent=1,allow_nan=False)+"\n").encode())
    for ed,data in report["results"].items():
        print(ed,data["result"]["balance_micro"],data["result"]["used_mm"],data["continued"])


if __name__=="__main__":
    main()
