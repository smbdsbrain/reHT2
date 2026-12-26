"""Independent career checkpoints. One earned licence per starting RHTC, no live game control."""
import json
import re
import subprocess as sp
from pathlib import Path
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from probe_depots import TARGETS, archived, fingerprint, ref, require, supply

RUN="relay-20261226"
ATOMIC=245
NAMES="075b5feb3ffc2816fd9e9d80e9ae62dd75db21d2b2f89b71674e99c20f12f35e"
CASES=("HIRE-51","HIRE-52","HIRE-53","HIRE-54","HIRE-55","HIRE-56","FIRM-28","FIRM-29",
       "HITCH-15","HITCH-16","HITCH-17","OIL-10","OIL-11","ORDER-51","ORDER-52","HUD-44",
       "SAVE-56","SAVE-57","SAVE-58","SAVE-59","RING-18","RING-19","FLOW-05","FLOW-51","FLOW-52")
MODES={"sim":CASES}


def verdict(case):
    return "internal"


def fleet_program(program):
    return probe_program(program,"relay")


def tools(program):
    return {"trip":program.with_name("reht2_trip"+program.suffix)}


def call(args,code=0):
    p=sp.run(list(map(str,args)),capture_output=True,timeout=100)
    require(p.returncode==code and not p.stderr,(args[1],args[-6:],p.returncode,p.stderr[:192]))
    return json.loads(p.stdout)


def staff(data):
    worker,=[r for r in data["career"]["workers"] if r["account"]==2]
    return worker


