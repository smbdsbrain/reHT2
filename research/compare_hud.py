"""Read the original 800x600 HUD and F3 bars. Exercise the native session and replay."""
import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from compare_radio import fingerprint, launch
from compare_race import (ARCHIVE, EDITIONS, HZ, PRIMARY, SERIES, SOURCE, TARGETS,
                          digest, grid_args, inspect, invoke, ref, require, xai)
from reference.instruments import read_hud, digits, SMALL

HUD=ref.EVIDENCE/"hud-original.json"
SCALES={"estimate":99,"mass":76,"volume":76,"cash":158,"vehicle":158}


def picture(pixel):
    data=read_hud(pixel)
    def dark(x,y):
        return max(pixel[x,y][:3])<40
    place,field=(digits(dark,SMALL,(i,)) for i in (-349,-312))
    require((place is None and field is None) or (place and field and place<=field),"ambiguous rank")
    def width(left,y,n,color=(255,0,0),direction=1):
        active=[pixel[left+i*direction,y][:3]==color for i in range(n)]
        require(active==sorted(active,reverse=True),"broken F3 bar")
        return sum(active)
    bars=dict(estimate=width(17,260,99),mass=width(17,331,76),volume=width(96,331,76),
              cash=width(17,291,158),vehicle=width(174,291,158,(255,255,0),-1))
    require(0<bars["cash"]+bars["vehicle"]<=158,"missing info board")
    return dict(**data,place=place,field=field,bars=bars)


def ledger(folder,known):
    files=[folder/"load.pl1", *sorted(folder.glob("checkpoint*.pl1"),key=lambda p:int(p.stem[10:])),
           folder/"before.pl1"]
    previous=None
    changes=[]
    chain=hashlib.sha256()
    for path in files:
        raw=path.read_bytes()
        chain.update(hashlib.sha256(raw).digest())
        s=inspect(xai(raw))
        cash=round(s["cash"]*1e6)
        tick=round((s["duration"]-s["remaining"])*HZ)
        if previous is not None and cash!=previous[1]:
            changes.append(dict(after=previous[0],through=tick,cost_micro=previous[1]-cash))
        previous=tick,cash
    require(chain.hexdigest()==known["chain"] and len(files)==known["samples"],"different F8")
    return changes


def extract():
    from PIL import Image
    races=ref.load(SOURCE)
    runs={}
    for ed in EDITIONS:
        runs[ed]={}
        for name,location in SERIES.items():
            source=location/f"pilot-{ed}.json"
            known=races["runs"][ed][name]
            pilot=ref.load(source)
            require(digest(source)==known["evidence"],"changed pilot")
            folder=ARCHIVE/"lab"/f"{ed}-{name}"
            images={}
            for key in ("pass0-accepted","before","receipt"):
                path=folder/f"{key}.png"
                if key!="pass0-accepted":
                    require(digest(path)==pilot["panel"][key+"_sha256"],"different reference frame")
                with Image.open(path) as im:
                    require(im.size==(800,600),"unsupported layout")
                    images[key]=dict(sha256=digest(path),**picture(im.load()))
            motion=ref.load(folder/"arrival.json")
            chain=hashlib.sha256()
            states=Counter()
            for i,row in enumerate(motion):
                path=folder/f"arrival{i:03d}.png"
                chain.update(bytes.fromhex(digest(path)))
                with Image.open(path) as im:
                    require(im.size==(800,600),"unsupported arrival layout")
                    d=read_hud(im.load())
                require(all(d[k]==row[k] for k in d),"instrument trace mismatch")
                if d["kmh"]:
                    states[d["kmh"],d["gear"],d["rpm100"]]+=1
            require(states and images["before"]["place"]==pilot["panel"]["rank"]
                    and images["before"]["field"]==pilot["panel"]["entrants"],"missing branch")
            cash={k:round(pilot["saves"][k]["cash"]*1e6) for k in ("load","before","paid")}
            costs=ledger(folder,known)
            require(cash["load"]-sum(x["cost_micro"] for x in costs)==cash["before"],"wrong balance")
            runs[ed][name]=dict(images=images,anchor=motion[0]["pose"][:2],cash=cash,costs=costs,
                                arrival_sha256=digest(folder/"arrival.json"),frames=len(motion),
                                chain=chain.hexdigest(),moving=[[*k,v] for k,v in sorted(states.items())])
    return dict(reference=digest(SOURCE),hz=HZ,scales=SCALES,runs=runs)


def clock(ticks):
    seconds=ticks//HZ
    return f"{seconds//60:02d}:{seconds%60:02d}"


def check_frame(frame):
    h=frame["hud"]
    require(frame["tick"]==h["tick"] and h["automatic"] and
            h["gear"]==({0:"R",1:"N"}.get(frame["gear"],str(frame["gear"]-1))),"stale gearbox")
    rate=3.6 if h["unit"]=="km/h" else 3.6/1.6
    require(h["speed"]==int(abs(frame["speed_m_s"])*rate),"stale speed")
    order=h["order"]
    if order:
        require(order["place"]==frame["race"]["place"] and order["field"]==frame["race"]["field"]
                and order["left_ticks"]==frame["remaining_ticks"] and h["time"]==clock(order["left_ticks"]),
                "stale contract")
    else:
        require(h["time"]=="00:00" and not frame["on_board_kg"],"clock before order")


