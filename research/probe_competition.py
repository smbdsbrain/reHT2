"""Competitive trading, recruitment and a continuous company campaign."""
from collections import Counter
import json
from pathlib import Path
import re
import subprocess as sp
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from probe_depots import TARGETS, archived, digest, fingerprint, ref, require, supply
from probe_population import reference
from probe_tail import tools

RUN="competition-20261226"
ATOMIC=205
NAMES="0d868158684a62ef327b709d2256715718140bc8a1570954e597a253646aa163"
CASES=("DEAL-19","HIRE-16","FLOW-08")
MODES={"sim":CASES}
SCENES={
    "steam":"22f8de8910af909e4b4c0eab30820671b34e32f8b778877a84f92a70b15c48f0",
    "gog":"0f83a88a4bd5fc964444a1089e21ba03a37d1666700af54d317b1f3daf51df90",
}
MILLION=1000000


def fleet_program(program):
    return probe_program(program,"competition")


def observations(ed,root):
    # Re-read the same two F8 chains and distinguish a dealer's offer
    # changing from a new vehicle actually appearing on a carrier account.
    roster,ids,_=reference(ed,root)
    market=ref.EVIDENCE/"market-original.json"
    runs=ref.load(market)["runs"][ed]
    changes={}
    for tag,(count,_) in roster["frames"].items():
        samples=runs[tag]["samples"]
        require(count==len(samples),"different F8 windows")
        changes[tag]=[count,samples[-1]["changed"],max(r["changed"] for r in samples)]
    return dict(drivers=roster["drivers"],people=len(ids),chains=roster["frames"],
                stalls=changes,market=digest(market))


def history(rows):
    require(rows and rows[0][0]=="s" and rows[0][5:9]==[0,40000*MILLION,0,0],"opening account")
    counts=Counter(r[0] for r in rows)
    require(set(counts)<={"s","b","h","r","w"} and counts["s"]==1 and counts["b"] and
            counts["r"] and counts["h"] and len(rows)<=321,"missing strategic phase")
    town=1
    for i,r in enumerate(rows):
        kind,a,b,price,detail,tick,cash,permits,workers,grams,total,winner,jobs,streak,slot,field,radio=r
        require(cash>0 and tick>=0 and 0<grams<=total and 0<=field<=50 and radio>=0 and
                bool(winner)==(grams*100>=51*total)==(i==len(rows)-1),"championship threshold")
        if not i:
            continue
        prev=rows[i-1]
        require(tick>=prev[5] and jobs>=prev[12] and workers==prev[8]+int(kind=="h"),"career chronology")
        if kind in ("h","b"):
            require(tick==prev[5] and cash==prev[6]-price and jobs==prev[12] and a>0 and
                    permits==prev[7]-int(kind=="h") and not field and not radio,"invalid transaction")
        if kind=="h":
            require(prev[7]>0 and price>0 and grams>prev[9] and total==prev[10] and
                    detail==workers+1 and slot==prev[14],"unfunded hire")
        if kind=="b":
            require(slot==detail and total-prev[10]==grams-prev[9],"wrong trade-in")
        if kind=="r":
            require(a//100==town and 1<=a%100<=4 and b!=town and 0<=b<=10 and
                    tick>prev[5] and 1<=detail<=field+1 and price>0 and (not radio or field) and
                    total==prev[10] and grams==prev[9] and slot==prev[14],"broken delivery chain")
            town=b
    last=rows[-1]
    require(last[0]=="h" and last[11]==1 and last[12]>0 and not last[7] and last[8]==counts["h"],
            "missing winning contract")
    trips=[r for r in rows if r[0]=="r"]
    return dict(trips=len(trips),first=sum(r[4]==1 for r in trips),licensed_wins=sum(r[13]>0 for r in trips),
                upgrades=counts["b"],waits=counts["w"],staff=counts["h"],background=last[12],
                starts=sum(r[15] for r in trips),radio=sum(r[16] for r in trips),
                radio_trips=sum(r[16]>0 for r in trips),nodes=len({r[1] for r in trips}),
                payout=sum(r[3] for r in trips),cost=sum(r[3] for r in rows if r[0]=="h"),
                last=last,previous=rows[-2])


def actions(d):
    return [[x["action"],x["result"],x["delta"]] for x in d["career"]["log"] if x["action"]!="drive"]


