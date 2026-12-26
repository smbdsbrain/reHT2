"""RIVAL-07. Separate the two contributions to an early or late encounter."""
import argparse
import json
from pathlib import Path

from compare_activity import (ARCHIVE, EDITIONS, HZ, SERIES, SOURCE, TARGETS, autonomous,
                              digest, ref, require)
from compare_navigation import CONTROL as ROADS, PLAYER
from compare_race import grid_args, invoke, measured
from compare_radio import fingerprint

DRIVE=ref.EVIDENCE/"activity-reht2.json"
# Before the divided highway the original participants are on a common
# approach. Do not mix in the 3.3 km change of direction at the fork.
MIN_REMAINING_MM=8800000


def window(rows):
    end=next(t for t,v,d,*_ in rows if v==PLAYER and d<MIN_REMAINING_MM)
    return [r for r in rows if r[0]<end]


def readings(capture,rows,grid):
    ids={r["vehicle"]:i for i,r in enumerate(grid)}
    out=[]
    for tick,vid,*_ in rows:
        require(capture.get(tick) is not None,"missing replay frame")
        length,snap=capture[tick]
        if vid==PLAYER:
            progress=snap["progress_mm"]
            car=snap
        else:
            index=ids[vid]
            car=snap["race"]["rivals"][index]
            require(car["slot"]==grid[index]["slot"] and car["start"]==grid[index]["start"]
                    and car["start"]<=tick and not car["finish"] and not car["retired"]
                    and "reentry" not in car,"unavailable before fork")
            progress=round(1000*car["progress_m"])
        out.append([tick,vid,length-progress,round(1000*car["speed_m_s"]),car["gear"]])
    return out


def describe(rows,points):
    require(len(rows)==len(points)>0,"missing early observations")
    last={}
    lead={}
    by_driver={}
    pairs=[]
    for row,(tick,vid,native,speed,gear) in zip(rows,points):
        require(row[:2]==[tick,vid] and native>0 and 0<=speed<100000 and 0<=gear<=32,
                "changed actor, time or telemetry")
        observed=row[2]
        if vid in last:
            t,prev,earlier=last[vid]
            require(tick>t and native<=prev and observed<=earlier,"non-monotone approach")
        last[vid]=tick,native,observed
        # Positive means the native driver has covered more of the road.
        advance=observed-native
        track=by_driver.setdefault(vid,[])
        track.append((tick,advance))
        if vid==PLAYER:
            lead[tick]=(observed,native)
        else:
            player,sim=lead[tick]
            gap=player-observed
            predicted=sim-native
            if (gap>0)!=(predicted>0):
                pairs.append([tick,vid,gap,predicted,player-sim,advance])
    require(len(by_driver)==6 and len(lead)>=3,"short approach")
    extremes=[]
    for vid,track in sorted(by_driver.items()):
        t,delta=max(track,key=lambda r:abs(r[1]))
        extremes.append([vid,t,delta])
    return dict(frames=len(lead),peak=extremes,reversed=pairs)


def cruise(seed):
    # First generated car in Delivery::create, mm/s. Select two controls
    # by initial traffic speed before evaluating any race result.
    state=(1664525*seed+1013904223)&0xffffffff
    return 9000+(state>>16)%2001


def seeds():
    return (42,min(range(400),key=cruise),max(range(400),key=cruise))


def checkpoints(rows):
    return [(t,d) for t,v,d,*_ in rows if v==PLAYER and 10900000<=d<=13600000]


def flow(base,ed,entry,rows,seed):
    args=base+grid_args(entry["grid"])+["--fuel","--radars","--seed",str(seed)]
    taps=checkpoints(rows)
    for i,(t,_) in enumerate(taps):
        args+=["--cb",("toggle" if not i else "scan")+"@"+str(t)]
    pilot=invoke(args+["--auto-rescue"],ed)
    trace=measured(pilot,entry)
    require(not trace["collisions"] and not pilot["cb_pending"],"uncontrolled traffic trial")
    speeds=cruise(seed)
    samples=[]
    for tick,remaining in taps:
        # Use the nearest regular 10 Hz point, not the radio position, for
        # along-road distance. Keep both clocks and the signed time error.
        frame=min(pilot["trajectory"],key=lambda r:abs(tick-r[0]))
        when,progress=frame[:2]
        part=pilot["length_mm"]//100
        expected=round(part*8+when*speeds/HZ)
        if expected>=part*30:
            expected=None
        signals=[s[2] for event in pilot["cb"] if event["tick"]==tick
                 for s in event["stations"] if s[:2]==["driver",129]]
        require(len(signals)<=1,"duplicate signal")
        samples.append([tick,when,progress,expected,signals[0] if signals else None])
    return dict(seed=seed,cruise_mm_s=speeds,length_mm=pilot["length_mm"],samples=samples,
                controls=fingerprint(pilot["commands"]),race=trace)


