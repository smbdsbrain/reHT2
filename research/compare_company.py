"""Check the supplied vehicle tables and run a synthetic post-race hiring scenario."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

from compare_orders import ARCHIVE, EDITIONS, TARGETS, ref, digest, require
from compare_race import SOURCE, ORDERS

FEE = 120_000_000
COST = 32_000_000_000+FEE
PERIOD = 10_000_000


def launch(args):
    p = subprocess.run(args,capture_output=True,timeout=90)
    require(not p.returncode and not p.stderr, f"company scenario failed {p.stderr[:120]}")
    return json.loads(p.stdout)


def catalogue(report, source, table):
    require(report["profile"]=="evehicles-v1", "wrong profile")
    rows = report["variants"]
    require(len(rows)==len(source)==158, "incomplete fleet")
    slots = {table[57+i*2416+2342:57+i*2416+2372].split(b"\0")[0].decode("ascii"):i for i in range(43)}
    require(len(slots)==43, "ambiguous TECH")
    indexed = ref.load(ref.ROOT/"coverage/inventory.json")["kb"]["evehicles"]
    require(len(indexed)==len(rows),"different inventory")
    links = 0
    for i,(r,original) in enumerate(zip(rows,source)):
        roles = original["ai_type"]
        if isinstance(roles,str):
            roles = [roles]
        expected = dict(id=i,key=original["id"],node=original["name"],slot=slots[original["name"]],
                        category=original["class"],price=original["purchase_price"],
                        hp=original["display_power_hp"],color=original["color"],
                        trucker=int("trucker" in roles),traffic=int("dumb" in roles),
                        police=int("police" in roles),mafia=int("mafia" in roles))
        require(all(r[k]==v for k,v in expected.items()),f"variant mismatch {i}")
        require(indexed[i]==[r["key"],r["category"],r["color"]],f"VAR key mismatch {i}")
        links += len(r["trailers"])
        require(len(set(r["trailers"]))==len(r["trailers"]) and
                all(0<=j<len(rows) and rows[j]["category"]=="semitrailer" for j in r["trailers"]),
                "invalid trailer binding")
    missing = sorted(set(slots.values())-{r["slot"] for r in rows})
    require(missing==[42] and links==484, "unexpected coverage")
    return dict(count=len(rows),unbound=missing,trailer_links=links,
                verified_slots=[r["slot"] for r in rows],
                truckers=sum(r["trucker"] for r in rows),tankers=sum(r["tanker"] for r in rows),
                rows_sha256=hashlib.sha256(json.dumps(rows,sort_keys=True).encode()).hexdigest())


def check_work(company):
    require(company["status"]=="hired" and company["employees"]==1 and company["logo"] and
            company["licences_before"]==1 and not company["licences_after"],"incomplete hire")
    job = company["work"]
    due = (job["distance_mm"]-1)//PERIOD
    require(job["delivered"] and not job["left"] and job["renewals"]==due==1 and
            job["distance_mm"]-due*PERIOD==company["used_mm"] and
            job["wages_micro"]==due*FEE and job["transaction_micro"]>0 and
            company["worker_micro"]==COST+due*FEE and
            company["balance_micro"]==company["after_hire_micro"]-due*FEE+job["transaction_micro"],
            "bad work ledger")


def scenario(program, root, goods, variants):
    # A deliberately staggered grid for a win. Only the point comes from a known
    # position. This is not a recording of an original first-place delivery.
    point = ref.load(SOURCE)["runs"]["steam"]["ai02"]["grid"][-1]["xyz"]
    base = [program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21",
            "--pilot","--vehicles",variants]
    win = ["--race","--entrant","19","90000",*map(str,point)]

    def hire(money, field=win, variant=72):
        r = launch(base+field+["--hire",str(variant),str(FEE),"--work","--opening-micro",str(money)])
        company = r["company"]
        receipt = money+r["transaction_micro"]
        require(r["delivered"] and receipt==r["balance_micro"] and company["profile"]=="company-v1"
                and company["candidate"]==variant and company["fee_micro"]==FEE, "bad receipt")
        if company["status"]=="hired":
            require(company["after_hire_micro"]==receipt-company["price"]*10**6-FEE and
                    r["race"]["place"]==1 and r["race"]["first_delivery"]["driver"]==0,
                    "bad initial transfer")
        else:
            require(company["licences_before"]==company["licences_after"] and
                    company["balance_micro"]==receipt and not company["worker_micro"] and
                    not company["employees"] and not company["logo"] and "work" not in company,
                    "failed transaction changed ledger")
        return r["transaction_micro"],company

    payment, hired = hire(40_000_000_000)
    require(hired["slot"]==19 and hired["price"]==32000 and hired["hp"]==269 and
            hired["capacity_kg"]==10600, "wrong hiring card")
    check_work(hired)
    _, short = hire(COST-payment)
    require(short["status"]=="funds" and short["licences_after"]==1,"accepted exact funds")
    _, left = hire(COST-payment+1)
    job = left["work"]
    require(left["status"]=="hired" and job["left"] and not job["delivered"] and
            not job["renewals"] and PERIOD<job["distance_mm"]<PERIOD+1000 and
            left["balance_micro"]==1+COST-FEE and left["worker_micro"]==FEE and
            job["returned_micro"]==COST-FEE and job["notice"]=="NO_MONEY_FOR_ADVANCE" and
            not left["logo"] and not left["employees"] and not job["transaction_micro"],
            "broken automatic departure")
    _, lost = hire(40_000_000_000,["--race"])
    _, solo = hire(40_000_000_000,["--solo"])
    require(lost["status"]==solo["status"]=="no_licence","missing licence accepted")
    _, idle = hire(200_000_000_000,variant=100)
    require(idle["status"]=="hired" and idle["work"]=={"status":"no_order"} and
            idle["employees"]==1 and not idle["used_mm"],"idle contract")
    return dict(player_payment=payment,hired=hired,left=left,exact=short["status"],
                lost=lost["status"],solo=solo["status"],idle=idle["work"]["status"])


def run(program, inspector, folder, stage):
    goods, vehicles = [folder/"sch_decoded"/name for name in ("merchandise.txt","evehicles.txt")]
    inventory = folder/"evehicles.json"
    initial = ref.load(ORDERS)["inputs"]
    require(digest(goods)==initial["goods"] and digest(inventory)==initial["vehicles"], "wrong table")
    platform = ref.platform_of(program)
    require(platform==ref.platform_of(inspector),"mixed architectures")
    results = {}
    for ed in EDITIONS:
        root = ARCHIVE/ed/stage/"game"
        ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(ref.EVIDENCE/f"pilot-{ed}.json")["inputs"])
        catalog = catalogue(launch([inspector,root,"--vehicles",vehicles]),ref.load(inventory),
                            (root/"vehicle.tech").read_bytes())
        results[ed] = dict(catalog=catalog,scenario=scenario(program,root,goods,vehicles))
    return dict(platform=platform,programs=dict(inspector=digest(inspector),delivery=digest(program)),
                inputs=dict(vehicles=digest(vehicles),catalog=digest(inventory),
                            goods=digest(goods),start=digest(SOURCE)),results=results)


def validate_result(result):
    c = result["catalog"]
    require(c["count"]==len(c["verified_slots"])==158 and set(c["verified_slots"])==set(range(42))
            and c["unbound"]==[42] and c["trailer_links"]==484, "missing variants")
    s = result["scenario"]
    check_work(s["hired"])
    require(s["exact"]=="funds" and s["lost"]==s["solo"]=="no_licence"
            and s["idle"]=="no_order","missing control")
    require(s["hired"]["after_hire_micro"]==40_000_000_000+s["player_payment"]-COST,
            "wrong initial transfer")
    left=s["left"]
    if "returned_micro" in left["work"]:
        require(left["work"]["returned_micro"]==COST-FEE and left["worker_micro"]==FEE and
                left["work"]["notice"]=="NO_MONEY_FOR_ADVANCE","wrong release")
    else:
        require(left["worker_micro"]==COST,"invalid legacy balance")
    require(left["status"]=="hired" and left["work"]["left"] and left["balance_micro"]==1+left["work"].get("returned_micro",0)
            and not left["employees"] and not left["work"]["transaction_micro"], "wrong departure")


def merge(paths):
    reports = [ref.load(path) for path in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"wrong platforms")
    first = reports[0]
    require(set(first["results"])==set(EDITIONS) and first["inputs"]["start"]==digest(SOURCE),
            "missing edition or changed input")
    for result in first["results"].values():
        validate_result(result)
    for r in reports[1:]:
        require(r["inputs"]==first["inputs"] and r["results"]==first["results"],"platform mismatch")
    return dict(profile="company-v1",scope="internal",inputs=first["inputs"],
                programs={r["platform"]:r["programs"] for r in reports},results=first["results"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--program",type=Path)
    modes.add_argument("--merge",nargs=3,type=Path)
    parser.add_argument("--inspect",type=Path)
    parser.add_argument("--kb-data",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--out",type=Path,required=True)
    args = parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.program:
        require(args.inspect and args.kb_data,"missing inspector or data")
        report = run(args.program.resolve(),args.inspect.resolve(),args.kb_data,args.stage)
        for result in report["results"].values():
            validate_result(result)
    else:
        report = merge(args.merge)
    args.out.write_bytes((json.dumps(report,indent=1,allow_nan=False)+"\n").encode())
    for ed,result in report["results"].items():
        print(ed,result["catalog"]["count"],"variants",result["scenario"]["hired"]["work"])


if __name__=="__main__":
    main()
