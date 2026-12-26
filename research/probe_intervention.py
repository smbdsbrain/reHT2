"""Short inspections, CB agreements and threats with goods read from the external catalogue."""
from compare_orders import TARGETS,digest,ref,require
from probe_incidents import image
from compare_rescue import report_control
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import re
import struct
import subprocess

RUN="intervention-20261225"
ATOMIC=135
CASES=("LAW-11","LAW-12","LAW-13","LAW-14","CB-08","CB-09","CB-10","CB-11","CB-12",
       "MAFIA-01","MAFIA-02","MAFIA-04","MAFIA-05","MAFIA-06","MAFIA-07","HUD-31")
MODES={"sim":CASES}


def verdict(case):
    return "internal"


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"intervention")


KEYS=["FINE_IM","FINE_SPEEDING","FINE_BRIBERY","FINE_STOLEN","ATTACKED_BY_MAFIA","PLAYER_ROBBED_BY_MAFIA"]
FACTORS=[7,13,15,12,11,13,15,7,15]
IDS=[30,31,32,33,34,63,64,65,66]
UNITS=10**6


def rules(game,ed):
    sha,_,match,ptr,real,_=image(game,ed)
    text,inspection={"steam":(0,0),"gog":(224,-48)}[ed]
    match(0x30849+text,"dd44d050dc0d")
    def constant(offset,opcode):
        at=offset+(inspection if offset>=0x42000 else text)
        match(at,opcode)
        return real(at+2)
    prices=[constant(p,"dd05") for p in (0x3176c,0x31841,0x3199a)]
    match(0x31796+text,"d9f1dc25")
    fees=[constant(p,op) for p,op in [(0x327f8,"dd05"),(0x32803,"dc05"),(0x3280e,"dc05")]]
    mafia=[constant(p,"dc0d") for p in (0x31ac0,0x31c01)]
    table=struct.unpack_from("<4d",game.read_bytes(),ptr(0x327fa+text))
    require(list(table)==fees+[mafia[0]],"mismatched dialogue table")
    return sha,dict(goods=real(0x3084f+text),car=constant(0x30f93,"dc0d"),
                    fees=fees,pricing=prices,discount=constant(0x3177a,"dc25"),
                    rounding=constant(0x31798,"dc25"),mafia=mafia,
                    tests=[constant(p,"dc1d") for p in (0x429d1,0x429f9,0x42a2c,0x42a69,0x42bae)])


def live(program,root,goods,ev,pact):
    with TemporaryDirectory() as temp:
        report=Path(temp)/"report.html"
        args=[program,"--data",root,"--goods",goods,"--vehicles",ev,"--offer","AUTO_MECCANO","21",
              "--solo","--pilot","--traffic","--signals","--patrols","--gang","--wanted-car","64",
              "--event","cancel@3","--hud","--fuel-ppm","1000000","--trajectory","--report",report]
        commands=["toggle","call","truce","confirm","confirm"] if pact else []
        for key in commands:
            args.extend(["--cb",key+"@2"])
        p=subprocess.run(args,capture_output=True,timeout=15)
        require(p.returncode==3 and not p.stderr,("short interaction",p.stderr[:250]))
        trip=json.loads(p.stdout)
        template=report_control(report.read_text("utf8"),trip)
    middle,=[f for f in trip["hud_track"] if f["tick"]==2]
    road=trip["race"]["traffic"]["street"]
    expected=[[0,"offered"],[1,"accepted"],[1,"loaded"]]+([[2,"radio_paid"]] if pact else [])+[[3,"forfeited"]]
    require(trip["events"]==expected and "street" not in trip["hud"],"event order or expired HUD")
    paid=0
    if pact:
        log=trip["cb"]
        require([entry["command"] for entry in log]==commands and
                [entry["result"] for entry in log]==["ok"]*4+["unavailable"],"radio confirmation")
        station=log[0]["stations"][0]
        require(station[0]=="mafia" and station[2]<=100000 and
                all(x["selected"]==station[1] and x["stations"][0][3]==station[3] for x in log),
                "contact identity")
        paid=log[2]["offer"]["price_micro"]
        require(all(x["spent_micro"]==paid and x["balance_micro"]==middle["cash_micro"] for x in log[3:]),
                "repeated payment")
    require(middle["cash_micro"]==trip["opening_micro"]-paid and
            trip["balance_micro"]==trip["hud"]["cash_micro"]==middle["cash_micro"]+trip["transaction_micro"],
            "receipt and HUD disagree")
    return dict(template=template,road=road,panel=middle["street"],cash=[trip["opening_micro"],
                middle["order"]["estimate_micro"],paid,middle["cash_micro"],trip["transaction_micro"],trip["balance_micro"]])


