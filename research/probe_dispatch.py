"""A player, the warehouse board and company share the same world clock."""
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from compare_orders import TARGETS, digest, ref, require
from probe_depots import archived, expected, supply
from probe_journey import order_reference
from probe_shift import tools

RUN="road-fleet-20261225"
ATOMIC=175
CASES=("FLOW-09","FLOW-21","FLOW-22","FLOW-23","FLOW-24","ORDER-40","ORDER-41",
       "DEAL-25","DEAL-26","DEAL-27","HIRE-37","HIRE-38","HIRE-39","FIRM-21",
       "CLOCK-07","SAVE-34","SAVE-35","HUD-34","HUD-35")
MODES={"sim":CASES}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"dispatch")


def verdict(case):
    return "internal"


def scenes(program,tables,root,ed,source=None,accept=True):
    original=source or root
    result=dict(game=digest(original/"king.exe"),tech=digest(original/"vehicle.tech"))
    order_reference(ed,result)
    binary=tools(program)["trip"]
    goods=tables/"merchandise.txt"
    blob,pools=supply(list(archived(ed)),goods)
    with TemporaryDirectory(prefix="reht2-dispatch-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(blob)
        result["supply"]=digest(stock)

        def run(*options,slot=21,code=0):
            cmd=[binary,"--headless","--lite","--world","--vehicle",str(slot),"--quality","2",
                 "--data",root,"--career","0104","--seed","274","--goods",goods,
                 "--fleet",tables/"evehicles.txt","--supply",stock,"--dealers",tables/"vd.txt",*map(str,options)]
            p=subprocess.run(cmd,capture_output=True,timeout=110)
            require(p.returncode==code and not p.stderr,(ed,options,p.returncode,p.stderr[:220]))
            d=json.loads(p.stdout)
            a,c,j=d["career"],d["company"],d["job"]
            require(a["board"]==c["clock"]==d["ticks"]+a["initial"] and d["slot"]==c["slot"] and
                    d["world"]["peak_rooms"]<=24 and d["frames"] and a["empty"]+j["panel"]==1 and
                    j["tick"]==j["race_tick"] and a["employees"]==sum(bool(x["account"]) for x in a["workers"]),
                    "clock, active truck or workforce drift")
            require(a["loads"]==int(j["phase"]=="driving") and
                    (not a["empty"] or (not j["cargo"] and not j["kg"] and j["phase"]=="empty")),
                    "ghost freight")
            return a,c,j

        a,c,j=run("--free","--page",5,"--ticks",500,"--business",1,"ticket",80,"--business",15,"ticket",15,
                  "--business",16,"load","--business",80,"drop","--business",91,"load","--traffic",3,"--rival",21)
        log=a["log"]
        require([e["result"] for e in log]==["ok","stale","ok","loaded","forfeited","ok","ok"] and
                all(x["tick"]==x["road"] for x in log) and all(x["gate"]==104 for x in log) and
                all(log[i]["retained"]==log[i]["live"]==3 for i in (2,5,6)) and
                len(c["receipts"])==1 and a["road_tick"]==500 and j["phase"]=="driving" and j["cargo"]>0,
                "same-bay retry or traffic restart")
        result["retry"]=dict(tickets=[x["ticket"] for x in log],ticks=[x["tick"] for x in log],
                             penalty=c["receipts"][0]["freight"],cash=c["cash"],empty=a["empty_ticks"],
                             local=j["tick"],road=a["road_tick"],kept=log[6]["retained"],places=len(a["market"]))
        check_result(ed,result,False)
        if not accept:
            return result
        debt=folder/"debt.rhtc"
        a,c,_=run("--cash",2000,"--solo","--business",4,"drop","--business",6,"load","--business",9,"drop",
                  "--ticks",969,"--company-save",debt)
        require(not a["bankrupt"] and c["cash"]<0 and not c["licences"] and
                [x["result"] for x in c["receipts"]]==["forfeited","forfeited"],"premature bankruptcy")
        b,k,_=run("--company-load",debt,"--free","--ticks",6,code=3)
        require(b["bankrupt"] and not b["debt_due"] and k["cash"]==c["cash"] and
                b["log"][-1]["result"]=="bankrupt","debt reset by save")
        result["debt"]=dict(losses=[x["freight"] for x in c["receipts"]],cash=c["cash"],
                            due=a["debt_due"],resume=b["initial"],end=k["clock"])
        a,c,_=run("--free","--stand",550,"--page",6,"--business",1,"hire","--ticks",5)
        require(a["log"][-1]["result"]=="no_licence" and len(a["market"])==55 and
                a["stand"]==550 and c["cash"]==40000000000 and not a["employees"],"unlicensed hire")
        reserved=folder/"reserved.rhtc"
        a,c,_=run("--free","--stand",233,"--business",1,"order",71,"--business",2,"order",72,
                  "--page",6,"--company-save",reserved,"--ticks",20)
        require([x["result"] for x in a["log"][-2:]]==["reserved","pending"] and a["models_peak"]>=1 and
                c["slot"]==21 and c["variant"]==63,"double reservation")
        b,k,_=run("--free","--stand",262,"--business",1,"buy","--company-load",reserved,"--ticks",20)
        require(b["log"][-1]["result"]=="bought" and b["collection"]==-1 and b["initial"]==20 and
                all(x[0]!=262 for x in b["market"]),"collection or ownership")
        walk,trade,_=run("--free","--stand",233,"--business",1,"buy","--ticks",20)
        require(walk["log"][-1]["result"]=="bought" and all(x[0]!=233 for x in walk["market"]),"local sale")
        result["sale"]=dict(fee=-a["log"][-2]["delta"],node=a["collection"],deposit=c["cash"],cash=k["cash"],
                            variant=k["variant"],slot=k["slot"],direct=trade["variant"],direct_slot=trade["slot"])
        paid=folder/"paid.rhtc"
        staff=folder/"staff.rhtc"
        a,c,j=run("--rival",21,"--traffic",1,"--pickup","0302","--company-save",paid)
        log=a["log"]
        require([x["action"] for x in log]==["load","close","drive","load","close"] and
                [x["gate"] for x in log]==[104,300,300,302,100] and
                all(log[1][k]==log[2][k] for k in ("road","tick","cash","x","y","mm","speed","yaw")) and
                all(x["tick"]==x["road"] for x in log) and all(x["live"]==x["retained"]==1 for x in log[2:4]),
                "teleport, stopped clock or missing actor")
        require(log[2]["speed"]>0 and abs(log[3]["speed"])<50 and log[2]["mm"]<log[3]["mm"] and
                all(r["result"]=="paid" and r["place"]==1 for r in c["receipts"]),"empty motion or receipt")
        first,second=list(expected(pools,[0,log[3]["tick"]],274))
        require(first["posts"][14][6]==log[0]["ticket"] and second["posts"][26][6]==log[3]["ticket"] and
                second["posts"][26][3]==1 and first["posts"][26][6]!=log[3]["ticket"],"stale second invoice")
        result["pair"]=dict(ticks=[x["tick"] for x in log],tickets=[log[0]["ticket"],log[3]["ticket"]],
                            empty=a["empty_ticks"],metres=round((log[3]["mm"]-log[2]["mm"])/1000,1),
                            cash=c["cash"],income=[x["freight"] for x in c["receipts"]],licences=c["licences"],
                            odometer=round(log[-1]["mm"]/1000),road=a["road_tick"])
        b,k,_=run("--free","--stand",550,"--company-load",paid,"--page",6,"--business",1,"hire",
                  "--business",2,"hire","--business",90,"dismiss",2,"--ticks",110,"--company-save",staff)
        require([x["result"] for x in b["log"][-3:]]==["hired","unknown","inactive_or_busy"] and
                k["licences"]==1 and b["moving_peak"]>=1 and b["employees"]==1 and
                b["initial"]==a["snapshot"] and all(x[0]!=550 for x in b["market"]),"missing driver")
        worker=b["workers"][0]
        require(worker["employee_cash"]==-b["log"][-3]["delta"] and worker["ticket"]>0 and
                worker["distance"]>0 and worker["town"]==8 and worker["target"]==5,"dispatch")
        together,resumed,active=run("--company-load",staff,"--ticks",1800,"--page",7,"--solo")
        co=together["workers"][0]
        require(active["phase"]=="driving" and co["ticket"]==worker["ticket"]!=together["ticket"] and
                co["distance"]>worker["distance"] and together["snapshot"]==b["board"] and
                resumed["cash"]<k["cash"],"parallel orders or snapshot")
        later,company,_=run("--free","--company-load",staff,"--ticks",204000,"--page",7)
        after=later["workers"][0]
        require(after["ticket"]!=worker["ticket"] and after["employee_cash"]>worker["employee_cash"] and
                after["town"]==worker["target"] and after["target"]==8 and after["distance"]>0 and
                after["account"]==co["account"]==worker["account"] and not after["expired"] and
                company["cash"]>k["cash"] and later["initial"]==b["board"],"missing employee receipt or renewal")
        result["staff"]=dict(driver=worker["driver"],account=worker["account"],variant=worker["variant"],
                             price=worker["employee_cash"],debit=b["log"][-3]["delta"],hold=b["snapshot"],
                             simultaneous=round(co["distance"]/1000),paid=after["paid"],
                             cash_cents=round(company["cash"]/10000),end=company["clock"],
                             next_m=round(after["distance"]/1000),ticket=after["ticket"])
    check_result(ed,result)
    return result


def check_result(ed,d,accept=True):
    order_reference(ed,d)
    require(d["supply"]==ref.load(ref.EVIDENCE/"depots-reht2.json")["results"][ed]["depots"]["stock"],"wrong assortment")
    require(d["retry"]==dict(tickets=[0,0,15,15,15,0,15],ticks=[0,0,14,15,80,80,90],
                             penalty=-1327766155,cash=38672233845,empty=24,local=410,road=500,kept=3,places=55),
            "retry summary")
    if not accept:
        return
    require(d["debt"]==dict(losses=[-1327766155,-1327766155],cash=-655532310,due=969,resume=969,end=970),
            "bankruptcy boundary")
    require(d["sale"]==dict(fee=1800000000,node=262,deposit=38200000000,cash=28200000000,
                            variant=71,slot=19,direct=52,direct_slot=5),"trade and collection")
    require(d["pair"]==dict(ticks=[0,41299,41299,42360,88614],tickets=[15,5222427],empty=1061,metres=35.5,
                            cash=45976514137,income=[2653720938,3322793199],licences=2,odometer=8868,road=88614),
            "continuous journey")
    require(d["staff"]==dict(driver=14,account=2,variant=64,price=22226807762,debit=-22226807762,
                             hold=88724,simultaneous=209,paid=1,cash_cents=2887271,end=292724,
                             next_m=8295,ticket=27494443),"driver and company")

def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"gate_stale","gate_wrong_price","gate_wrong_code","debt_restore","empty_past_cash","work_advance",
             "work_licence","work_no_depot","work_wages","work_income","work_snapshot","paid_speed","loss_retry_time",
             "flow_retry_flow","yard_reverse","map_bridge","hud_seller"}<=set(data["cases"]),"dispatch cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"dispatch binaries")
    require(data["dispatch"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        check_result(ed,result["dispatch"])
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/road-fleet-reht2.md"
                        and r["original"]=="evidence/road-fleet-original.md" for r in rows),"stale dispatch cells")
