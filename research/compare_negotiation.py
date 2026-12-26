"""Exercise rival calls, vehicle contact and accounting in the native game.

No prices, choices or finishing events from an original CB session are available.
Both installations supply data for this internal regression test.
"""
import argparse
import json
import math
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from compare_radio import (ARCHIVE, EDITIONS, TARGETS, digest, fingerprint, interleave,
                           launch, ref, require, stable)

CALL="toggle@1 next@39000 call@39000 "
PAY="@39000 confirm@39012 confirm@39012"
UNPAID={
    "cancel":("dump@39000 back@39012 confirm@39012","unavailable"),
    "refusal":("back@39000 call@39000 yield@39000 yield@39000","refused"),
    "lost":("dump@39000 confirm@43000 confirm@48000","unavailable"),
    "short":("dump@39000 confirm@39012","funds"),
}
WINDOW=range(22540,22660)


def price(rate,action):
    # Independent calculation from the gross tariff before the first arrival.
    half=(rate*1.5-rate)/2
    if action=="yield":
        return round(half*1e6)
    require(action=="dump" and half>0,"invalid request")
    step=10**max(0,min(2,int(math.log10(half)-.302)))
    return math.ceil(math.floor(half)/step)*step*10**6


def schedule(events):
    return [arg for x in events.split() for arg in ("--cb",x)]


def replay(args,commands,events,expected):
    process=subprocess.run(args+["--player","--cb-live"],capture_output=True,timeout=120,
                           input=interleave(commands,events))
    require(not process.returncode and not process.stderr,"live replay failed")
    *frames,receipt=process.stdout.splitlines()
    result=json.loads(receipt)
    require(stable(result)==stable(expected) and not result["cb_pending"],"replay changed result")
    if "cb" in expected:
        require(result["cb"]==expected["cb"],"different radio transcript")
    return [json.loads(row) for row in frames]


def contact(frames):
    rows={}
    for frame in frames:
        tick=frame["tick"]
        if tick not in WINDOW:
            continue
        pair=frame["race"]["rivals"][3:]
        require([r["slot"] for r in pair]==[22,25],"wrong pressure pair")
        rows[tick]=[[r["speed_m_s"],r["progress_m"]] for r in pair]
    require(sorted(rows)==list(WINDOW),"missing contact tick")
    return dict(count=len(rows),trace=fingerprint(list(rows.values())),
                peak=[max(row[i][0] for row in rows.values()) for i in range(2)],
                samples={str(t):rows[t] for t in (22564,22576,22600,22620,22648)})


def unpaid(base,plain,action):
    keys,reply=UNPAID[action]
    money=price(plain["rate"],"dump")-1 if action=="short" else plain["opening_micro"]
    run=launch(base+["--pilot","--opening-micro",str(money)]+schedule(CALL+keys))
    require(run["delivered"] and not run["cb_pending"] and "cb_spent_micro" not in run and
            run["race"]==plain["race"] and run["transaction_micro"]==plain["transaction_micro"] and
            run["balance_micro"]==money+plain["transaction_micro"],"unpaid call changed state")
    user=[x for x in run["cb"] if x["command"]!="refresh"]
    require(user[2]["selected"]==6 and user[-1]["result"]==reply and
            all("spent_micro" not in e for e in run["cb"]),"payment without consent")
    if action=="refusal":
        require(user[-2]["result"]==reply and not any("offer" in r for r in user),"rerolled")
    else:
        require(user[3]["offer"]["price_micro"]==price(plain["rate"],"dump") and
                "offer" not in user[-1],"stale quote")
    if action=="lost":
        switches=[e for e in run["cb"] if e["result"]=="lost"]
        confirms=user[4:]
        require(len(switches)>=2 and len(confirms)==2 and
                all(a["tick"]<b["tick"] and a["selected"]==b["selected"]==station and
                    b["command"]=="confirm" and b["result"]=="unavailable" and
                    "offer" not in a and "offer" not in b
                    for a,b,station in zip(switches,confirms,(5,129))),
                "replacement did not invalidate price")
        return dict(reply=reply,opening=money,balance=run["balance_micro"],events=fingerprint(run["cb"]),
                    lost=[[a["tick"],a["selected"],b["tick"]] for a,b in zip(switches,confirms)])
    return dict(reply=reply,opening=money,balance=run["balance_micro"],events=fingerprint(run["cb"]))


