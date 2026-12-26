"""Cross the streaming world in reHT2. Compare the long order with archived game saves."""
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from compare_orders import TARGETS, digest, ref, require
from probe_wheels import profile

RUN="journey-20261225"
ATOMIC=242
CASES=("SHELL-08","SHELL-09","INPUT-03","INPUT-04","INPUT-08","CLOCK-04","CLOCK-05","CLOCK-06",
       "DRIVE-03","DRIVE-05","DRIVE-10","CAM-02","CAM-03","CAM-05","FLOW-14","FLOW-15","WORLD-15")
MODES={"sim":CASES}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"journey")


def tools(program):
    return {"trip":program.with_name("reht2_trip"+program.suffix)}


def verdict(case):
    return "internal"


def order_reference(ed,result):
    record=ref.load(ref.EVIDENCE/f"freight-{ed}.json")
    load=record["saves"]["load"]
    require(record["edition"]==ed and record["inputs"]["king.exe"]==result["game"] and
            record["inputs"]["vehicle.tech"]==result["tech"],"wrong game image")
    require((load["source"],load["target"],load["cargo"])==(3,9,26),"reference order")
    # Inclusive deadline. The last allowed whole tick cannot exceed the saved time.
    return dict(kg=round(load["quantity"]*6),opening=round(load["cash"]*1e6),mm=round(load["metres"]*1000),
                deadline=int(load["duration"]*120),maximum=record["panel"]["maximum"])


def scan_gates(program,root):
    p=subprocess.run([fleet_program(program),"--starts",root],capture_output=True,timeout=90)
    require(not p.returncode and not p.stderr,("depot starts",p.stderr[:220]))
    points={}
    for line in p.stdout.decode("ascii").splitlines():
        gate,town,room,distance=line.split()
        key=int(gate),int(town)
        require(key not in points and room.startswith("room_") and 0<=int(distance)<=10000,line)
        points[key]=(room,int(distance))
    expected={(100*a+b,t) for a in range(11) for b in range(1,5) for t in range(11) if a!=t}
    require(points.keys()==expected,"missing pickup")
    # Every destination from a given bay must agree about its initial geometry.
    gates={}
    for (gate,_),value in points.items():
        require(gates.setdefault(gate,value)==value,"inconsistent gate")
    return dict(pairs=len(points),gates=len(gates),rooms=len({r for r,_ in gates.values()}),
                shift_mm={str(k):d for k,(_,d) in gates.items() if d})


