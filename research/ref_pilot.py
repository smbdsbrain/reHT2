"""Reduce independent headless trips and loaded pedal trials without running the port."""
import argparse
import json
import math
from pathlib import Path
import re
import subprocess
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

from ref_freight import identity, controls, crossing, check, read, snapshot
from ref_inputs import digest, require
from reference.instruments import SMALL, digits

ROOT = Path(__file__).resolve().parents[1]
LAB = ROOT/".local/ref0/lab"
EDITIONS = ("gog", "steam")
# Column sums over six by nine pixel HUD cells. Calibrated against the two
# previous trips. Reject unknown glyphs rather than guessing from the price.
COLUMNS = ("794497", "019900", "354464", "244585", "232299",
           "563375", "684374", "115753", "693396", "473486")


def number(pixel, left, top, count, white=False):
    value, padding = "", False
    for i in range(count):
        def ink(x, y):
            rgb = pixel[x, y][:3]
            return min(rgb)>200 if white else max(rgb)<60
        x0 = left+7*i
        sig = "".join(str(sum(ink(x, y) for y in range(top, top+9))) for x in range(x0, x0+6))
        if sig == "000000":
            padding = True
            continue
        require(not padding and sig in COLUMNS, f"unknown digit at {x0},{top}: {sig}")
        value += str(COLUMNS.index(sig))
    require(value, "missing figure")
    return int(value)


def scan(path, edition):
    from PIL import Image
    with Image.open(path/"before.png") as im:
        require(im.size == (800, 600), "wrong display")
        p = im.load()
        maximum = number(p, 135 if edition == "gog" else 133, 240, 4, True)
        def place(x):
            return digits(lambda i, j: max(p[i,j][:3]) < 40, SMALL, (x-450,))
        rank, entrants = place(101), place(138)
        require(rank and entrants and rank <= entrants, "unreadable position")
    with Image.open(path/"receipt.png") as im:
        require(im.size == (800, 600), "wrong receipt")
        p = im.load()
        receipt = dict(damage_pct=number(p,729,258,2), loss=number(p,692,300,4),
                       gross=number(p,692,321,4), total=number(p,692,384,4))
    return dict(receipt_sha256=digest(path/"receipt.png"), before_sha256=digest(path/"before.png"),
                rank=rank, entrants=entrants, rival_arrived=int(rank>1), maximum=maximum, receipt=receipt)


def at(times, values, t):
    for i in range(1,len(times)):
        if times[i-1] <= t <= times[i]:
            a = (t-times[i-1])/(times[i]-times[i-1])
            return values[i-1]*(1-a)+values[i]*a
    raise ValueError("unobserved pedal edge")


def entry_speed(times, positions, edge):
    # Least squares x(t) = a + b*t + c*t^2 on the last 0.6 s before
    # sending Down. A linear fit gives speed midway through the coast.
    data = [(t-edge,x) for t,x in zip(times,positions) if edge-.6<=t<=edge]
    require(len(data)>=12 and data[0][0]<-.5 and data[-1][0]>-.08,
            "insufficient coast samples")
    n = len(data)
    mt = sum(t for t,x in data)/n
    mt2 = sum(t*t for t,x in data)/n
    mx = sum(x for t,x in data)/n
    a = b = c = d = e = 0.
    for t,x in data:
        u,v = t-mt,t*t-mt2
        a += u*u
        b += u*v
        c += v*v
        d += u*(x-mx)
        e += v*(x-mx)
    require(a*c-b*b>0,"singular sample clock")
    return (c*d-b*e)/(a*c-b*b)