def paid(base,vehicles,plain,action,tmp):
    state=tmp/(action+".rhtc")
    args=base+["--vehicles",vehicles]
    keys=CALL+action+PAY
    run=launch(args+["--company-save",state,"--pilot","--trajectory"]+schedule(keys))
    events=run["cb"]
    quote=events[3]
    cost=price(plain["rate"],action)
    require(quote["selected"]==6 and quote["offer"]==dict(driver=5,request=action,price_micro=cost)
            and "spent_micro" not in quote and events[4]["result"]=="ok"
            and events[4]["mode"]==("off" if action=="dump" else "talking")
            and events[4]["balance_micro"]==run["opening_micro"]-cost
            and events[5]["result"]=="unavailable" and not run["cb_pending"],"consent failed")
    require(run["delivered"] and run["cb_spent_micro"]==cost and
            run["transaction_micro"]==plain["transaction_micro"] and run["receipt"]==plain["receipt"]
            and run["balance_micro"]==plain["balance_micro"]-cost==run["company"]["balance_micro"]
            and run["commands"]==plain["commands"] and run["trajectory"]==plain["trajectory"],
            "receipt, path or payment mismatch")
    saved=digest(state)
    live=tmp/(action+"-live.rhtc")
    frames=replay(args+["--company-save",live],run["commands"],keys,run)
    require(digest(live)==saved,"live company mismatch")
    preview=next(f for f in frames if "offer" in f["cb"])
    require(preview["tick"]==39000 and preview["cb"]["offer"]==quote["offer"],"missing price")
    first=next(f for f in frames if "spent_micro" in f["cb"])
    require(first["tick"]==39012 and first["cb"]["spent_micro"]==cost,"early debit")
    resumed=launch(args+["--company-load",state,"--pilot"])
    require(resumed["delivered"] and resumed["opening_micro"]==run["balance_micro"] and
            resumed["balance_micro"]==run["balance_micro"]+resumed["transaction_micro"]
            and "cb_spent_micro" not in resumed,"stale debit after reload")
    target=run["race"]["rivals"][4]
    record=run["competitors"][4]
    require(target["slot"]==record["slot"]==25 and target["integrity"]==1,"wrong vehicle")
    if action=="dump":
        require(not target["finish"] and target["retired"]==39012 and
                target["discarded_kg"]==record["kg_exact"] and
                target["transaction_micro"]==-round(math.sqrt(700*record["quantity"])*1e7),
                "incorrect cargo forfeit")
        require(first["race"]["rivals"][4]["xyz"]==[float(format(x,".12g")) for x in target["xyz"]],
                "withdrawn truck moved")
    else:
        require(target["conceded"]==39012 and not target["retired"] and target["finish"]>run["tick"]
                and target["transaction_micro"]==round(record["rate"]*1e6),"missing rival payment")
    return dict(spent=cost,receipt=run["transaction_micro"],balance=run["balance_micro"],
                reload=resumed["opening_micro"],company=saved,transcript=fingerprint(events),
                field=run["race"]["field"],place=run["race"]["place"],target=target,
                first=run["race"]["first_delivery"]["driver"],tick=run["tick"])