def scenes(program,tables,root,ed,source=None,accept=True):
    original=source or root
    result=dict(physics="onboard",game=digest(original/"king.exe"),tech=digest(original/"vehicle.tech"))
    result["reference"]=order_reference(ed,result)
    binary=tools(program)["trip"]

    def drive(start,end,*options,code=0):
        cmd=[binary,"--headless","--lite","--world","--vehicle","21","--quality","2","--data",root,
             "--job",start,end,"AUTO_MECCANO","--goods",tables/"merchandise.txt",*map(str,options)]
        p=subprocess.run(cmd,capture_output=True,timeout=75)
        require(p.returncode==code and not p.stderr,(ed,start,options,p.returncode,p.stderr[:220]))
        data=json.loads(p.stdout)
        w,j=data["world"],data["job"]
        require((j["from"],j["to"],j["product"],data["slot"])==(start,end,"AUTO_MECCANO",21) and
                j["tick"]==data["ticks"] and j["panel"] and data["frames"]>=2 and j["mass_kg"]==5100+j["kg"]
                and j["actors"]==len(j["rivals"]) and w["peak_rooms"]<=24 and
                j["opening_micro"]+j["credit_micro"]==j["balance_micro"] and
                abs(j["fuel_ml"]+j["used_ml"]-255000)<=1 and j["tyres_ppb"]<=10**9,"inconsistent ride")
        require(j["events"][:3]==[[0,"offered"],[1,"accepted"],[1,"loaded"]],"unexpected start")
        return data,w,j

    d,w,j=drive("0302","0900","--rival",21,"--map",2,"--ticks",700,"--restart-at",300)
    require(d["restarts"]==1 and w["map"]==2 and w["marks"] and w["roads"] and
            j["phase"]=="driving" and j["tick"]==j["race_tick"]==400 and j["nearby_peak"]==1 and
            j["rivals"][0]["mm"]>125000 and j["events"][-1][1]=="loaded" and
            23000<j["odometer_mm"]<28000 and j["used_ml"]>0 and j["integrity_ppb"]==10**9,"reload")
    result["restart"]=dict(kg=j["cargo"],mm=j["length_mm"],opening=j["opening_micro"],deadline=j["deadline"],
                           maximum=j["fee_cents"]//100,metres=round(j["odometer_mm"]/1000),near=j["nearby_peak"])
    if not accept:
        check_result(ed,result,False)
        return result

    result["starts"]=scan_gates(program,root)
    d,w,j=drive("0302","0900","--solo","--park",1,801,"--cancel",800,"--ticks",810,code=3)
    require(d["parked"] and j["phase"]=="failed" and j["tick"]==800 and j["race_tick"]==799 and
            not d["peak_speed"] and j["events"][3:]==[[800,"forfeited"]] and not j["received"]
            and not j["odometer_mm"] and not j["progress_mm"] and not j["rivals"],"handbrake or cancellation")
    result["cancel"]=dict(tick=j["tick"],credit=j["credit_micro"],balance=j["balance_micro"])

    d,w,j=drive("0804","0400","--solo","--centre-line","--ticks",3500)
    require(j["events"][3:]==[[3419,"wall"],[3419,"damaged"]] and d["impacts"]==1 and
            w["rooms"]==["room_bd12","room_bd11"] and j["phase"]=="driving" and not d["speed"] and
            j["cargo"]==j["kg"] and j["tyres_ppb"]<10**9 and j["brakes_ppb"]<10**9 and any(w["dents"]),
            "contact order or multiple impacts")
    result["wall"]=dict(tick=j["events"][3][0],intact_ppm=round(j["integrity_ppb"]/1000),dents=w["dents"])

    d,w,j=drive("0804","0400","--solo")
    require(w["arrived"] and not d["impacts"] and j["received"]==j["kg"] and
            j["phase"]=="paid" and j["integrity_ppb"]==10**9,"median avoidance")
    result["lane"]=dict(tick=j["tick"],credit=j["credit_micro"],rooms=len(w["rooms"]))

    def finish(*options):
        d,w,j=drive("0104","0300",*options)
        tick=j["tick"]
        require(w["arrived"] and w["rooms"][0]=="room_ar_046" and w["room"]=="room_ap_048"
                and j["phase"]=="paid" and j["race_tick"]==tick<j["deadline"] and not j["cargo"]
                and j["received"]==j["kg"] and j["integrity_ppb"]==10**9 and not d["impacts"]
                and j["events"][-3:]==[[tick,k] for k in ("arrived","delivered","paid")]
                and j["progress_mm"]<j["length_mm"] and round(j["used_ml"]/1000)==(60 if "--solo" in options else 57) and
                j["tyres_ppb"]<10**9 and j["brakes_ppb"]<10**9,"gate, wear or settlement")
        first=[r for r in j["rivals"] if r["finish"]]
        require(all(r["finish"]<tick and r["credit_micro"]>0 for r in first) and
                bool(j["ahead"])==bool(first) and j["place"]==1+len(first),"finish order")
        if first:
            require(j["events"][3:-3]==[[min(r["finish"] for r in first),"rival_arrived"]] and
                    j["nearby_peak"]>=1,"missing rival")
        return dict(mm=j["length_mm"],rooms=len(w["rooms"]),tick=tick,metres=round(j["progress_mm"]/1000),
                    slots=[r["slot"] for r in j["rivals"]],ahead=len(first),credit=j["credit_micro"],
                    kg=j["received"],mounts=j["mounts"],place=j["place"],litres=round(j["used_ml"]/1000))

    result["race"]=finish()
    with TemporaryDirectory(prefix="reht2-journey-") as directory:
        path=Path(directory)/"road.rhtg"
        path.write_bytes(profile(original,ed)[1])
        result["solo"]=finish("--solo","--grip",path)
        d,w,j=drive("0302","0900","--grip",path)
        tick=j["tick"]
        require(j["phase"]=="paid" and tick==j["race_tick"]<j["deadline"] and w["arrived"]
                and w["room"]=="room_dc_006" and w["rooms"][0]=="room_ap_048"
                and j["received"]==j["kg"] and j["integrity_ppb"]==10**9 and not j["cargo"]
                and j["mounts"]==6 and j["progress_mm"]<j["length_mm"] and not d["impacts"]
                and j["events"][-3:]==[[tick,k] for k in ("arrived","delivered","paid")]
                and len(j["rivals"])==5 and all(0<u["finish"]<tick for u in j["rivals"])
                and j["ahead"] and j["place"]==6 and d["min_contacts"]>=2,"mountain delivery")
        save=ref.load(ref.EVIDENCE/f"freight-{ed}.json")
        rate=round(save["saves"]["load"]["rate"]*1e6)
        # Compare the undamaged base rate with the contract. The archived
        # run took damage, so its net cash is not the expected amount here.
        require(abs(j["credit_micro"]-rate)<=1,"wrong base rate")
        result["mountain"]=dict(tick=tick,rooms=len(w["rooms"]),place=j["place"],credit=j["credit_micro"],
                                fuel_l=round(j["fuel_ml"]/1000),gate_dm=[round(d[k]*10) for k in ("x","y","z")])
    check_result(ed,result)
    return result


def check_result(ed,d,accept=True):
    # Keep the exact older clocks for the published instantaneous-shift run.
    timed=d.get("physics")=="onboard"
    require(timed or "physics" not in d,"unrecognised driver profile")
    ticks=({"wall":3419,"lane":30665,"mountain":156277,"solo":40632,"race":40358} if timed else
           {"wall":3418,"lane":30656,"mountain":155639,"solo":40207,"race":40357})
    r=d["reference"]
    require(r==order_reference(ed,d) and all(d["restart"][k]==v for k,v in r.items()) and
            d["restart"]["metres"]==26 and d["restart"]["near"]==1,"original load or reset mismatch")
    if not accept:
        return
    offsets={**{str(400+i):2000 for i in range(1,5)},**{str(700+i):1500 for i in range(1,5)}}
    if not timed:
        offsets.update({"1001":4250,"1002":4250,"1003":4500,"1004":4317})
    require(d["starts"]==dict(pairs=440,gates=44,rooms=11,shift_mm=offsets),"pickup placements")
    require(d["cancel"]==dict(tick=800,credit=-4469993705,balance=35530006295),"forfeit")
    require(d["lane"]==dict(tick=ticks["lane"],credit=2879142719,rooms=16),"lane crossing")
    require(d["mountain"]==dict(tick=ticks["mountain"],rooms=141,place=6,credit=6590540896,
                                 fuel_l=34 if timed else 42,
                                 gate_dm=[23700,-5500,2109]),"Gorny")
    wall=d["wall"]
    require(wall["tick"]==ticks["wall"] and abs(wall["intact_ppm"]-(934292 if timed else 934253))<=2 and wall["dents"]==[0,2,0,0,0,0,0,0],"cargo damage")
    for mode in ("solo","race"):
        run=d[mode]
        solo=mode=="solo"
        require(run["mm"]==4158117 and run["rooms"]==46 and run["metres"]==4151 and run["kg"]==r["kg"] and
                run["mounts"]==(6 if solo else 0) and run["ahead"]==(0 if solo else 3) and run["place"]==run["ahead"]+1
                and run["slots"]==([] if solo else [18,19,23,22,25]) and run["litres"]==((60 if timed else 56) if solo else 57)
                and run["tick"]==ticks[mode]
                and run["credit"]==(3056999057 if solo else 2037999371),"journey "+mode)


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"pad_side","pad_edge","pad_price","lane_right","lane_join","lane_centre","other_level","rival_income","receipt","duplicate_load","wall","no_repeat","exact_gate","jitter",
             "confirm_banner","one_axis_brake","park_moving","look_return","boom","rig_twice","late_gate"}
            <=set(data["cases"]),"journey cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"journey binaries")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    require(data["journey"]==prior["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        check_result(ed,result["journey"])
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/journey-reht2.md"
                        and r["original"]=="evidence/journey-original.md" for r in rows),"stale journey cells")