def scenes(program,tables,root,ed,source=None,accept=False):
    ev=tables/"evehicles.txt"
    goods=tables/"merchandise.txt"
    baseline=observations(ed,source or root)
    with TemporaryDirectory(prefix="reht2-competition-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(supply(list(archived(ed)),goods)[0])
        base=[tools(program)["trip"],"--data",root,"--tables",tables,"--supply",stock,"--lite",
              "--mute","--quality","2","--world","--career","0104","--seed",38,"--headless",
              "--visual-report","--free"]

        def run(*opts,ticks=7,slot=21):
            p=sp.run(list(map(str,(*base,"--vehicle",slot,"--ticks",ticks,*opts))),capture_output=True,timeout=90)
            require(not p.returncode and not p.stderr,(ed,opts,p.returncode,p.stderr[:220]))
            d=json.loads(p.stdout)
            a=d["competition"]
            require(d["career"]["board"]==d["company"]["clock"]==d["roadside"]["clock"],"career clocks")
            require(a["total_g"]==sum(t[2] for t in a["teams"]) and sum(t[1] for t in a["teams"])==51,
                    "double-booked fleet")
            require(len(d["population"]["drivers"])==50,"missing carriers")
            return d

        launch=["--population","--variant",64]
        start=[*launch,"--stand",335]
        tape=folder/"bid.rhtk"
        order=["--business",1,"buyers","--business",1,"buy"]
        sale=run(*start,*order,"--run-save",tape)
        player=run(*start,"--business",1,"buy","--business",1,"buyers")
        bid=sale["competition"]["purchase"]
        actor=sale["population"]["drivers"][bid["driver"]-2]
        require(all(d["career"]["stand"]==-1 and len(d["career"]["market"])==54 and
                    all(p[0]!=335 for p in d["career"]["market"]) for d in (sale,player)),"stand still present")
        require(actor["id"]==bid["driver"] and actor["variant"]==bid["after"] and
                player["population"]["drivers"][bid["driver"]-2]["variant"]==bid["before"],"wrong customer")
        require(sale["company"]["variant"]==64 and player["company"]["variant"]==bid["after"] and
                not player["competition"]["sales"] and sale["competition"]["sales"]==1,"double sale")
        data=dict(observed=baseline,stock=digest(stock),ev=digest(ev),tech=digest(root/"vehicle.tech"),
                  labels=digest(tables/"vd.txt"),bid=bid,ai=actions(sale),human=actions(player),
                  totals=[x["competition"]["total_g"] for x in (player,sale)],actor=actor)
        if accept:
            resumed=run("--stand",335,"--run-load",tape,"--run-save",folder/"resumed.rhtk",ticks=8)
            whole=run(*start,*order,"--run-save",folder/"whole.rhtk",ticks=15)
            require(resumed["resumed"]==7 and resumed["ticks"]==whole["ticks"]==15 and
                    all(resumed[k]==whole[k] for k in ("company","competition","population")) and
                    resumed["career"]["market"]==whole["career"]["market"] and
                    (folder/"resumed.rhtk").read_bytes()==(folder/"whole.rhtk").read_bytes(),"journal drift")
            auto=run(*launch,"--buyers",ticks=3601)
            require(auto["competition"]["buyers"]==auto["competition"]["sales"]==1,"missing purchase clock")
            data.update(automatic=auto["competition"]["purchase"],resume=resumed["resumed"])
            result=sp.run([fleet_program(program),"--season",root,goods,ev,stock,folder],
                          capture_output=True,timeout=300)
            require(not result.returncode and not result.stderr,(ed,"career",result.stderr[-300:],result.stdout[-300:]))
            rows=[[parts[0],*map(int,parts[1:])] for parts in (line.split() for line in result.stdout.decode().splitlines())]
            data.update(season=history(rows),rows=rows)
            last=rows[-1]
            slot=last[14]
            before=["--company-load",folder/"before.rhtc","--stand",last[1]]
            plan=run(*before,slot=slot,ticks=1)
            signing=run(*before,"--business",1,"hire",slot=slot,ticks=1)
            after=run("--company-load",folder/"after.rhtc",slot=slot,ticks=1)
            require(all(signing[k]==after[k] for k in ("competition","company","crew_page")) and
                    signing["career"]["employees"]==after["career"]["employees"]==last[8],"different winner after load")
            require("candidate" not in after and "candidate" not in signing and
                    any("51% AT" in row for row in plan["crew_page"]),"F4 contract preview")
            data.update(plan=plan["candidate"],hire=actions(signing),balance=[plan["company"]["cash"],
                        after["company"]["cash"]],clock=after["company"]["clock"],
                        winner=after["competition"]["winner"],won=after["competition"]["victory_tick"],
                        lead=after["competition"]["teams"][0])
        check(data,accept)
        return data


def check(data,accept=True):
    ref0=data["observed"]
    require(ref0["people"]==50 and all(z[0]==ref0["chains"][k][0] for k,z in ref0["stalls"].items()),
            "missing stand changes")
    bid=data["bid"]
    require(data["ai"]==[["buyers","sold",0],["buy","unavailable",0]] and
            data["human"]==[["buy","bought",0],["buyers","no_buyer",0]] and
            bid["node"]==335 and not bid["at"] and bid["bids"]>1 and
            data["actor"]["id"]==bid["driver"] and data["actor"]["variant"]==bid["after"] and
            data["totals"][1]>data["totals"][0] and 0<=40000*MILLION-bid["paid"]-data["actor"]["cash"]<MILLION,
            ("double purchase or credit",data["ai"],data["human"],bid))
    if not accept:
        return
    require(data["automatic"]["at"]==3600 and data["resume"]==7,"wrong sale clock")
    season=history(data["rows"])
    require(season==data["season"] and season["radio"]>0 and season["first"]>=season["licensed_wins"]>0,
            "changed career")
    end,prior=season["last"],season["previous"]
    require(data["winner"]==end[11]==1 and data["won"]==end[5]==data["clock"]-1 and
            data["lead"]==[1,end[8]+1,end[9]] and data["balance"][0]-data["balance"][1]==end[3] and
            data["hire"]==[["hire","hired",-end[3]]],"incorrect receipt")
    plan=data["plan"]
    require(plan["wins"] and plan["result_g"]==end[9] and plan["cost"]==end[3] and
            plan["node"]==end[1] and plan["variant"]==end[2] and plan["advance"]>0 and plan["until"]>=end[5] and
            prior[9]*100<51*prior[10],"invalid prediction")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "incomplete business suite")
    bins=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        bins.extend(group.values())
    require(len(set(bins))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in bins),"trip hashes")
    require(data["competition"]==ref.load(ref.EVIDENCE/"onboard-reht2.json")["onboard"],"goods changed")
    for ed,result in data["results"].items():
        require(set(result)=={"competition"},"wrong series")
        batch=result["competition"]
        require(fingerprint(batch)==SCENES[ed],"altered campaign decisions")
        check(batch)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,"sim",platform) for case in CASES for ed in ("steam","gog") for platform in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/competition-reht2.md" and
                        r["original"]=="evidence/competition-original.md" for r in rows),"stale business scenarios")