def run(program,tables,stage):
    files={k:tables/(k+".txt") for k in ("merchandise","evehicles")}
    inputs={k:digest(f) for k,f in files.items()}
    recorded=ref.load(ref.EVIDENCE/"dealer-reht2.json")["inputs"]
    require(all(v==recorded[k] for k,v in inputs.items()),"different tables")
    result={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(ref.EVIDENCE/f"pilot-{ed}.json")["inputs"])
        base=[program,"--data",root,"--goods",files["merchandise"],"--offer","AUTO_MECCANO","21","--race"]
        plain=launch(base+["--pilot","--trajectory"])
        require(plain["delivered"] and plain["race"]["place"]==6 and
                plain["race"]["first_delivery"]["driver"]==5 and "cb_spent_micro" not in plain,
                "unexpected control")
        events=" ".join(f"scan@{t}" for t in WINDOW)
        pair=contact(replay(base,plain["commands"],events,plain))
        with TemporaryDirectory() as tmp:
            result[ed]=dict(tick=plain["tick"],rate=plain["rate"],opening=plain["opening_micro"],
                            receipt=plain["transaction_micro"],commands=fingerprint(plain["commands"]),
                            contact=pair,unpaid={k:unpaid(base,plain,k) for k in UNPAID},
                            paid={k:paid(base,files["evehicles"],plain,k,Path(tmp)) for k in ("yield","dump")})
    return dict(platform=ref.platform_of(program),program=digest(program),inputs=inputs,results=result)


def validate(results):
    require(set(results)==set(EDITIONS),"missing game data")
    for row in results.values():
        trace=row["contact"]
        require(trace["count"]==len(WINDOW) and len(trace["peak"])==2 and
                all(0<v<20 for v in trace["peak"]) and
                abs(trace["samples"]["22564"][0][0]-trace["samples"]["22620"][0][0])<4,
                "nonphysical speed on contact")
        require(set(row["unpaid"])==set(UNPAID) and set(row["paid"])=={"yield","dump"},"missing case")
        for action,u in row["unpaid"].items():
            require(u["balance"]==u["opening"]+row["receipt"] and u["reply"]==UNPAID[action][1],
                    "unwanted debit")
        lost=row["unpaid"]["lost"]["lost"]
        require(len(lost)==2 and [(station,t) for _,station,t in lost]==[(5,43000),(129,48000)]
                and 39000<lost[0][0]<43000<lost[1][0]<48000,"price survived contact loss")
        for action,r in row["paid"].items():
            t=r["target"]
            require(r["receipt"]==row["receipt"] and r["tick"]==row["tick"] and
                    r["spent"]==price(row["rate"],action) and
                    row["opening"]+r["receipt"]-r["spent"]==r["reload"]==r["balance"],"bad statement")
            require(t["slot"]==25 and r["first"]==3,"wrong participant")
            if action=="dump":
                require((r["field"],r["place"])==(5,5) and t["retired"]==39012 and not t["finish"]
                        and t["discarded_kg"]>0 and t["transaction_micro"]<0,"missing withdrawal")
            else:
                require((r["field"],r["place"])==(6,4) and t["conceded"]==39012 and not t["retired"]
                        and t["finish"]>row["tick"] and t["transaction_micro"]>0,"missing finish")


def merge(reports):
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    first=reports[0]
    for r in reports:
        require(r["inputs"]==first["inputs"] and r["results"]==first["results"],"negotiation mismatch")
    return dict(inputs=first["inputs"],results=first["results"],
                programs={r["platform"]:r["program"] for r in reports})


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    modes=parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--program",type=Path)
    modes.add_argument("--merge",nargs=3,type=Path)
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--strict",action="store_true",help="also check full-run reference outcomes")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.program:
        require(args.tables,"missing tables")
        report=run(args.program.resolve(),args.tables,args.stage)
    else:
        report=merge([ref.load(f) for f in args.merge])
    if args.strict:
        validate(report["results"])
    args.out.write_bytes((json.dumps(report,indent=1,allow_nan=False)+"\n").encode())
    for ed,row in report["results"].items():
        print(ed,"speed",row["contact"]["peak"],"unpaid",len(row["unpaid"]))
        for key,r in row["paid"].items():
            print(ed,key,"field",r["field"],"place",r["place"],"spent",r["spent"],"balance",r["balance"])


if __name__=="__main__":
    main()