def stop(path, edition, initial):
    r = read(path)
    require(r["edition"]==edition and r["snapshot"]==initial["sha256"]
            and r["start"]["kmh"]==r["final"]["kmh"]==0 and r["final"]["remaining"]>0,
            "different brake origin or moving endpoint")
    wait_s=r.get("wait_s",5.)
    require(2<=wait_s<11 and ("attempt" in r or wait_s==5), "unconfirmed F9 load")
    if "attempt" in r:
        require(0<=r["attempt"]<4 and r["start"]["rpm100"]==2,"bad reset after F9")
    cmd = r["commands"]
    require([c[:2] for c in cmd]==[["keydown","Up"],["keyup","Up"],
                                   ["keydown","Down"],["keyup","Down"]], "wrong pedal sequence")
    require(all(0 <= b-a < .2 for _,_,a,b in cmd)
            and all(a[3]<=b[2] for a,b in zip(cmd,cmd[1:])), "bad key clock")
    up, off, down, end = [(a+b)*.5 for _,_,a,b in cmd]
    rows = r["samples"]
    t = [x[0] for x in rows]
    require(len(t)>100 and all(0<b-a<.25 for a,b in zip(t,t[1:]))
            and t[0]<up and t[-1]>end+.15 and abs(off-up-r["duration"])<.1, "bad sampling")
    delta = [math.dist(rows[0][1:3],x[1:3]) for x in rows]
    require(at(t,delta,up)<.03 and abs(delta[-1]-at(t,delta,end))<.08, "unstable rest")
    edges = [round(120*(s-up)) for s in (off,down,end,t[-1])]
    require(0<edges[0]<=edges[1]<edges[2]<edges[3], "bad drive ticks")
    before = at(t,delta,down)
    if r["group"] in ("coast","rolling"):
        gap = .85 if r["group"]=="coast" else 1.1
        require(abs(down-off-gap)<.1,"missing coast interval")
        slope = entry_speed(t,delta,cmd[2][2])
        require(.2<slope<12,"unexpected start speed")
        return dict(group=r["group"], seconds=r["duration"], repeat=r["repeat"],
                    speed_mm_s=round(slope*1000), ticks=edges[2]-edges[1], wait_s=wait_s,
                    brake_m=round(delta[-1]-before,6), sha256=digest(path))
    launch = at(t,delta,up+.9)
    return dict(group=r["group"], seconds=r["duration"], repeat=r["repeat"], edges=edges, wait_s=wait_s,
                launch_m=round(launch,6), down_m=round(before,6), rest_m=round(delta[-1],6),
                sha256=digest(path))