def scenes(program,tables,root,ed,source=None,accept=True):
    ev,vd,goods,ms=[tables/name for name in ("evehicles.txt","vd.txt","merchandise.txt","Ms.txt")]
    game,constants=rules((source or root)/"king.exe",ed)
    text=ms.read_bytes()
    require(all(key.encode() in text for key in KEYS),"fine labels")
    factors=[int(round(float(x)*10)) for x in re.findall(rb"\billegal\b[^)]*\)\s*([0-9.]+)",goods.read_bytes())]
    p=subprocess.run([fleet_program(program),"--fleet",root,goods,ev],capture_output=True,timeout=15)
    require(not p.returncode and not p.stderr,(ed,p.stderr[:250]))
    values=list(map(int,p.stdout.split()))
    result=dict(game=game,tech=digest(root/"vehicle.tech"),ev=digest(ev),vd=digest(vd),messages=digest(ms),
                constants=constants,factors=factors,goods=values[:18],stop=values[18:],
                demand=live(program,root,goods,ev,False),agreement=live(program,root,goods,ev,True))
    check_trace(result)
    return result


def check_trace(result):
    c=result["constants"]
    require(c==dict(goods=15000,car=.8,fees=[200,500,300],pricing=[200,500,500],discount=.5,
                    rounding=.302,mafia=[.7,.7],tests=[10000,500000,200000,200000,500000]),"original terms")
    require(result["factors"]==FACTORS and result["goods"][::2]==IDS and
            result["goods"][1::2]==[int(f*c["goods"]*100000) for f in FACTORS],"illicit payload")
    price,debit,income,paid,left,escaped,until=result["stop"]
    # All three real-data examples lie in the hundreds band. Use integer
    # arithmetic independent of the runtime's floating-point estimator.
    def fee(amount):
        return ((amount*7//(10*UNITS)+99)//100)*100*UNITS
    require(price==22000 and debit==price*800000 and income==1940173725 and
            paid==fee(income) and left==2000000*UNITS-debit-paid and [escaped,until]==[1,7202],
            "wanted vehicle and CB ledger")
    template=result["demand"]["template"]
    require(re.fullmatch("[0-9a-f]{64}",template),"template fingerprint")
    for pact,key in enumerate(("demand","agreement")):
        entry=result[key]
        start,quote,cost,after,loss,end=entry["cash"]
        require([start,quote,cost,after,loss,end]==[40000*UNITS,9885811344,pact*fee(quote),start-cost,
                                                   -4469993705,start-cost+loss],"short-trip accounting")
        demand=0 if pact else fee(-loss)
        empty=dict(illicit=0,stolen=0,speed=0,bribery=0)
        require(entry["road"]==dict(checks=0,wanted=price,accepted=pact,refused=0,cheated=0,escort_until=0,
                truce_until=pact*7202,held=0,held_until=0,demands=1,threat=1+2*pact,demand_micro=demand,
                escapes=pact,robberies=0,taken_micro=0,confiscated=0,pending_micro=empty,receipt_micro=empty),
                "wrong threat transition")
        require(entry["template"]==template and entry["panel"]==dict(demand_micro=demand,pursued=0,
                escort_until=0,truce_until=pact*7202,held=0,held_until=0),"wrong radio HUD")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"invoice.boundary","invoice.bits","price.truce","service.lie","service.revision",
             "manifest.partial","threat.cash","threat.surrender","threat.escape","threat.repeat",
             "trip.wanted","trip.mixed","trip.delay","trip.poor","trip.pact","trip.refuse","trip.exact",
             "trip.cheat","trip.guard","trip.robbed","trip.hud_end","pursuit.ignore","pursuit.return"}<=set(data["cases"]),"missing intervention cases")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    require(len(set(hashes))==6 and all(re.fullmatch("[0-9a-f]{64}",v) for v in hashes),"binaries")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    require(data["intervention"]==prior["firm"],"merchandise catalogue changed")
    for ed,result in data["results"].items():
        s=result["intervention"]
        baseline=prior["results"][ed]["firm"]
        require(all(s[k]==baseline[k] for k in ("ev","tech","vd","game")),"wrong edition")
        require(s["messages"]==ref.load(ref.EVIDENCE/"travel-reht2.json")["messages"],"wrong messages")
        check_trace(s)
    a,b=[data["results"][ed]["intervention"] for ed in ("steam","gog")]
    require(all(a[k]==b[k] for k in ("constants","factors","goods","stop","demand","agreement")),"edition drift")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/intervention-reht2.md"
                        and r["original"]=="evidence/intervention-original.md" for r in rows),"stale intervention cells")