def check_flow(trials,rows,reference):
    require([r["seed"] for r in trials]==list(seeds()),"wrong traffic controls")
    require(trials[0]["race"]==reference["race"] and trials[0]["controls"]==reference["controls"],
            "radio observation changed the reference race")
    for trial in trials:
        v=cruise(trial["seed"])
        part=trial["length_mm"]//100
        require(v==trial["cruise_mm_s"] and trial["length_mm"]==trials[0]["length_mm"]
                and not trial["race"]["collisions"] and
                [t[0] for t in trial["samples"]]==[t for t,_ in checkpoints(rows)],"different traffic")
        for t,when,progress,expected,signal in trial["samples"]:
            location=round(part*8+when*v/HZ)
            require(abs(t-when)<=6 and when%12==0 and 0<progress<trial["length_mm"]
                    and expected==(location if location<part*30 else None),"invalid longitudinal probe")
            if signal is not None:
                require(expected is not None and 0<=signal<=100000 and
                        abs(abs(expected-progress)-signal)<=8000,"unexpected radio geometry")


def run(program,goods,stage):
    known=ref.load(DRIVE)
    platform=ref.platform_of(program)
    require(known["programs"][platform]==digest(program),"different activity build")
    origin=ref.load(SOURCE)
    require(digest(goods)==origin["goods"],"wrong table")
    roads=ref.load(ROADS)
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        base=[program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21"]
        groups=results[ed]={}
        for name,location in SERIES.items():
            entry=origin["runs"][ed][name]
            path=location/f"pilot-{ed}.json"
            require(digest(path)==entry["evidence"],"changed archive")
            ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(path)["inputs"])
            rows=window(roads["runs"][ed][name]["rows"])
            capture={row[0]:None for row in rows}
            drive=autonomous(base,ed,entry,capture=capture)
            require(drive==known["results"][ed][name]["drive"],"wrong activity replay")
            points=readings(capture,rows,entry["grid"])
            traffic=[flow(base,ed,entry,rows,seed) for seed in seeds()]
            groups[name]=dict(points=points,summary=describe(rows,points),traffic=traffic)
    return dict(program=digest(program),platform=platform,activity=digest(DRIVE),
                reference=digest(ROADS),results=results)


def validate(report):
    known=ref.load(DRIVE)
    programs=known["programs"]
    require(report["programs"]==programs and set(programs)==TARGETS if "programs" in report else
            report["program"]==programs[report["platform"]],"wrong build")
    roads=ref.load(ROADS)
    require(report["activity"]==digest(DRIVE) and report["reference"]==digest(ROADS) and
            roads["reference"]==digest(SOURCE) and roads["hz"]==HZ,"changed references")
    require(set(report["results"])==set(EDITIONS),"missing edition")
    for ed,groups in report["results"].items():
        require(set(groups)==set(SERIES),"missing run")
        for name,row in groups.items():
            rows=window(roads["runs"][ed][name]["rows"])
            require(describe(rows,row["points"])==row["summary"],"different summary")
            check_flow(row["traffic"],rows,known["results"][ed][name]["drive"])


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"different simulation")
    return dict(programs={r["platform"]:r["program"] for r in reports},reference=digest(ROADS),
                activity=digest(DRIVE),results=reports[0]["results"])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",nargs=3,type=Path)
    mode.add_argument("--audit",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--goods",type=Path)
    parser.add_argument("--out",type=Path)
    args=parser.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"bad stage or output mode")
    if args.program:
        require(args.goods,"missing table")
        report=run(args.program.resolve(),args.goods,args.stage)
    else:
        report=ref.load(args.audit) if args.audit else merge(args.merge)
    validate(report)
    if args.out:
        args.out.write_bytes((json.dumps(report,allow_nan=False,separators=(",",":"))+"\n").encode())
    for ed,groups in report["results"].items():
        for name,row in groups.items():
            d=row["summary"]
            print(ed,name,d["frames"],"player peak",d["peak"][0],"reversed",len(d["reversed"]))


if __name__=="__main__":
    main()