def trials(folder, edition, initial, binaries, blind=None, coast=None, rolling=None):
    require(identity(folder, edition)["binaries"]==binaries, "different brake profile")
    rows = [stop(p,edition,initial) for p in sorted(folder.glob("stop-*.json"))]
    grid = Counter((r["group"],r["seconds"],r["repeat"]) for r in rows)
    series = {"fit":(1.1,1.4,1.55,1.8), "check":(.95,1.25,1.65,2.1)}
    require(len(rows)>=24 and grid==Counter((g,d,i) for g in series for d in series[g]
                                          for i in range(len(rows)//8)), "missing or repeated trials")
    if blind:
        require(identity(blind, edition)["binaries"]==binaries, "different validation profile")
        extra = [stop(p,edition,initial) for p in sorted(blind.glob("stop-*.json"))]
        goal = Counter(("blind",d,i) for d in (1.,1.3,1.5,1.7,1.95,2.) for i in range(3))
        require(Counter((r["group"],r["seconds"],r["repeat"]) for r in extra)==goal,
                "incomplete validation")
        rows.extend(extra)
    data = dict(snapshot=initial["sha256"], kg=round(initial["quantity"]*6), trials=rows)
    for folder,group,lengths in ((coast,"coast",(1.1,1.4,1.55,1.8,2.)),
                                 (rolling,"rolling",(1.,1.3,1.5,1.7,1.95))):
        if not folder:
            continue
        require(identity(folder,edition)["binaries"]==binaries,"different coast profile")
        data[group] = [stop(p,edition,initial) for p in sorted(folder.glob("stop-*.json"))]
        goal = Counter((group,d,i) for d in lengths for i in range(3))
        require(Counter((r["group"],r["seconds"],r["repeat"]) for r in data[group])==goal,
                "incomplete coast series")
    return data


def audit_driver(events, steer):
    """Recompute every nonterminal decision from the recorded observations."""
    checks = count = 0
    held = set()
    retries = Counter()
    expected = hint = None
    clock = -1
    for t,kind,*args in events:
        require(t>=clock,"reversed controller clock")
        clock = t
        if kind=="command":
            require(not held and hint is None and args[0]==f"go {steer.end} 22","unexpected leg")
            hint = steer.locate(*args[1][:2])
        elif kind=="pose":
            if expected is not None:
                require(held==expected, f"decision {count} has different keys")
                checks += 1
            i,x,y,_,h,v,rate,error = args
            require(hint is not None and steer.locate(x,y,hint)==i,"lost trajectory")
            hint = i
            expected, angle = steer.controls(i,x,y,h,v,rate)
            require(abs(error-angle)<1e-8,"different steering target")
            count += 1
        elif kind=="+":
            require(args[0] not in held and expected is not None and args[0] in expected,
                    "extra key")
            held.add(args[0])
        elif kind=="-":
            require(args[0] in held,"unpaired release")
            held.remove(args[0])
        elif kind=="paused":
            require(not held and hint==args[1],"keys held on pause")
            hint = expected = None
        elif kind in ("reload","rescue"):
            i = args[0]
            retries[i//250] += 1
            if kind=="reload":
                steer.caution = (max(0,i-155),i+75,max(7,13-1.5*retries[i//250]))
        else:
            require(kind in ("checkpoint","save","hud"),"unknown controller event")
    require(checks and not held and hint is None,"incomplete control trace")
    return checks


def attempts(path):
    results = []
    for trial in sorted(p for p in path.glob("attempt*") if p.is_dir()):
        arrival = trial/"arrival.json"
        gate = trial/"gate.json"
        save = trial/("paid.pl1" if (trial/"paid.pl1").exists() else "verify.pl1")
        if not arrival.exists() or not save.exists():
            results.append(dict(outcome="interrupted"))
            continue
        log = gate if gate.exists() else arrival
        rows = read(log)
        state = snapshot(save)
        # Keep early deliveries and misses, even if a later attempt succeeded.
        status = "active" if state["count"] else "paid" if gate.exists() else "early"
        zero = next((r["pose"] for r in rows if r["remaining"]==0),None)
        results.append(dict(outcome=status, sha256=digest(log), save=state["sha256"],
                            cash=state["cash"], end=rows[-1]["pose"], first_zero=zero,
                            timer=rows[-1]["remaining"]))
    require(results and results[-1]["outcome"]=="paid" and
            results[-1]["save"]==digest(path/"paid.pl1"),"unlinked receipt")
    return results


def reduce_trip(path, edition, root):
    sys.path.insert(0,str(ROOT/"tests"))
    from reference.steering import Steering, corridor
    profile = identity(path, edition)
    names = ("load","before","idle","paid","again","minus-idle","minus-paid","minus-again")
    saves = {name:snapshot(path/(name+".pl1")) for name in names}
    check(saves)
    route = controls(path)
    events = [json.loads(line) for line in (path/"control").read_text().splitlines()]
    route["decisions"] = audit_driver(events,Steering(corridor(root)))
    counts = Counter(e[1] for e in events)
    keys = Counter(e[2] for e in events if e[1]=="+")
    require(set(keys)=={"Up","Down","Control_L","Left","Right"} and
            len(route["legs"])==counts["reload"]+counts["rescue"]+1, "unexpected pilot inputs")
    route.update(keys=keys, checkpoints=counts["checkpoint"], reloads=counts["reload"],
                 rescues=counts["rescue"], elapsed_s=round(events[-1][0]-events[0][0],3))
    gate = crossing(path/"gate.json")
    require(abs(gate["last_active"]["remaining"]-saves["idle"]["remaining"])<9, "timer mismatch")
    require([x[1] for x in gate["keys"]]==["Up","Down",None], "gate controls")
    return dict(source="king.exe/wine-sim-pilot", edition=edition, inputs=profile["binaries"],
                unchanged=profile["files"], route=route, panel=scan(path, edition), saves=saves,
                gate=gate, attempts=attempts(path))


def validate_lab(folder, ed, mode, trip):
    # Reject interrupted runs, foreign origins, wrong time grids and an
    # unstable endpoint before looking at any prediction of the port.
    require(identity(folder,ed)["binaries"]==trip["inputs"],"different executables")
    grid={"braking":{"fit":(1.1,1.4,1.55,1.8),"check":(.95,1.25,1.65,2.1)},
          "validate":{"blind":(1.,1.3,1.5,1.7,1.95,2.)},
          "coast":{"coast":(1.1,1.4,1.55,1.8,2.)},
          "rolling":{"rolling":(1.,1.3,1.5,1.7,1.95)}}[mode]
    records=[stop(p,ed,trip["saves"]["before"]) for p in sorted(folder.glob("stop-*.json"))]
    require(Counter((r["group"],r["seconds"],r["repeat"]) for r in records)==
            Counter((k,d,i) for k,durations in grid.items() for d in durations for i in range(3)),
            "incomplete brake grid")


def run(stage, label, braking, blind, coast, rolling, jobs=1, retries=0,
        resume=False, captures=None):
    # Both processes use private X servers, profiles and quicksaves.
    import os
    def launch(ed):
        args = ["bash","research/reference/run.sh",ed,stage,"sim"]
        for i in range(retries+1):
            route_id=label if not i else f"{label}retry{i}"
            road=LAB/(ed+"-"+route_id)
            require(resume or not road.exists(),"existing route trace")
            try:
                if not road.exists():
                    subprocess.run(args+[route_id,"--freight","route"], cwd=ROOT, check=True)
                trip=reduce_trip(road,ed,ROOT/".local/ref0"/ed/stage/"game")
                break
            except (subprocess.CalledProcessError,ValueError,OSError) as exc:
                if i==retries or not road.is_dir():
                    raise
                print("Fresh profile required",ed,route_id,str(exc),flush=True)
        env = dict(os.environ, REHT2_BRAKE_FROM=route_id,
                   REHT2_BRAKE_SHA=trip["saves"]["before"]["sha256"])
        def measure(pair):
            name,mode = pair
            for i in range(retries+1):
                current=name if not i else f"{name}retry{i}"
                lab=LAB/(ed+"-"+current)
                require(resume or not lab.exists(),"existing brake series")
                try:
                    if not lab.exists():
                        subprocess.run(args+[current,"--freight",mode,"--reps","3"],
                                       cwd=ROOT,env=env,check=True)
                    if captures is not None:
                        validate_lab(lab,ed,mode,trip)
                    return mode,current
                except (subprocess.CalledProcessError,ValueError,OSError) as exc:
                    if i==retries or not lab.is_dir():
                        raise
                    print("Repeat whole brake series",ed,current,str(exc),flush=True)
        series = ((braking,"braking"),(blind,"validate"),(coast,"coast"),(rolling,"rolling"))
        with ThreadPoolExecutor(jobs) as workers:
            collected=dict(workers.map(measure, (p for p in series if p[0])))
        if captures is not None:
            captures[ed]=collected
        return route_id
    with ThreadPoolExecutor(2) as pool:
        return dict(zip(EDITIONS,pool.map(launch, EDITIONS)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("label", help="unique trip id for both editions")
    parser.add_argument("braking", help="unique braking session id")
    parser.add_argument("--rolling",help="rolling validation at another coast duration")
    parser.add_argument("--coast",help="additional rolling stops with measured entry speed")
    parser.add_argument("--blind", help="additional validation session id, six more durations")
    parser.add_argument("--stage", default="xl", help="staged data for offline driver verification")
    action=parser.add_mutually_exclusive_group()
    action.add_argument("--run", metavar="STAGE", help="also launch the originals in WSL/Linux")
    action.add_argument("--resume", metavar="STAGE", help="reuse verified originals after a failed run")
    parser.add_argument("--jobs", type=int, choices=(1,2), default=1, help="brake labs per edition")
    parser.add_argument("--retries", type=int, choices=(0,1,2,3,4), default=0,
                        help="extra attempts per trip or measurement series after an invalid session")
    parser.add_argument("--earlier-park", action="store_true", help="reduce old fixed-origin trials")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    names = [args.label,args.braking]+[n for n in (args.blind,args.coast,args.rolling) if n]
    require(len(names)==len(set(names)) and all(re.fullmatch("[a-z0-9]+",name) for name in names),
            "distinct alphanumeric labels required")
    stage = args.run or args.resume or args.stage
    require(re.fullmatch("[a-z0-9_-]+",stage), "invalid stage")
    labels = dict.fromkeys(EDITIONS,args.label)
    captures={}
    if args.run or args.resume:
        identifiers=[name+suffix for name in names for suffix in
                     [""]+[f"retry{i+1}" for i in range(args.retries)]]
        require(len(set(identifiers))==len(identifiers),"conflicting retry names")
        require(not args.earlier_park,"new sessions park automatically")
        labels=run(stage,args.label,args.braking,args.blind,args.coast,args.rolling,args.jobs,args.retries,
                   resume=bool(args.resume),captures=captures)
    reports = {}
    for ed in EDITIONS:
        trip = LAB/(ed+"-"+labels[ed])
        r = reduce_trip(trip, ed, ROOT/".local/ref0"/ed/stage/"game")
        park = ROOT/".local/ref0/road"/ed if args.earlier_park else trip
        initial = snapshot(park/"before.pl1")
        require(all(initial[k]==r["saves"]["load"][k] for k in
                    ("source","target","cargo","quantity","rate","metres")), "wrong brake load")
        def lab(mode,default):
            return LAB/(ed+"-"+captures.get(ed,{}).get(mode,default)) if default else None
        r["braking"] = trials(lab("braking",args.braking),ed,initial,r["inputs"],
                              lab("validate",args.blind),lab("coast",args.coast),lab("rolling",args.rolling))
        print(ed, "route", r["route"]["poses"], "poses", r["route"]["reloads"], "reloads",
              "receipt", r["panel"]["receipt"])
        reports[ed] = r
    args.out.mkdir(exist_ok=True, parents=True)
    if args.run or args.resume:
        (args.out/"sessions.json").write_bytes((json.dumps(labels,indent=2)+"\n").encode())
        (args.out/"labs.json").write_bytes((json.dumps(captures,sort_keys=True,indent=2)+"\n").encode())
    for ed, report in reports.items():
        (args.out/f"pilot-{ed}.json").write_bytes((json.dumps(report,indent=1)+"\n").encode())


if __name__ == "__main__":
    main()