def scenes(program,tables,root,ed,source=None,accept=False):
    with TemporaryDirectory(prefix="reht2-relay-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
        base=folder/"company.rhtc"
        cut,whole,tail=[folder/(k+".rhtk") for k in ("cut","whole","tail")]
        crew=folder/"crew.rhtc"
        active=folder/"active.rhtc"
        p=sp.run([fleet_program(program),"--prepare",root,tables/"merchandise.txt",tables/"evehicles.txt",base,"38"],
                 capture_output=True,timeout=30)
        require(not p.returncode and not p.stderr,(ed,"qualification",p.stderr[:220]))
        start,*pairs=[list(map(int,s.split())) for s in p.stdout.splitlines()]
        require(base.read_bytes()[4:8]==(15).to_bytes(4,"little") and len(pairs)==9,"starting company")

        def trip(*extra,owner=base,slot=21,ticks=22,stand=None,code=0):
            cmd=[tools(program)["trip"],"--data",root,"--tables",tables,"--supply",stock,"--lite",
                 "--mute","--quality","2","--world","--career","0104","--seed","38","--headless",
                 "--free","--vehicle",slot,"--ticks",ticks]
            if stand:
                cmd+=["--stand",stand]
            if owner:
                cmd+=["--company-load",owner]
            d=call([*cmd,*extra],code)
            c=d["company"]
            a=d["career"]
            require(c["clock"]==d["roadside"]["clock"]==a["board"]==a["initial"]+d["ticks"] and
                    d["slot"]==c["slot"] and not d["impacts"],(ed,stand,"clock or contact"))
            return d

        hire="--business 1 hire".split()
        take="--business 3 exchange 2".split()
        back="--business 9 exchange 2 --business 15 exchange 2".split()
        results=dict(qualification=start,transfers=[])
        for node,truck,slot,rear,body in sorted(pairs):
            if not accept and node not in (234,334):
                continue
            extra=["--run-save",whole,"--company-save",active] if node==234 else []
            d=trip(*hire,*take,*back,*extra,stand=node)
            a=d["career"]
            changes=[r for r in a["log"] if r["action"]=="exchange"]
            player=d["company"]
            w=staff(d)
            require(player["variant"]==truck and w["variant"]==64 and a["employees"]==1 and
                    not player["licences"] and not player["receipts"] and len(changes)==3,"ownership")
            first,middle,last=changes
            require(first["result"]=="switched" and (first["slot"],first["tick"])==(slot,2) and
                    first["ticket"]==last["ticket"]==a["ticket"] and first["rate"]==last["rate"] and
                    first["due"]==last["due"]==a["due"] and not any(r["delta"] for r in changes),
                    (ed,node,"handed bill"))
            if node==422:
                require(w["pickup"]==203 and w["pickup_mm"]>0 and
                        middle["result"]==last["result"]=="inactive_or_busy","yard transfer")
            else:
                require(middle["result"]==last["result"]=="switched" and middle["slot"]==21 and
                        middle["ticket"]==0 and last["tick"]==14 and last["mm"]>=first["mm"],"return")
            t=d["roadside"]["rig"]
            part,=[v for v in d["population"]["visible"] if v["key"]==0x90000001]
            require(t["serial"]==0 and t["slot"]==body and t["attached"]==t["indicator"]==1 and
                    part["variant"]==rear and part["level"]==0 and part["faces"]>0 and
                    d["crew_page"][0].endswith(f"YOU {truck} + T {rear}"),"physical and visible semi")
            worker,=[v for v in d["population"]["drivers"] if v["id"]==w["driver"]]
            require(worker["variant"]==64 and worker["trailer"]==-1,"duplicated trailer")
            job=d["job"]
            require(job["cargo"]==job["kg"] and job["mass_kg"]>job["kg"] and
                    bool(a["ticket"])==(node!=551) and bool(a["empty"])==(node==551),"mass or idle truck")
            if a["ticket"]:
                require((job["product"]=="FUEL")==bool(body==41) and job["ahead"] and
                        job["field"]==1 and not job["rivals"] and job["gross_micro"]==first["rate"],"individual bill")
            results["transfers"].append([node,truck,slot,rear,body,job["product"],job["kg"],int(job["mass_kg"]),
                                         first["ticket"],first["due"],first["rate"],w["pickup"]])
        if accept:
            # A split after the first handover. The second and third changes
            # are new commands, the first one must come from the journal.
            short=trip(*hire,*take,"--run-save",cut,stand=234,ticks=6)
            replay=trip(*back,"--run-load",cut,"--run-save",tail,owner=None,stand=234,ticks=16)
            require(whole.read_bytes()==tail.read_bytes() and replay["resumed"]==short["ticks"]==6,
                    "RHTK replay mismatch")
            require(active.read_bytes()[4:8]==(16).to_bytes(4,"little"),"missing v16")
            opened=trip(owner=active,slot=32,ticks=3)
            log,=opened["career"]["log"]
            require(log["action"]=="resume" and log["ticket"]==replay["career"]["ticket"] and
                    log["due"]==replay["career"]["due"] and log["speed"]==round(replay["speed"]*1000)
                    and opened["company"]["cash"]==replay["company"]["cash"],"active driver reload")
            results["resume"]=[short["ticks"],replay["ticks"],opened["company"]["clock"],log["ticket"],log["due"]]
            parked=trip(*hire,*take,"--business",6,"hitch","--business",7,"exchange",2,"--business",8,"hitch",
                        stand=234,ticks=11)
            actions=parked["career"]["log"][-3:]
            require([r["result"] for r in actions]==["released","couple_first","coupled"] and
                    len({(r["ticket"],r["due"],r["cash"]) for r in actions})==1 and
                    parked["job"]["cargo"]==10200,"detached cargo")
            dropped=trip(*hire,*take,"--business",6,"drop","--company-save",crew,stand=234,ticks=8,code=3)
            bill,=dropped["company"]["receipts"]
            require(bill["result"]=="forfeited" and bill["balance"]==bill["opening"]+bill["freight"] and
                    bill["freight"]<0,"forfeit")
            after=trip("--business",1,"hitch","--business",2,"hitch",owner=crew,ticks=4,slot=32)
            require(after["company"]["cash"]==bill["balance"] and after["career"]["empty"] and
                    after["roadside"]["rig"]["attached"] and not after["job"]["cargo"],"idle rig")
            results["release"]=[actions[1]["result"],bill["freight"],bill["balance"],after["company"]["clock"]]
            results["career"]=career(program,tables,root,base,stock,trip,folder,start)
        check(ed,results,accept)
        return results


def career(program,tables,root,base,stock,trip,folder,start):
    # This is the only full race in this package. The 10 km leg uses
    # Haul::advance on a distant truck, with no rendering or player input.
    paid,hired,work,control,release,world=[folder/f"{name}.rhtc" for name in
                                         ("paid","hired","work","control","release","world")]
    race=call([program,"--ring",1,"--data",root,"--tables",tables,"--invite",700,1200,17,"--rivals",4,
               "--grid",4,"--supply",stock,"--company-load",base,"--company-save",paid,"--pilot"])
    c=race["company"]
    require(race["admission"]["signals"]==1 and race["cars"][0]["laps"]==3 and race["cars"][0]["place"]==1 and
            c==[start[0]+17+race["tick"],start[1]+5000000000,1,2] and race["grants"]==1,"ring accounting")
    accept=trip("--business",1,"hire","--company-save",hired,stand=234,owner=paid,ticks=5)
    signing=staff(accept)
    require(accept["career"]["initial"]==c[0] and signing["variant"]==110 and
            not accept["company"]["licences"] and signing["ticket"],"new hire")
    require(any(d["cash"]!=40000000000 for d in accept["population"]["drivers"]),
            "world stood still on the circuit")

    def garage(source,dest,*args):
        return call([program,"--garage",tables/"vd.txt","--data",root,"--goods",tables/"merchandise.txt",
                     "--vehicles",tables/"evehicles.txt","--company-load",source,"--company-save",dest,*args])
    waiting=garage(hired,work,"--wait-ticks",86400,"--supply",stock)
    take=garage(work,control,"--exchange",2,"--drive",7,"D",1000,0,"L")
    done=garage(control,release,"--dismiss",2)
    a,b,d=[q["firm"] for q in (waiting,take,done)]
    job,=[item for item in a["haulers"] if item["driver"]==signing["driver"]]
    fee=a["staff"][0]["advance_micro"]
    require(a["map"][1]["trailer"]==147 and job["ticket"]==signing["ticket"] and
            (job["travel"]+540)//1080==10000000+signing["distance"] and
            a["staff"][0]["cash_micro"]==signing["employee_cash"]+fee,"advance at 10 km")
    require(b["map"][0]["trailer"]==147 and b["map"][1]["variant"]==64 and take["joint_urad"] and
            b["cab"]["ticket"]==job["ticket"] and b["cab"]["travel"]>job["travel"] and
            b["leaders"][0]==a["leaders"][0] and not take["transaction_micro"],"crew switch or joint")
    require(done["status"]=="dismissed" and not d["logo"] and not done["employees"] and
            d["cab"]==b["cab"] and d["leaders"][0][2]==1 and done["balance_micro"]==
            take["balance_micro"]+min(b["staff"][0]["asset_micro"],b["staff"][0]["cash_micro"]),
            "refund or abandoned load")
    result=trip("--company-save",world,owner=release,slot=32,ticks=9)
    record,=result["career"]["log"]
    driver=d["map"][0]
    require(record["action"]=="resume" and record["ticket"]==job["ticket"] and record["due"]==job["due"] and
            record["mm"]==d["cab"]["odometer_mm"] and record["speed"]==driver["speed_mm_s"] and
            [record["x"],record["y"]]==driver["xyz_mm"][:2] and result["career"]["loads"]==1 and not record["delta"] and
            result["company"]["cash"]==done["balance_micro"] and not result["company"]["receipts"],"rejoin")
    again=trip(owner=world,slot=32,ticks=3)
    require(again["career"]["initial"]==result["company"]["clock"] and
            again["career"]["ticket"]==record["ticket"] and again["career"]["due"]==record["due"] and
            again["career"]["log"][0]["mm"]>record["mm"],"second active reload")
    return dict(ring=[race["tick"],*c],hire=[signing["driver"],signing["employee_cash"],signing["ticket"]],
                renewal=[job["travel"],fee,waiting["balance_micro"]],swap=[take["joint_urad"],job["due"]],
                release=[done["balance_micro"]-take["balance_micro"],done["balance_micro"]],
                share=[a["leaders"][0][-1],d["leaders"][0][-1]],reload=[record["mm"],again["company"]["clock"]])


def check(ed,d,accept):
    keys={"qualification","transfers"}
    if accept:
        keys.update(("career","resume","release"))
    require(ed in ("steam","gog") and isinstance(d,dict) and set(d)==keys,"relay sections")
    require(d["qualification"]==[2651,2001422673725],"wrong opening")
    cases=[
        [114,134,33,152,39,"VIDEOCAMERA",8914,20514,69,202352,9041568581,-1],
        [150,128,30,149,41,"FUEL",15300,26900,89,158311,5318007101,-1],
        [234,110,32,147,41,"FUEL",10200,17300,89,158311,5289686068,-1],
        [334,120,28,151,39,"POTATOCHIPS",9724,15824,15,68455,2434433008,-1],
        [422,124,31,155,39,"TOOTHPASTE",4862,11962,23,118388,4367514124,203],
        [551,138,34,149,41,"",0,9535,0,0,0,-1],
        [607,98,26,148,41,"FUEL",16150,26415,89,158311,5322236245,-1],
        [657,114,36,152,39,"WINDOW_PANE",11050,19530,79,315231,10771943528,-1],
        [662,112,36,156,39,"WINDOW_PANE",11050,19530,79,315231,10771943528,-1],
    ]
    require(d["transfers"]==(cases if accept else cases[2:4]),"truck, load or handover changed")
    if accept:
        require(d["resume"]==[6,22,2676,89,158311],"career clocks")
        require(d["release"]==["couple_first",-903327183,1979808002912,2661],"release or forfeit")
        require(d["career"]==dict(ring=[106104,108772,2006422673725,1,2],hire=[37,20711343597,11366495],
                renewal=[10800500000,228066023,1985480386778],swap=[595,371189],
                release=[20939409620,2006419796398],share=[34804399,20882640],reload=[10001275,195196]),
                "end-to-end route through the circuit and the garage")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong relay cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"relay binaries")
    require(data["relay"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        require(set(result)=={"relay"},"unexpected scene")
        check(ed,result["relay"],True)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/relay-reht2.md"
                        and r["original"]=="evidence/relay-original.md" for r in rows),"stale relay cells")
