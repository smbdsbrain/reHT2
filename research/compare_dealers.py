"""Exercise each dealer row and the reserve, payment, delivery and refund sequence."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

from compare_company import ARCHIVE, EDITIONS, TARGETS, ref, digest, require, launch
from compare_company_save import expect_error

UNIT=10**6
OPEN=40000*UNIT
FEE=120*UNIT
DELTA=10000*UNIT
PAY=9906794979


def listing(vd, original, vehicles):
    index={v["id"]:i for i,v in enumerate(vehicles)}
    inventory=ref.load(ref.ROOT/"coverage/inventory.json")["kb"]["dealers"]
    require(vd["profile"]=="vd-v1" and len(vd["rows"])==len(inventory)==len(original)==160
            and len(index)==len(vehicles)==158, "incomplete catalogue")
    groups={}
    ids=[]
    for row,source,entry in zip(vd["rows"],original,inventory):
        key=source["id"]
        variant=index.get(key)
        require(entry==[key] and row==dict(key=key,label=source["name"],variant=variant),
                "label or link mismatch")
        ids.append(variant)
        if variant is None:
            continue
        v=vehicles[variant]
        if "trucker" in v["ai_type"]:
            groups.setdefault(v["name"],[]).append(variant)
    require(vd["models"]==list(groups.values()) and len(groups)==28 and
            {i for i,v in enumerate(ids) if v is None}=={49,152}, "wrong selectable groups")
    return ids


def verify_card(card, i, v, slots):
    require(card["id"]==i and card["slot"]==slots[i] and card["price"]==v["purchase_price"]
            and card["hp"]==v["display_power_hp"] and card["color"]==v["color"], "wrong vehicle")
    if v["class"]=="tractor":
        require(not card["capacity_kg"],"bare tractor with payload")


def exercise(cmd, vd, original, vehicles, slots):
    ids=listing(vd,original,vehicles)
    accepted=[]
    refused=[]
    keys={v:"N"*m+"+"*c or "NP" for m,colors in enumerate(vd["models"])
          for c,v in enumerate(colors)}
    for i in ids:
        if i is None:
            continue
        start=63 if i!=63 else 72
        cash=200000*UNIT
        initial=cmd+["--owned",str(start),"--opening-micro",str(cash)]
        v=vehicles[i]
        buy=launch(initial+["--trade",str(i)])
        reserve=launch(initial+["--reserve",str(i),str(FEE)])
        for action in (buy,reserve):
            require(action["profile"]=="dealer-v1" and action["previous"]==start
                    and action["opening_micro"]==cash and action["balance_micro"]==
                    cash+action["transaction_micro"], "ledger mismatch")
        if i not in keys:
            for r in (buy,reserve):
                require(r["status"]=="unavailable" and not r["transaction_micro"] and
                        not r["reserved"] and r["owned"]["id"]==start,"inactive sale")
            refused.append(i)
            continue
        diff=(vehicles[start]["purchase_price"]-v["purchase_price"])*UNIT
        require(buy["status"]=="bought" and buy["transaction_micro"]==diff and
                reserve["status"]=="reserved" and reserve["transaction_micro"]==-FEE and
                reserve["owned"]["id"]==start and reserve["fee_micro"]==FEE, "bad deal")
        verify_card(buy["owned"],i,v,slots)
        menu=launch(initial+["--browse",keys[i]])
        require(menu["selected"]==reserve["reserved"]==buy["owned"] and
                menu["balance_micro"]==cash,"menu and purchased vehicle differ")
        accepted.append(i)
    serialized=json.dumps(vd,sort_keys=True).encode()
    return dict(rows=ids,sold=accepted,refused=refused,models=vd["models"],
                catalog_sha256=hashlib.sha256(serialized).hexdigest())


def flow(cmd, trip, folder):
    booked=folder/"reserved.rhtc"
    bought=folder/"owned.rhtc"
    paid=folder/"paid.rhtc"
    def fresh(amount):
        return cmd+["--owned","63","--opening-micro",str(amount)]
    a=launch(fresh(OPEN)+["--reserve","72",str(FEE),"--company-save",booked])
    b=launch(cmd+["--company-load",booked,"--collect","--company-save",bought])
    require(a["status"]=="reserved" and a["reserved"]==b["owned"] and b["status"]=="bought"
            and b["opening_micro"]==a["balance_micro"]==OPEN-FEE and
            b["balance_micro"]==OPEN-FEE-DELTA and b["reserved"] is None, "reservation lost")
    extra=launch(cmd+["--company-load",bought,"--collect"])
    require(extra["status"]=="missing" and not extra["transaction_micro"], "double collection")
    reject=launch(cmd+["--company-load",booked,"--reserve","63",str(FEE)])
    require(reject["status"]=="pending" and reject["balance_micro"]==a["balance_micro"],"double booking")
    drive=trip+["--company-load",bought,"--solo","--pilot","--offer","AUTO_MECCANO"]
    expect_error(drive+["21"],"not_owned_vehicle",2)
    c=launch(drive+["19","--company-save",paid])
    require(c["delivered"] and c["company"]["owned"]==72 and c["opening_micro"]==b["balance_micro"]
            and c["transaction_micro"]==PAY and c["company"]["balance_micro"]==OPEN-FEE-DELTA+PAY,
            "delivery did not use the purchased vehicle")
    d=launch(cmd+["--company-load",paid,"--trade","63"])
    require(d["previous"]==72 and d["owned"]["id"]==63 and d["transaction_micro"]==DELTA
            and d["tick"]==c["tick"]==142033 and d["balance_micro"]==OPEN-FEE+PAY,"refund")
    limits=[]
    for offset in (-1,0,1):
        m=DELTA+offset
        r=launch(fresh(m)+["--trade","72"])
        limits.append([r["status"],r["balance_micro"],r["owned"]["id"]])
    p=folder/"poor.rhtc"
    launch(fresh(DELTA+FEE-1)+["--reserve","72",str(FEE),"--company-save",p])
    previous=digest(p)
    failed=launch(cmd+["--company-load",p,"--collect","--company-save",p])
    require(failed["status"]=="funds" and digest(p)==previous,"failed sale changed reservation")
    return dict(balances=[r["balance_micro"] for r in (a,b,c["company"],d)],
                snapshots=[digest(p) for p in (booked,bought,paid)], limits=limits,
                ticks=c["tick"],payment=c["transaction_micro"],double=extra["status"],
                blocked=reject["status"],poor=failed["status"])


def validate(result):
    info=result["stock"]
    ids=info["rows"]
    valid=[i for i in ids if i is not None]
    sold=info["sold"]
    refused=info["refused"]
    models=info["models"]
    require(len(ids)==160 and [i for i,x in enumerate(ids) if x is None]==[49,152] and
            sorted(valid)==sorted(sold+refused)==list(range(158)) and
            len(sold)==108 and len(refused)==50 and len(models)==28 and all(models) and
            sorted(i for group in models for i in group)==sorted(sold),"incomplete dealer sweep")
    f=result["flow"]
    require(len(f["snapshots"])==3 and all(len(h)==64 for h in f["snapshots"]),"missing states")
    require(f["limits"]==[["funds",DELTA-1,63],["bought",0,72],["bought",1,72]] and
            f["balances"]==[OPEN-FEE,OPEN-FEE-DELTA,OPEN-FEE-DELTA+PAY,OPEN-FEE+PAY] and
            f["payment"]==PAY and f["ticks"]==142033 and f["double"]=="missing" and
            f["blocked"]=="pending" and f["poor"]=="funds" and len(set(f["snapshots"]))==3,
            "incomplete payment controls")


def run(program, inspector, folder, stage, cache):
    platform=ref.platform_of(program)
    require(platform==ref.platform_of(inspector),"mixed architectures")
    names=folder/"dealers.json"
    variants=folder/"evehicles.json"
    inputs={k:folder/"sch_decoded"/(k+".txt") for k in ("merchandise","vd","evehicles")}
    source=ref.load(ref.EVIDENCE/"company-reht2.json")
    require(digest(variants)==source["inputs"]["catalog"] and
            digest(inputs["evehicles"])==source["inputs"]["vehicles"] and
            digest(inputs["merchandise"])==source["inputs"]["goods"],"unknown input")
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(ref.EVIDENCE/f"pilot-{ed}.json")["inputs"])
        vd=launch([inspector,root,"--vehicles",inputs["evehicles"],"--dealers",inputs["vd"]])
        slots=source["results"][ed]["catalog"]["verified_slots"]
        with TemporaryDirectory() as tmp:
            work=Path(tmp)
            def commands(base,tables):
                trip=[program,"--data",base,"--goods",tables["merchandise"],"--vehicles",tables["evehicles"]]
                return [program,"--garage",tables["vd"],*trip[1:]],trip
            garage,trip=commands(root,inputs)
            job=flow(garage,trip,work)
            if cache:
                # The read-only comparisons can avoid hundreds of slow cross-filesystem scans under WSL.
                # Only the three required asset families are staged in a private temporary directory.
                mirror=work/"input"
                (mirror/"ENV").mkdir(parents=True)
                def stage_file(path,out):
                    shutil.copyfile(path,out)
                    require(digest(path)==digest(out),"input changed while staging")
                    return out
                for p in (root/"vehicle.tech",root/"merchandise.sch"):
                    stage_file(p,mirror/p.name)
                for p in (root/"ENV").iterdir():
                    if p.suffix.lower()==".way":
                        stage_file(p,mirror/"ENV"/p.name)
                garage,_=commands(mirror,{k:stage_file(p,work/p.name) for k,p in inputs.items()})
            stock=exercise(garage,vd,ref.load(names),ref.load(variants),slots)
        results[ed]=dict(stock=stock,flow=job)
        validate(results[ed])
        print(platform,ed,len(stock["rows"]),len(stock["sold"]),len(stock["refused"]),job["balances"],flush=True)
    return dict(platform=platform,programs=dict(delivery=digest(program),inspector=digest(inspector)),
                inputs={k:digest(p) for k,p in dict(inputs,names=names,variants=variants).items()},
                results=results)


def merge(paths):
    reports=[ref.load(path) for path in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    first=reports[0]
    require(set(first["results"])==set(EDITIONS),"missing edition")
    for result in first["results"].values():
        validate(result)
    for r in reports[1:]:
        require(r["inputs"]==first["inputs"] and r["results"]==first["results"],"platform mismatch")
    require(all(a!=b for a,b in zip(first["results"]["steam"]["flow"]["snapshots"],
                                     first["results"]["gog"]["flow"]["snapshots"])),
            "missing edition marker")
    return dict(profile="dealer-v1",scope="internal",inputs=first["inputs"],
                programs={r["platform"]:r["programs"] for r in reports},results=first["results"])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    modes=parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--program",type=Path)
    modes.add_argument("--merge",nargs=3,type=Path)
    parser.add_argument("--inspect",type=Path)
    parser.add_argument("--kb-data",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--cache",action="store_true",help="stage the sweep's inputs in a temporary directory")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.program:
        require(args.inspect and args.kb_data,"missing inspector or data")
        report=run(args.program.resolve(),args.inspect.resolve(),args.kb_data,args.stage,args.cache)
    else:
        report=merge(args.merge)
    args.out.write_bytes((json.dumps(report,indent=1,allow_nan=False)+"\n").encode())


if __name__=="__main__":
    main()
