"""Short world-session checks. All original observations are read from the archive."""
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from compare_orders import TARGETS, digest, ref, require
from probe_journey import order_reference
from probe_stations import poses, stock

RUN="shift-20261225"
ATOMIC=217
CASES=("SHELL-03","SHELL-06","INPUT-09","CLOCK-03","SAVE-06","SAVE-08",
       "FLOW-01","INPUT-11","HUD-33","SAVE-31","SAVE-32","SAVE-33",
       "FLOW-16","FLOW-17","FLOW-18","FLOW-19","FLOW-20")
MODES={"sim":CASES}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"shift")


def tools(program):
    return {"trip":program.with_name("reht2_trip"+program.suffix)}


def verdict(case):
    return "internal"


def controls(ed):
    runs=ref.load(ref.EVIDENCE/"rescue-original.json")["runs"][ed]
    result=[]
    for name in ("wave14route","ai02"):
        row=runs[name]
        previous=row["rows"][row["service_index"]-1]
        result.append([round(previous["fuel"]*1e6),row["cost_micro"]])
    return result


def same(a,b):
    # Compare complete state at the public boundary inside one build.
    # Cache reads, upload counts and frame sampling depend on the split.
    require(all(a[key]==b[key] for key in
                ("ticks","x","y","z","speed","yaw","contacts","impacts","crossings","job","road","company")) and
            all(a["world"][key]==b["world"][key] for key in ("rooms","dents","event","terrain","room")) and
            a.get("weather")==b.get("weather"),"split journey diverged")