def live(base,flag):
    commands=["Num+","239 Release Centre"]+["6 Up Centre"]*80+["1200 Down Centre","Num-"]
    process=subprocess.run(base+["--race","--fuel","--player",flag],capture_output=True,timeout=60,
                           input=("\n".join(commands)+"\n").encode())
    require(process.returncode==3 and not process.stderr,"short live test failed")
    *frames,stop=map(json.loads,process.stdout.splitlines())
    require(len(frames)==len(commands) and stop["events"][-1]==[1921,"forfeited"],"wrong commands")
    for frame in frames:
        check_frame(frame)
    initial,start,rest,end=[r["hud"] for r in (frames[0],frames[1],frames[-1],stop)]
    require(not initial["order"] and not end["order"] and initial["f3"]["estimate"]==0 and
            not end["f3"]["volume"] and end["cash_micro"]<initial["cash_micro"] and
            start["order"]["estimate_micro"]<start["order"]["maximum_micro"] and
            rest["gear"]=="N" and rest["speed"]==0 and rest["rpm100"]==initial["rpm100"],"bad stop")
    require(frames[2]["tick"]==240 and start["time"]==clock(stop["deadline_tick"]-1),"bad timer")
    return [f["hud"] for f in frames]


def readings(h):
    order=h["order"] or {}
    return dict(kmh=h["speed"],gear=h["gear"],rpm100=h["rpm100"],place=order.get("place"),
                field=order.get("field"),bars=h["f3"],time=h["time"],cash_micro=h["cash_micro"])


def rolling(states,acceleration):
    # Not time aligned. Only test which triples were also seen during
    # acceleration from the depot, at the same indicated speed.
    pairs={(h["speed"],h["gear"],h["rpm100"]) for h in acceleration}
    speeds={p[0] for p in pairs}
    found=[s for s,g,r,_ in states if s in speeds]
    same=[s for s,g,r,_ in states if (s,g,r) in pairs]
    return dict(observed=len(states),same_speed=len(found),same_all=len(same))


def verdict(sample,expected):
    a=sample["accepted"]
    before=sample["before"]
    paid=sample["paid"]
    old=expected["images"]
    start=old["pass0-accepted"]
    idle=all(a[k]==start[k] for k in ("kmh","gear","rpm100","place","field","bars"))
    # The acceptance screenshot was captured between Num+ and the first F8,
    # without a precise tick. The full clock range is kept in the evidence.
    empty=paid["place"]==paid["field"]==old["receipt"]["place"]==old["receipt"]["field"] is None
    clear=(empty and paid["time"]==clock(old["receipt"]["remaining"]*HZ)=="00:00"
           and all(paid["bars"][k]==old["receipt"]["bars"][k]==0 for k in ("estimate","mass","volume")))
    place=all(before[k]==old["before"][k] for k in ("place","field"))
    bars=all(before["bars"][k]==old["before"]["bars"][k] for k in ("estimate","mass","volume"))
    cash=[round((f["cash_micro"]-expected["cash"][k])/10000)
          for f,k in ((a,"load"),(before,"before"),(paid,"paid"))]
    capital=all(frame["bars"][k]==old[label]["bars"][k] for k in ("cash","vehicle")
                for frame,label in ((a,"pass0-accepted"),(before,"before"),(paid,"receipt")))
    return dict(idle=idle,place=place,freight=bars,clear=clear,cash_delta_cents=cash,capital=capital,
                ref25=bool(idle and clear and place and bars),ref26=bool(capital and not any(cash)))


