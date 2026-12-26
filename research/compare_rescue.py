"""Compare roadside payment, autonomous fuel use and tyres with archived F8 pairs."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_hud import HUD
from report_template import race_template
from compare_radio import fingerprint
from compare_race import (ARCHIVE, EDITIONS, HZ, PRIMARY, SERIES, SOURCE, TARGETS, digest,
                          grid_args, inspect, invoke, manifests, ref, require, xai)
from compare_race import (PASSES, APPROACH, AWARDS, measured, verdict, award_result, pass_trace,
                          pass_result, approach_trace, approach_result)
from reference.waybill import anm

OBSERVED=ref.EVIDENCE/"rescue-original.json"
TYRE_PPM=5


def read_car(data,xyz):
    """The narrow ZIL profile of the indexed laboratory captures, not a save importer."""
    marker=struct.pack("<II",100000,3)
    require(data.count(marker)==1,"missing or duplicate player in anm")
    p=data.index(marker)
    require(p+323<=len(data) and struct.unpack_from("<II",data,p+315)==(100001,3),
            "truncated vehicle list")
    code=data[p+8:p+10]
    require(re.fullmatch(rb"[a-z]{2}",code) and not data[p+10] and
            struct.unpack_from("<II",data,p+11)==(300,1021) and
            re.match(rb"room_"+code+rb"(_\d{3}|\d\d[a-z]?\d?)\x00",data[p+31:p+54]),
            "unknown player truck or room")
    gap=math.dist(xyz,struct.unpack_from("<3f",data,p+299))
    require(gap<=6,"anm outside XAI cab neighbourhood")
    metres,engine,fuel,tyres,brakes,*rest=struct.unpack_from("<8f",data,p+227)
    require(0<=metres<=100000 and all(0<=x<=1 for x in [engine,fuel,tyres,brakes,*rest]),
            "bad odometer or component fraction")
    return dict(metres=metres,fuel=fuel,tyres=tyres,brakes=brakes,gap_mm=round(gap*1000))


def observations(folder,known,expenses):
    chain=hashlib.sha256()
    files=[folder/"load.pl1", *sorted(folder.glob("checkpoint*.pl1"),key=lambda p:int(p.stem[10:])),
           folder/"before.pl1"]
    rows=[]
    for path in files:
        require(path.stat().st_size<=7000000,"oversize save")
        raw=path.read_bytes()
        chain.update(hashlib.sha256(raw).digest())
        content=xai(raw)
        lead=inspect(content)
        owner=next(manifests(content,positions=True,parking=True),None)
        require(owner and owner["vehicle"]==64 and
                (lead["cargo"],lead["source"],lead["target"])==(26,3,9),"wrong player")
        tick=round((lead["duration"]-lead["remaining"])*HZ)
        rows.append(dict(tick=tick,cash_micro=round(lead["cash"]*1e6),**read_car(anm(raw),owner["xyz"])))
    require(chain.hexdigest()==known["chain"] and len(rows)==known["samples"],"different F8")
    require(all(a["tick"]<b["tick"] and a["metres"]<=b["metres"] for a,b in zip(rows,rows[1:])),
            "non-linear branch")
    charges=[dict(after=a["tick"],through=b["tick"],cost_micro=a["cash_micro"]-b["cash_micro"])
             for a,b in zip(rows,rows[1:]) if a["cash_micro"]!=b["cash_micro"]]
    require(charges==expenses and len(expenses)==2,"changed cash history")
    control=folder/"control"
    calls=[r[2] for r in map(json.loads,control.read_bytes().splitlines()) if r[1]=="rescue"]
    require(calls and all(isinstance(i,int) and 0<i<25000 for i in calls),"missing rescue log")
    # Identify the second expense by cash alone, before inspecting any wear delta.
    i=next(i for i,row in enumerate(rows) if row["tick"]==charges[1]["through"])
    require(1<i<len(rows)-1,"service outside series")
    return dict(chain=known["chain"],control=digest(control),attempts=calls,
                cost_micro=charges[1]["cost_micro"],service_index=i,rows=rows)


def extract():
    race=ref.load(SOURCE)
    hud=ref.load(HUD)
    require(hud["reference"]==digest(SOURCE),"stale archive")
    runs={ed:{name:observations(ARCHIVE/"lab"/f"{ed}-{name}",race["runs"][ed][name],
                                hud["runs"][ed][name]["costs"]) for name in SERIES} for ed in EDITIONS}
    return dict(reference=digest(SOURCE),expenses=digest(HUD),hz=HZ,runs=runs)


def intervals(run):
    rows=run["rows"]
    return [(a["tyres"],b["metres"]-a["metres"],round(b["tyres"]*1e6))
            for i,(a,b) in enumerate(zip(rows,rows[1:]),1) if i!=run["service_index"]]


def scan(program,known):
    pairs=intervals(known)
    raw="".join(f"{start!r} {length!r}\n" for start,length,_ in pairs).encode()
    output=subprocess.run([program,"--wear-scan"],capture_output=True,timeout=15,input=raw,check=True)
    values=list(map(int,output.stdout.splitlines()))
    require(len(values)==len(pairs) and not output.stderr,"incomplete tyre scan")
    return values


def report_control(text,replay):
    # A stale generated header can leave the data intact but hide controls.
    begin,tail=race_template()
    require(text.startswith(begin) and text.endswith(tail),"stale report template")
    body=json.loads(text[len(begin):-len(tail)])
    require(body["road_calls"]==replay["road_calls"] and body["hud_track"]==replay["hud_track"]
            and body["hud"]==replay["hud"],"incomplete rescue replay")
    return fingerprint([begin,tail])


def live(base,ed):
    args=base+["--race","--hud","--fuel-ppm","0"]
    # No time elapses between the request and its feedback. A subsequent
    # cancellation makes the service debit distinguishable from the penalty.
    commands=["Num+","120 Ctrl+Up Centre","911","240 Ctrl+Up Centre","Num-"]
    process=subprocess.run(args+["--player"],capture_output=True,input=("\n".join(commands)+"\n").encode(),
                           timeout=40)
    require(process.returncode==3 and not process.stderr,"short live test failed")
    start,load,dry,paid,moving,stop=map(json.loads,process.stdout.splitlines())
    require(not start["road_calls"] and not load["hud"]["rpm100"] and not dry["speed_m_s"]
            and not dry["progress_mm"] and not dry["fuel_ppm"] and dry["hud"]["service"]["warning"]
            and moving["progress_mm"]>0 and moving["fuel_ppm"]<paid["fuel_ppm"],"lost fuel cutoff")
    call,=paid["road_calls"]
    require(dry["tick"]==paid["tick"]==call["tick"] and
            paid["hud"]["cash_micro"]==dry["hud"]["cash_micro"]-call["paid_micro"] and
            paid["hud"]["service"]["level"]==4 and not paid["hud"]["service"]["warning"] and
            stop["balance_micro"]==paid["hud"]["cash_micro"]+stop["transaction_micro"] and
            stop["events"][-1][1]=="forfeited" and stop["transaction_micro"]<0,"invalid rescue ledger")
    with TemporaryDirectory() as temp:
        path=Path(temp)/"report.html"
        replay=invoke(args+["--rescue-at",str(call["tick"]),"--report",path],ed,
                      [c for c in commands if c!="911"],3)
        template=report_control(path.read_text("utf8"),replay)
    for k in ("road_calls","hud","events","balance_micro","transaction_micro","odometer_mm"):
        require(stop[k]==replay[k],f"scheduled call changed {k}")
    return dict(template=template,call=call,after=paid["hud"]["service"],moving_mm=moving["progress_mm"],
                cancelled_micro=stop["transaction_micro"],feedback=fingerprint([f["hud"] for f in
                (start,load,dry,paid,moving,stop)]))


def stations(track,known):
    """First 5 Hz panel at or beyond each odometer reading before the depletion window."""
    data=[]
    k=0
    for row in known["rows"][:known["service_index"]-1]:
        while k<len(track) and track[k]["service"]["odometer_mm"]<row["metres"]*1000:
            k+=1
        require(k<len(track),"short trip")
        panel=track[k]
        meters=panel["service"]
        data.append([panel["tick"],meters["odometer_mm"],meters["fuel_ppm"],meters["brakes_ppm"]])
    return data


def comparison(known,trip):
    before=known["rows"][:known["service_index"]-1]
    require(len(before)==len(trip["stations"])>0,"missing checkpoint")
    fuel,brakes=[],[]
    prior=-1
    for row,(tick,mm,f,b) in zip(before,trip["stations"]):
        require(prior<tick and 0<=mm-row["metres"]*1000<=10000 and
                0<=f<=1000000 and 0<=b<=1000000,"station out of range")
        prior=tick
        fuel.append(abs(f-round(row["fuel"]*1e6)))
        brakes.append(abs(b-round(row["brakes"]*1e6)))
    end=abs(trip["end_ppm"]-round(known["rows"][-1]["fuel"]*1e6))
    # A refill inside the sampled section invalidates both continuous curves.
    intact=all(call["mm"]>trip["stations"][-1][1] for call in trip["calls"])
    return dict(stations=len(fuel),fuel_mae_ppm=round(sum(fuel)/len(fuel)),fuel_peak_ppm=max(fuel),
                end_delta_ppm=end,brakes_mae_ppm=round(sum(brakes)/len(brakes)),brakes_peak_ppm=max(brakes),
                ref31=intact and sum(fuel)<=30000*len(fuel) and max(fuel)<=60000 and end<=20000,
                ref32=intact and sum(brakes)<=50000*len(brakes) and max(brakes)<=100000)


def race_trace(pilot,original,ed,name):
    actual=measured(pilot,original)
    passes=ref.load(PASSES)["runs"][ed][name]
    actual["order_trace"]=pass_trace(pilot["standings"],passes,min(actual["finish"][-2:]))
    points=ref.load(APPROACH)["runs"][ed][name]
    actual["approach_trace"]=approach_trace(pilot["standings"],points)
    return actual


def joint_checks(actual,ed,name):
    original=ref.load(SOURCE)["runs"][ed][name]
    result=verdict(actual,original)
    result["pass_match"]=pass_result(actual["order_trace"],original,ref.load(PASSES)["runs"][ed][name])
    result.update(approach_result(actual["approach_trace"],original,actual["finish"],
                                  ref.load(APPROACH)["runs"][ed][name],record_early_finish=True))
    result.update(award_result(actual,original,ref.load(AWARDS)["runs"][ed][name]))
    return dict(**result,ref34=bool(result["outcome"] and result["pass_match"] and result["award_match"]
                                   and result["approach_match"] and result["intervals_ok"]==5))


def trial(base,ed,name,original,initial,known):
    args=base+grid_args(original["grid"])+["--fuel-ppm",str(initial),"--hud","--radars"]
    pilot=invoke(args+["--auto-rescue"],ed)
    calls=pilot["road_calls"]
    schedule=sum((["--rescue-at",str(c["tick"])] for c in calls),[])
    replay=invoke(args+schedule,ed,pilot["commands"])
    for k in ("road_calls","hud_track","hud","trajectory","events","standings","race","tick","receipt",
              "service_spent_micro","balance_micro","consumed_ul","odometer_mm","tickets","fines_micro"):
        require(pilot[k]==replay[k],f"changed external driver {k}")
    require(pilot["delivered"] and pilot["capacity_ul"]==255000015 and
            pilot["balance_micro"]==pilot["opening_micro"]-pilot["service_spent_micro"]-pilot["fines_micro"]+
            pilot["transaction_micro"],"lost settlement")
    track=pilot["hud_track"]
    points={h["tick"]:h["service"] for h in track}
    return dict(start_ppm=initial,end_ppm=pilot["fuel_ppm"],used_ul=pilot["consumed_ul"],
                odo_mm=pilot["odometer_mm"],service_micro=pilot["service_spent_micro"],
                balance_micro=pilot["balance_micro"],receipt_micro=pilot["transaction_micro"],
                fines_micro=pilot["fines_micro"],race=race_trace(pilot,original,ed,name),
                calls=[dict(**c,mm=points[c["tick"]]["odometer_mm"]) for c in calls],
                stations=stations(track,known),frames=len(track),trace=fingerprint([h["service"] for h in track]),
                controls=fingerprint(pilot["commands"]))


def checks(item,known):
    i=known["service_index"]
    rows=known["rows"]
    before,after=rows[i-1:i+1]
    cash=known["cost_micro"]
    c=item["short"]["call"]
    h=item["short"]["after"]
    # The price experiment only matches an observed empty tank and one attempt.
    isolated=(len(known["attempts"])==1 and before["fuel"]==c["before_ppm"]==0 and
              c["paid_micro"]==c["price_micro"]==cash and c["after_ppm"]==h["fuel_ppm"]==300000 and
              0<after["fuel"]<=c["after_ppm"]/1e6 and
              after["tyres"]>before["tyres"] and after["brakes"]>before["brakes"] and
              h["tyres_ppm"]==h["brakes_ppm"]==1000000)
    trip=item["full"]
    calls=trip["calls"]
    # Bracket the moment of depletion using the two independent odometer readings.
    lo,hi=(round(rows[j]["metres"]*1000) for j in (i-2,i-1))
    timed=(len(calls)==1 and len(known["attempts"])==1 and before["fuel"]==0 and
           lo<calls[0]["mm"]<=hi and calls[0]["before_ppm"]==0 and
           calls[0]["paid_micro"]==trip["service_micro"]==cash)
    expected=intervals(known)
    require(len(expected)==len(item["tyres_ppm"])>0,"tyre interval missing")
    errors=[abs(y-value) for (_,_,y),value in zip(expected,item["tyres_ppm"])]
    return dict(ref27=isolated,ref28=timed,ref29=max(errors)<=TYRE_PPM,
                price_delta_micro=c["paid_micro"]-cash,empty_window_mm=[lo,hi] if before["fuel"]==0 else None,
                tyres=len(errors),tyre_max_ppm=max(errors),**comparison(known,trip))


def run(program,tables,stage):
    source=ref.load(OBSERVED)
    races=ref.load(SOURCE)
    goods=tables/"merchandise.txt"
    require(digest(goods)==races["goods"],"wrong merchandise")
    results={}
    for ed in (PRIMARY,"gog"):
        root=ARCHIVE/ed/stage/"game"
        base=[program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21"]
        short=live(base,ed)
        results[ed]={}
        for name,location in SERIES.items():
            known=source["runs"][ed][name]
            original=races["runs"][ed][name]
            evidence=location/f"pilot-{ed}.json"
            require(digest(evidence)==original["evidence"],"changed control")
            ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(evidence)["inputs"])
            trial_data=trial(base,ed,name,original,1000000,known)
            item=dict(short=short,full=trial_data,tyres_ppm=scan(program,known))
            item["checks"]=checks(item,known)
            item["joint"]=joint_checks(trial_data["race"],ed,name)
            results[ed][name]=item
    return dict(platform=ref.platform_of(program),program=digest(program),
                inputs=dict(reference=digest(OBSERVED),goods=digest(goods),tyre_tolerance_ppm=TYRE_PPM),
                results=results)


def validate(result):
    source=ref.load(OBSERVED)
    require(source["reference"]==digest(SOURCE) and source["hz"]==HZ and source["expenses"]==digest(HUD)
            and result["inputs"]==dict(reference=digest(OBSERVED),goods=ref.load(SOURCE)["goods"],
                                       tyre_tolerance_ppm=TYRE_PPM),"changed service control")
    require(set(result["results"])==set(EDITIONS),"missing installation")
    for ed,runs in result["results"].items():
        require(set(runs)==set(SERIES),"missing run")
        for name,r in runs.items():
            require(r["full"]["frames"]>1000 and r["full"]["start_ppm"]==1000000 and
                    r["checks"]==checks(r,source["runs"][ed][name]) and
                    r["joint"]==joint_checks(r["full"]["race"],ed,name) and
                    sum(c["paid_micro"] for c in r["full"]["calls"])==r["full"]["service_micro"],
                    "invalid result")


def merge(files):
    reports=[ref.load(f) for f in files]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["inputs"]==reports[0]["inputs"] and r["results"]==reports[0]["results"],
                "different service results")
    return dict(programs={r["platform"]:r["program"] for r in reports},
                inputs=reports[0]["inputs"],results=reports[0]["results"])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    modes=parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--program",type=Path)
    modes.add_argument("--extract",action="store_true")
    modes.add_argument("--merge",type=Path,nargs=3)
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--strict",action="store_true",help="require Steam REF-27 and REF-29")
    parser.add_argument("--consumption",action="store_true",help="also require Steam REF-28 and REF-31")
    parser.add_argument("--joint",action="store_true",help="also require Steam REF-34")
    parser.add_argument("--brakes",action="store_true",help="also require Steam REF-32")
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.extract:
        result=extract()
    else:
        require(not args.program or args.tables,"missing tables")
        result=run(args.program.resolve(),args.tables,args.stage) if args.program else merge(args.merge)
        validate(result)
    args.out.write_bytes((json.dumps(result,indent=1,allow_nan=False)+"\n").encode())
    failed=False
    for ed,groups in result.get("results",{}).items():
        for name,r in groups.items():
            flags=r["checks"]
            print(ed,name,flags,"end_ppm",r["full"]["end_ppm"],"joint",r["joint"])
            failed |= ed==PRIMARY and ((args.strict and not (flags["ref27"] and flags["ref29"])) or
                                       (args.consumption and not (flags["ref28"] and flags["ref31"])) or
                                       (args.brakes and not flags["ref32"]) or
                                       (args.joint and not r["joint"]["ref34"]))
    if failed:
        raise SystemExit(2)


if __name__=="__main__":
    main()