def scenes(program,tables,root,ed,source=None,accept=True):
    original=source or root
    result=dict(game=digest(original/"king.exe"),tech=digest(original/"vehicle.tech"),observations=controls(ed))
    reference=order_reference(ed,result)
    binary=tools(program)["trip"]

    def drive(*options,pair=("0302","0900"),code=0,invalid=None):
        cmd=[binary,"--headless","--lite","--world","--vehicle","21","--quality","2","--data",root,
             "--job",*pair,"AUTO_MECCANO","--goods",tables/"merchandise.txt","--fleet",tables/"evehicles.txt",
             *map(str,options)]
        p=subprocess.run(cmd,capture_output=True,timeout=70)
        if invalid:
            require(p.returncode and not p.stdout and invalid in p.stderr,(ed,invalid,p.stderr[:150]))
            return
        require(p.returncode==code and not p.stderr,(ed,pair,options,p.returncode,p.stderr[:220]))
        data=json.loads(p.stdout)
        w,j,r,c=map(data.get,("world","job","road","company"))
        require((j["from"],j["to"])==pair or c["leg"]>1,"wrong order")
        if pair==("0302","0900"):
            require(j["kg"]==reference["kg"] and j["length_mm"]==reference["mm"] and
                    j["deadline"]==reference["deadline"],"unexpected cargo")
        require(j["tick"]==data["ticks"] and w["peak_rooms"]<=24 and j["panel"] and data["frames"] and
                j["opening_micro"]+j["credit_micro"]==j["balance_micro"]+sum(
                    r[k+"_micro"] for k in ("service","radio","police","stolen","camera")),"ledger drift")
        for receipt in c["receipts"]:
            require(receipt["balance"]==receipt["opening"]+receipt["freight"]-receipt["expenses"],"wrong receipt")
        return data

    with TemporaryDirectory(prefix="reht2-shift-") as tmp:
        folder=Path(tmp)
        paid=folder/"paid.rhtc"
        rescue=drive("--solo","--fuel",0,"--at",12,"rescue","--at",12,"rescue",
                     "--cancel",380,"--ticks",400,"--company-save",paid,code=3)
        r,c,j=rescue["road"],rescue["company"],rescue["job"]
        first,second=r["commands"]
        require(first["result"]=="paid" and first["tow"] and first["quote"]==first["debit"]==r["service_micro"]
                and second["result"]=="unavailable" and not second["debit"] and r["calls"]==1 and
                j["phase"]=="failed" and j["events"][-2:]==[[12,"rescue"],[380,"forfeited"]] and not j["received"]
                and c["cash"]==j["balance_micro"] and c["clock"]==380 and not c["licences"] and
                len(c["receipts"])==1 and r["odometer_mm"]>22000 and paid.is_file(),"tow and forfeiture")
        result["rescue"]=dict(price=first["debit"],cash=c["cash"],loss=j["credit_micro"],calls=r["calls"],
                              metres=round(r["odometer_mm"]/1000),tank=round(r["fuel_ppb"]/1e6))
        if not accept:
            check_result(ed,result,False)
            return result
        resume=drive("--company-load",paid,"--solo","--ticks",30,"--page",4)
        require(resume["road"]["initial_ppb"]==r["fuel_ppb"] and resume["road"]["initial_mm"]==r["odometer_mm"]
                and resume["company"]["cash"]==c["cash"]==resume["job"]["opening_micro"]
                and resume["company"]["clock"]==380 and not resume["company"]["receipts"] and
                resume["road"]["pages"]==8,"repeat debit or free fuel")
        result["fleet"]=digest(tables/"evehicles.txt")
        result["tariff"]=digest(tables/"restable.txt")
        result["density"]=[]
        for density in (1,7,14):
            data=drive("--traffic",density,"--ticks",3100)
            road=data["road"]
            require(road["samples"]==25 and road["occupancy"][1:]==[0,0,0],"uninvited service traffic")
            result["density"].append(road["occupancy"][0])

        tape=folder/"trip.rhtu"
        wet="--rival 21 --traffic 10 --patrols --gang --radars --stations manual --weather --climate 1 --clock-second 73000 --fair 0 --sky wiper@90 --sky low@100".split()
        talk="--at 15 cb-toggle --at 16 cb-call --at 17 cb-truce --at 18 cb-confirm".split()
        a=drive(*wet,*talk,"--ticks",1300,"--run-save",tape)
        b=drive(*wet,"--ticks",1800,"--run-load",tape)
        total=drive(*wet,*talk,"--ticks",3100)
        same(b,total)
        r,j,w=total["road"],total["job"],total["weather"]
        require(b["resumed"]==1300 and a["road"]["truce_until"]==r["truce_until"] and
                a["world"]["room"]!=total["world"]["room"] and total["crossings"]==1 and
                j["events"][-1]==[18,"radio_paid"] and len(r["commands"])==4 and
                all(x["result"]=="ok" and x["peer"]==129 for x in r["commands"]) and
                r["commands"][2]["quote"]==r["commands"][3]["debit"]==r["radio_micro"] and
                r["visible_peak"]>=2 and w["rain_ppm"]==w["wet_ppm"]==1000000 and w["wiping"] and w["lights"]==1,
                "CB, truce or storm lost")
        result["traffic"]=dict(tick=j["tick"],resume=b["resumed"],payment=r["radio_micro"],cash=j["balance_micro"],
                               through=r["truce_until"],users=r["occupancy"],rooms=len(total["world"]["rooms"]),
                               stations=r["stations"],radars=r["cameras"],peak=r["visible_peak"],demands=r["demands"])
        drive(*wet,"--seed",43,"--ticks",1,"--run-load",tape,invalid=b"incompatible journey")
        changed=bytearray(tape.read_bytes())
        changed[-1]^=1
        tape.write_bytes(changed)
        drive(*wet,"--ticks",1,"--run-load",tape,invalid=b"incompatible journey")
        active=folder/"active.rhtu"
        book=folder/"drivers.rhtb"
        shelf=folder/"parts.rhts"
        offers,profile,observed=stock(original,ed,list(poses(root)))
        require(offers["sto_aq"][1]&(1<<17),"unavailable navigator")
        shelf.write_bytes(profile.encode())
        result["stock"]=observed
        pair=("0104","0300")
        stops=["--stations","manual","--stop","benzo_ar1","Full","--stop","sto_aq","Option 17",
               "--stop","sto_ap","AllRepairs","--stock",shelf,"--shop-table",tables/"restable.txt","--fuel",65,"--solo"]
        stopped=drive(*stops,"--ticks",13800,"--run-save",active,pair=pair)
        v=stopped["road"]
        require(v["phase"]==3 and v["stops"]==1 and v["remaining"]>0 and not stopped["speed"] and
                0<v["dispensed_ml"]<100000 and not v["receipts"] and not v["service_micro"],"early fuel debit")
        end=drive(*stops,"--ticks",9200,"--run-load",active,pair=pair)
        baseline=drive(*stops,"--ticks",23000,pair=pair)
        same(end,baseline)
        q=end["road"]
        require(q["navigator"] and q["equipment"]==1<<17 and q["gps_mm"]>0 and q["receipts"]==2
                and q["service_micro"]==v["due"]+2500000000 and q["commands"][5]["debit"]==2500000000
                and end["job"]["events"][-2:]==[[13800+v["remaining"],"refuel"],[21550,"workshop"]],
                "pump settlement or upgrade")
        result["services"]=dict(remaining=v["remaining"],litres=round(v["dispensed_ml"]/1000),
                                pump_cents=round(v["due"]/10000),gps=round(q["gps_mm"]/1000),equipment=q["equipment"],
                                spent_cents=round(q["service_micro"]/10000))
        profile_keys=["--profiles",book,"--driver","Роман"]
        chain=drive(*stops,*profile_keys,"--portrait",8,"--emblem",51,"--page",1,"--variant",63,
                    "--next","0302","0100","AUTO_MECCANO",pair=pair)
        c,j,r=chain["company"],chain["job"],chain["road"]
        a,b=c["receipts"]
        require(chain["profile_driver"]==dict(name="Роман",portrait=8,emblem=51,count=1) and r["pages"]==1
                and book.is_file() and (a["from"],a["to"],b["from"],b["to"])==(*pair,"0302","0100")
                and a["result"]==b["result"]=="paid" and a["opening"]==reference["opening"]
                and b["opening"]==a["balance"]==j["opening_micro"] and c["cash"]==b["balance"]==j["balance_micro"]
                and c["clock"]==a["ticks"]+b["ticks"] and not chain["impacts"] and r["navigator"]
                and r["initial_ppb"]==a["fuel_ppb"] and r["initial_mm"]==a["odometer_mm"]
                and b["odometer_mm"]>a["odometer_mm"] and not b["expenses"] and j["received"]==j["kg"],
                "lost receipt, profile or truck")
        result["day"]=dict(ticks=[a["ticks"],b["ticks"]],income=[a["freight"],b["freight"]],
                           fees_cents=round(a["expenses"]/10000),cash_cents=round(c["cash"]/10000),
                           metres=round(b["odometer_mm"]/1000),tank=round(b["fuel_ppb"]/1e6),
                           rooms=len(chain["world"]["rooms"]),variant=c["variant"])
        before=book.read_bytes()
        restored=drive(*profile_keys,"--solo","--page",2,"--ticks",12,pair=pair)
        require(restored["profile_driver"]==chain["profile_driver"] and restored["company"]["clock"]==c["clock"]
                and restored["road"]["initial_ppb"]==b["fuel_ppb"] and restored["road"]["initial_mm"]==b["odometer_mm"]
                and restored["road"]["navigator"] and restored["road"]["pages"]==2
                and restored["job"]["opening_micro"]==c["cash"],"lost ownership or options")
        other=drive("--profiles",book,"--driver","Oleg","--page",3,"--solo","--ticks",2)
        require(other["profile_driver"]["count"]==2 and other["road"]["initial_mm"]==0 and other["road"]["pages"]==4
                and other["company"]["clock"]==0 and other["company"]["cash"]==reference["opening"],"leaked profile")
        drive("--profiles",book,"--driver"," ","--ticks",2,invalid=b"invalid driver name")
        drive("--next","0101","0300","AUTO_MECCANO","--ticks",2,invalid=b"receiving town")
        require(book.read_bytes()==before,"unfinished contracts mutated profile")
        result["profile"]=dict(**restored["profile_driver"],pages=15,clock=c["clock"])
    check_result(ed,result)
    return result