def travel(base,ed,grid,observed,path):
    args=base+grid_args(grid)+["--hud","--fuel","--radars"]
    pilot=invoke(args+["--auto-rescue","--report",path],ed)
    schedule=sum((["--rescue-at",str(c["tick"])] for c in pilot["road_calls"]),[])
    replay=invoke(args+schedule,ed,pilot["commands"])
    for key in ("commands","trajectory","events","standings","race","tick","receipt","hud","balance_micro",
                "road_calls","service_spent_micro","consumed_ul","tickets","fines_micro","radar_zones"):
        require(pilot[key]==replay[key],f"changed replay {key}")
    text=path.read_text("utf-8")
    data=json.loads(text.split('type="application/json">')[1].split("</script>")[0])
    track=pilot["hud_track"]
    require(track==data["hud_track"] and data["hud"]==pilot["hud"] and data["roads"] and
            data["points"][-1][2]==pilot["length_mm"] and data["events"]==pilot["events"]
            and data["tick"]==pilot["tick"] and len(track)>1000 and track[0]["tick"]==0 and
            track[-1]["tick"]==pilot["tick"],"incomplete report")
    rows=[{k:v for k,v in row.items() if k not in ("pose","rivals","progress_mm")} for row in track]
    require(rows==replay["hud_track"] and rows[-1]==pilot["hud"],"different HUD in replay")
    require(data["tickets"]==pilot["tickets"] and data["fines_micro"]==pilot["fines_micro"]
            and pilot["balance_micro"]==pilot["opening_micro"]-pilot["fines_micro"]-
            pilot["service_spent_micro"]+pilot["transaction_micro"],"incomplete road charges")
    times={h["tick"]:h for h in rows}
    require(len(times)==len(track) and all(0<b["tick"]-a["tick"]<=HZ//5 for a,b in zip(rows,rows[1:])),
            "missing frames")
    for tick,rank,_,health,*rivals in pilot["standings"][:-1]:
        h=times[tick]
        o=h["order"]
        require(o["place"]==rank and o["field"]==1+sum(x>=0 for x in rivals)
                and o["integrity_ppb"]==health and h["time"]==clock(pilot["deadline_tick"]-tick),
                "standings out of sync")
    nearest=min((f for f in track if f["order"]),key=lambda f:math.dist(observed["anchor"],f["pose"][:2]))
    mm=round(math.dist(observed["anchor"],nearest["pose"][:2])*1000)
    require(mm<=5000 and nearest["progress_mm"]>pilot["length_mm"]-100000,"missed original approach")
    return dict(track=fingerprint(rows),frames=len(rows),anchor_gap_mm=mm,at=nearest["tick"],
                calls=pilot["road_calls"],service_micro=pilot["service_spent_micro"],
                tickets=pilot["tickets"],fines_micro=pilot["fines_micro"],zones=pilot["radar_zones"],
                warnings=sum(bool(h.get("radar")) for h in rows),
                at_fine=[dict(visible=times[t["tick"]].get("radar",False),
                              balance=times[t["tick"]]["cash_micro"]) for t in pilot["tickets"]],
                before=readings(nearest),paid=readings(pilot["hud"]))


def run(program,tables,stage):
    source=ref.load(HUD)
    races=ref.load(SOURCE)
    files={k:tables/f"{k}.txt" for k in ("vd","evehicles","merchandise")}
    require(digest(files["merchandise"])==races["goods"],"wrong merchandise")
    results={}
    for ed in (PRIMARY,"gog"):
        root=ARCHIVE/ed/stage/"game"
        common=["--data",root,"--goods",files["merchandise"],"--vehicles",files["evehicles"]]
        results[ed]={}
        with TemporaryDirectory() as tmp:
            state=Path(tmp)/"start.rhtc"
            first=launch([program,"--garage",files["vd"],*common,"--owned","63",
                          "--opening-micro","40000000000","--company-save",state])
            require(first["owned"]["slot"]==21 and first["owned"]["price"]==22000,"different truck")
            base=[program,*common,"--company-load",state,"--offer","AUTO_MECCANO","21"]
            km=live(base,"--hud")
            mph=live(base,"--mph")
            require(km[-2]["speed"]>mph[-2]["speed"]>0 and all(
                    all(a[k]==b[k] for k in a if k not in ("speed","unit")) and b["unit"]=="mph"
                    for a,b in zip(km,mph)),"units changed gameplay")
            for series,location in SERIES.items():
                known=races["runs"][ed][series]
                evidence=location/f"pilot-{ed}.json"
                require(digest(evidence)==known["evidence"],"changed control")
                ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(evidence)["inputs"])
                original=source["runs"][ed][series]
                r=travel(base,ed,known["grid"],original,Path(tmp)/f"{series}.html")
                r.update(accepted=readings(km[2]),live=fingerprint([km,mph]),
                         moving=rolling(original["moving"],km[2:-1]))
                r["checks"]=verdict(r,original)
                results[ed][series]=r
    return dict(platform=ref.platform_of(program),program=digest(program),
                inputs=dict(reference=digest(HUD),**{k:digest(f) for k,f in files.items()}),results=results)


def validate(result):
    source=ref.load(HUD)
    require(source["reference"]==digest(SOURCE) and source["hz"]==HZ and source["scales"]==SCALES
            and result["inputs"]["reference"]==digest(HUD),"changed HUD control")
    require(set(result["results"])==set(EDITIONS),"missing installation")
    for ed,runs in result["results"].items():
        require(set(runs)==set(SERIES),"missing run")
        for name,r in runs.items():
            require(r["frames"]>1000 and 0<=r["anchor_gap_mm"]<=5000 and
                    r["checks"]==verdict(r,source["runs"][ed][name]),"invalid result")


def merge(files):
    reports=[ref.load(f) for f in files]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["inputs"]==reports[0]["inputs"] and r["results"]==reports[0]["results"],
                "different HUD results")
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
    parser.add_argument("--strict",action="store_true",help="require Steam REF-25")
    parser.add_argument("--finances",action="store_true",help="also require Steam REF-26")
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
            checks=r["checks"]
            print(ed,name,r["frames"],"REF-25",checks["ref25"],"REF-26",checks["cash_delta_cents"])
            failed |= ed==PRIMARY and ((args.strict and not checks["ref25"]) or
                                       (args.finances and not checks["ref26"]))
    if failed:
        raise SystemExit(2)


if __name__=="__main__":
    main()