def check_result(ed,d,accept=True):
    order_reference(ed,d)
    require(d["observations"]==controls(ed),"original rescue series")
    r=d["rescue"]
    require(r==dict(price=1153000009,cash=34377006286,loss=-4469993705,calls=1,metres=23,tank=296),"roadside charge")
    if ed=="steam":
        require(all(level==0 and debit==r["price"] for level,debit in d["observations"]),"empty ZIL reference")
    if not accept:
        return
    firm=ref.load(ref.EVIDENCE/"firm-reht2.json")["results"][ed]["firm"]
    stations=ref.load(ref.EVIDENCE/"stations-reht2.json")
    require(d["fleet"]==firm["ev"] and d["tariff"]==stations["stations"] and
            d["stock"]==stations["results"][ed]["stations"]["offers"],"external fleet or service table changed")
    require(d["density"]==[25,129,130],"wrong traffic series")
    require(d["traffic"]==dict(tick=3100,resume=1300,payment=7000000000,cash=33000000000,through=7218,
                               users=[130,375,25,0],rooms=2,stations=38,radars=5,peak=4,demands=1),"road events")
    require(d["services"]==dict(remaining=801,litres=39,pump_cents=32639,gps=2131,equipment=131072,
                                spent_cents=282639),"service clock or price")
    require(d["day"]==dict(ticks=[43458,45148],income=[3056999057,3334086413],fees_cents=437939,
                           cash_cents=4201170,metres=8837,tank=585,rooms=95,variant=63),"shift summary")
    require(d["profile"]==dict(name="Роман",portrait=8,emblem=51,count=1,pages=15,clock=88606),"wrong profile")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"priority","ctrl_off","tow_behind","motorist_confirm","rescue_repeat","fuel_clock",
             "pump_cancel","option_install","site_rotated","second_charge","cancel_retry","reset_tank",
             "switch_order","cb_value","saved_extend","large","hint"}<=set(data["cases"]),"shift cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"shift binaries")
    require(data["shift"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        check_result(ed,result["shift"])
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/shift-reht2.md"
                        and r["original"]=="evidence/shift-original.md" for r in rows),"stale shift cells")
