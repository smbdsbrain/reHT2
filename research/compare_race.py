"""Independent F8 start grid, outcome and interval checks for headless freight-v2."""
import argparse
import hashlib
import json
from pathlib import Path
import math
import struct
import subprocess

from compare_orders import (ARCHIVE, EDITIONS, SERIES, SOURCE as ORDERS, TARGETS,
                            digest, inspect, manifests, ref, require, xai)

SOURCE = ref.EVIDENCE/"race-original.json"
DISPATCH = ref.EVIDENCE/"dispatch-original.json"
AWARDS = ref.EVIDENCE/"awards-original.json"
PASSES = ref.EVIDENCE/"passes-original.json"
APPROACH = ref.EVIDENCE/"approach-original.json"
HZ = 120
PRIMARY = "steam"


def observations(folder, archive, run):
    """Only the first active pose and its timestamp will be supplied to the engine."""
    slots = {r["vehicle"]: r["slot"] for r in run["rows"] if r["role"] == "rival"}
    panel, saves = archive["panel"], archive["saves"]
    require(len(slots)+1 == panel["entrants"] == 6, "incorrect field")
    files = [folder/"load.pl1", *sorted(folder.glob("checkpoint*.pl1"),
             key=lambda p: int(p.stem[10:])), folder/"before.pl1"]
    require(len(files) == run["saves"] and 2 < len(files) < 200, "wrong sample count")
    for key in ("load","before","idle","paid"):
        require(digest(folder/f"{key}.pl1") == saves[key]["sha256"], "wrong original branch")
    chain = hashlib.sha256()
    previous = 0
    entrants = {}
    for file in files:
        require(file.stat().st_size <= 7_000_000, "large save")
        raw = file.read_bytes()
        chain.update(hashlib.sha256(raw).digest())
        data = xai(raw)
        lead = inspect(data)
        require(lead["count"] == 1 and lead["source"] == 3 and lead["target"] == 9
                and lead["cargo"] == 26, "wrong player")
        elapsed = round((lead["duration"]-lead["remaining"])*HZ)
        require(previous < elapsed < HZ*7200, "non-monotone contract clock")
        previous = elapsed
        active = {}
        for record in manifests(data, positions=True):
            if (record["cargo"],record["source"],record["target"],record["node"]) != (26,3,9,283):
                continue
            vid = record["vehicle"]
            if vid == 64:
                continue
            require(vid in slots and vid not in active, "unknown or duplicate entrant")
            active[vid] = record["xyz"]
        for vid, xyz in active.items():
            r = entrants.setdefault(vid, dict(vehicle=vid, slot=slots[vid], start=elapsed,
                                             xyz=xyz, first_absent=None))
            require(r["first_absent"] is None, "order reappeared")
            r["last_active"] = elapsed
        for vid, r in entrants.items():
            if vid not in active and r["first_absent"] is None:
                r["first_absent"] = elapsed
    require(chain.hexdigest() == run["chain"] and set(entrants)==set(slots), "archive drift")
    return dict(chain=run["chain"], samples=len(files), evidence=run["reference"],
                rank=panel["rank"], ahead=panel["rival_arrived"],
                net_cents=round((saves["paid"]["cash"]-saves["idle"]["cash"])*100),
                integrity_ppb=round(saves["before"]["integrity"]*1e9),
                grid=list(entrants.values()))


def extract():
    orders = ref.load(ORDERS)
    source = dict(orders=digest(ORDERS), goods=orders["inputs"]["goods"], hz=HZ, runs={})
    for ed in EDITIONS:
        source["runs"][ed] = {}
        for series, location in SERIES.items():
            card = orders["runs"][ed][series]
            path = location/f"pilot-{ed}.json"
            require(digest(path)==card["reference"], "archive changed")
            source["runs"][ed][series] = observations(ARCHIVE/"lab"/f"{ed}-{series}",
                                                       ref.load(path),card)
    return source


def grid_args(grid):
    args = ["--race"]
    for entry in grid:
        args += ["--entrant",str(entry["slot"]),str(entry["start"]),*map(str,entry["xyz"])]
    return args


def interval_delta(tick, sample):
    """A missing order can also mean withdrawal. No synthetic upper bound for right censoring."""
    lo, hi = sample["last_active"], sample["first_absent"]
    if tick <= lo:
        return tick-lo-1
    return tick-hi if hi is not None and tick > hi else 0


def invoke(base, ed, commands=None, code=0):
    args = base+["--pilot" if commands is None else "--player","--trajectory"]
    stdin = None if commands is None else ("\n".join(commands)+"\n").encode()
    p = subprocess.run(args,capture_output=True,input=stdin,timeout=60)
    require(p.returncode == code and not p.stderr, f"freight-v2 failed {p.stderr[:160]}")
    r = json.loads(p.stdout)
    require(r["profile"]=="freight-v2" and r["dataset"]=="e43c1a10ae7e5ac" and
            r["edition"]==EDITIONS[ed][1] and r["contract_mm"]==0 and
            r["race"]["wall_segments"]==(22767 if "--roadworks" in base else 22786 if "--traffic" in base else 5986), "wrong dataset or geometry")
    return r


def dispatch_sample(folder, archived):
    """Count active orders up to the fifth snapshot, independent of NPC slot mapping."""
    files = [folder/"load.pl1", *sorted(folder.glob("checkpoint*.pl1"),
             key=lambda p: int(p.stem[10:])), folder/"before.pl1"]
    require(len(files)==archived["samples"],"missing branch")
    chain = hashlib.sha256()
    points = []
    for path in files:
        require(path.stat().st_size<=7_000_000,"large save")
        raw = path.read_bytes()
        chain.update(hashlib.sha256(raw).digest())
        if len(points)>=5:
            continue
        data = xai(raw)
        lead = inspect(data)
        elapsed = lead["duration"]-lead["remaining"]
        if not points:
            clock = round((lead["clock"]-elapsed)*HZ)
        rows = list(manifests(data))
        require(rows[0]["vehicle"]==64 and rows[0]["cargo"]==26 and rows[0]["node"]==283,
                "unexpected driver")
        same = [r for r in rows[1:] if all(r[key]==rows[0][key]
                for key in ("cargo","source","target","node"))]
        require(len(set(r["vehicle"] for r in same))==len(same),"duplicate participant")
        points.append([round(elapsed*HZ),len(same)])
    require(chain.hexdigest()==archived["chain"] and len(points)==5,"wrong F8 chain")
    return dict(load_tick=clock,points=points)


def extract_dispatch(source):
    archive = ref.load(source)
    return dict(reference=digest(source), hz=HZ,
                runs={ed:{s:dispatch_sample(ARCHIVE/"lab"/f"{ed}-{s}",archive["runs"][ed][s])
                          for s in SERIES} for ed in EDITIONS})


def award_sample(folder, archived, pilot):
    """Infer a winner only when a new licence and an above-rate credit agree."""
    files = [folder/"load.pl1", *sorted(folder.glob("checkpoint*.pl1"),
             key=lambda p: int(p.stem[10:])), folder/"before.pl1"]
    require(len(files)==archived["samples"] and 2<len(files)<200, "missing snapshots")
    chain = hashlib.sha256()
    grid = {entry["vehicle"]:entry for entry in archived["grid"]}
    drivers, previous, transitions = {}, {}, {}
    player = None
    for path in [*files, folder/"paid.pl1"]:
        require(path.stat().st_size<=7_000_000, "large save")
        raw = path.read_bytes()
        paid = path.stem=="paid"
        if paid:
            require(hashlib.sha256(raw).hexdigest()==pilot["saves"]["paid"]["sha256"], "wrong receipt")
        else:
            chain.update(hashlib.sha256(raw).digest())
        data = xai(raw)
        rows = list(manifests(data,accounts=True))
        current = {row["_driver"]:row for row in rows}
        require(len(current)==len(rows), "ambiguous account")
        clock, = struct.unpack_from("<d",data,24)
        require(math.isfinite(clock), "invalid local clock")
        if player is None:
            player = rows[0]["_driver"]
        require(rows[0]["vehicle"]==64 and rows[0]["_driver"]==player and
                not rows[0]["licences"], "unexpected player licence")
        if not paid:
            lead = inspect(data)
            tick = round((lead["duration"]-lead["remaining"])*HZ)
            active = set()
            for row in rows[1:]:
                if (row.get("cargo"),row.get("source"),row.get("target"),row.get("node"))!=(26,3,9,283):
                    continue
                vid = row["vehicle"]
                require(vid in grid and vid not in active and not row["licences"], "wrong race")
                require(drivers.setdefault(vid,row["_driver"])==row["_driver"], "changed driver")
                active.add(vid)
            for vid, entry in grid.items():
                if entry["first_absent"]!=tick:
                    continue
                key = drivers[vid]
                old, after = previous[key], current[key]
                require(vid not in active and old["node"]==283 and after["vehicle"]==vid and
                        len(after["licences"])<=1, "invalid order transition")
                delta = after["cash"]-old["cash"]
                ends = after["licences"]
                left = round((ends[0]-clock)*1000) if ends else 0
                require((left>0)==bool(ends) and bool(ends)==(delta>old["rate"]),
                        "ambiguous licence or credit")
                transitions[vid] = dict(vehicle=vid, tick=tick, rate_cents=round(old["rate"]*100),
                                        change_cents=round(delta*100), remaining_ms=left)
        previous = current
    require(chain.hexdigest()==archived["chain"] and set(grid)==set(drivers) and
            set(transitions)=={v for v,r in grid.items() if r["first_absent"] is not None},
            "archive drift or missing finish")
    winners = [v for v,r in transitions.items() if r["remaining_ms"]]
    require(len(winners)==1, "no unique winner")
    return dict(winner=winners[0],player_licences=0,transitions=list(transitions.values()))


def extract_awards(source):
    archive = ref.load(source)
    runs = {ed:{} for ed in EDITIONS}
    for ed in EDITIONS:
        for series, location in SERIES.items():
            entry = archive["runs"][ed][series]
            evidence = location/f"pilot-{ed}.json"
            require(digest(evidence)==entry["evidence"],"changed pilot")
            runs[ed][series] = award_sample(ARCHIVE/"lab"/f"{ed}-{series}",entry,ref.load(evidence))
    return dict(reference=digest(source),hz=HZ,runs=runs)


def approach_sample(folder, archived):
    """Last eastbound straight before Gorny. X orders the trucks without using our road graph."""
    grid=archived["grid"]
    vehicles={entry["vehicle"] for entry in grid}
    files=[folder/"load.pl1", *sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:])),
           folder/"before.pl1"]
    require(len(vehicles)==len(grid)==5 and len(files)==archived["samples"],"incomplete approach")
    chain=hashlib.sha256()
    points=[]
    for f in files:
        require(f.stat().st_size<=7000000,"file too large")
        raw=f.read_bytes()
        chain.update(hashlib.sha256(raw).digest())
        data=xai(raw)
        lead=inspect(data)
        tick=round((lead["duration"]-lead["remaining"])*HZ)
        members=[]
        for r in manifests(data,positions=True):
            if r["vehicle"] not in vehicles or r.get("cargo")!=26 or (r["source"],r["target"],r["node"])!=(3,9,283):
                continue
            x,y,z=r["xyz"]
            if 2020<x<2290 and 40<y<60:
                members.append([r["vehicle"],round(x*1000)])
        if len(members)<2:
            continue
        members.sort(key=lambda pair:-pair[1])
        require(len(set(v for v,x in members))==len(members) and
                all(a[1]-b[1]>5000 for a,b in zip(members,members[1:])),"ambiguous approach")
        points.append(dict(tick=tick,positions=members))
    require(points and chain.hexdigest()==archived["chain"],"wrong F8 series")
    return points


def extract_approach(source):
    archive=ref.load(source)
    return dict(reference=digest(source),hz=HZ,
                runs={ed:{s:approach_sample(ARCHIVE/"lab"/f"{ed}-{s}",archive["runs"][ed][s])
                          for s in SERIES} for ed in EDITIONS})


def approach_trace(standings,points):
    trace=[]
    for p in points:
        tick=p["tick"]
        lo=max((row for row in standings if row[0]<=tick),default=None)
        hi=min((row for row in standings if row[0]>=tick),default=None)
        require(lo and hi,"missing approach position")
        trace.append([[r[0],*r[4:]] for r in (lo,hi)])
    return trace


def approach_result(trace,original,finish,points,*,record_early_finish=False):
    grid=original["grid"]
    slots={r["vehicle"]:i for i,r in enumerate(grid)}
    require(len(trace)==len(points)>0 and len(slots)==len(grid)==len(finish),"incomplete approach trace")
    orders=[]
    matched=True
    for (lo,hi),point in zip(trace,points):
        expected=[v for v,x in point["positions"]]
        ids=[slots[v] for v in expected]
        require(len(ids)>=2 and len(set(ids))==len(ids) and lo[0]<=point["tick"]<=hi[0] and
                hi[0]-lo[0]<=5*HZ and len(lo)==len(hi)==len(grid)+1,"bad approach samples")
        pair=[]
        for row in (lo,hi):
            if record_early_finish and any(row[0]>=finish[i] for i in ids):
                require(all(grid[i]["start"]<=row[0] and row[1+i]>=0 for i in ids),
                        "invalid approach progress")
                # A parked finisher cannot supply a valid order on approach.
                pair.append(None)
                matched=False
                continue
            require(all(grid[i]["start"]<=row[0]<finish[i] and row[1+i]>=0 for i in ids),
                    "approach outside active race")
            order=sorted(expected,key=lambda v:-row[1+slots[v]])
            if order!=expected or any(row[1+slots[a]]==row[1+slots[b]] for a,b in zip(order,order[1:])):
                matched=False
            pair.append(order)
        orders.append(pair)
    return dict(approach_match=matched,approach_order=orders)


def pass_sample(folder, archived):
    """Use a short eastbound section, independently of any reHT2 route projection."""
    grid = archived["grid"]
    require(len(grid)==5 and grid[2]["start"]<grid[3]["start"]<grid[4]["start"], "wrong late pair")
    pair = [r["vehicle"] for r in grid[-2:]]
    files = [folder/"load.pl1", *sorted(folder.glob("checkpoint*.pl1"),
             key=lambda p: int(p.stem[10:])), folder/"before.pl1"]
    require(len(files)==archived["samples"] and 11<len(files)<200, "missing snapshots")
    chain = hashlib.sha256()
    east = []
    for i, path in enumerate(files):
        require(path.stat().st_size<=7_000_000, "large save")
        raw = path.read_bytes()
        chain.update(hashlib.sha256(raw).digest())
        if not 7<=i<=9:
            continue
        data = xai(raw)
        lead = inspect(data)
        tick = round((lead["duration"]-lead["remaining"])*HZ)
        rows = [r for r in manifests(data,positions=True) if r["vehicle"] in pair and
                (r["cargo"],r["source"],r["target"],r["node"])==(26,3,9,283)]
        coords = {r["vehicle"]:r["xyz"] for r in rows}
        require(len(coords)==len(rows)==2 and all(-2100<x<-600 and -3300<y<-2700
                for x,y,z in coords.values()), "outside observation segment")
        east.append([tick,*[coords[v][0] for v in pair]])
    require(chain.hexdigest()==archived["chain"], "wrong F8 chain")
    require(all(b[0]>a[0] and b[1]>a[1]+100 and b[2]>a[2]+100
                for a,b in zip(east,east[1:])), "not progressing east")
    require(all(abs(a-b)>10 for t,a,b in east[1:]),"uncertain order")
    return dict(pair=pair,points=[[t,round(1000*(b-a))] for t,a,b in east[1:]])


def extract_passes(source):
    archive = ref.load(source)
    return dict(reference=digest(source),hz=HZ,
                runs={ed:{s:pass_sample(ARCHIVE/"lab"/f"{ed}-{s}",archive["runs"][ed][s])
                          for s in SERIES} for ed in EDITIONS})


def pass_trace(standings, sample, first_finish):
    # Both neighbouring samples must support the same order. No interpolation
    # through a crossing, and no use of post-finish progress as a race result.
    gaps = [[row[0],row[-1]-row[-2]] for row in standings if row[0]<first_finish and row[-1]>=0 and row[-2]>=0]
    points = []
    for tick,_ in sample["points"]:
        lo = max((x for x in gaps if x[0]<=tick),default=None)
        hi = min((x for x in gaps if x[0]>=tick),default=None)
        require(lo and hi and hi[0]-lo[0]<=5*HZ, "missing pair position")
        points.append([lo,hi])
    return dict(points=points,first_ahead=next((t for t,d in gaps if d>0),None))


def pass_result(trace, original, sample):
    require(sample["pair"]==[r["vehicle"] for r in original["grid"][-2:]] and
            len(trace["points"])==len(sample["points"])==2, "wrong pass comparison")
    matched = True
    for (lo,hi),(t,dx) in zip(trace["points"],sample["points"]):
        require(lo[0]<=t<=hi[0] and hi[0]-lo[0]<=5*HZ, "bad sampling window")
        matched &= lo[1]*dx>0 and hi[1]*dx>0
    return matched


def count_starts(starts, points):
    return [sum(0 < t <= tick for t in starts) for tick,_ in points]


def dispatch_control(base, ed, sample):
    # The only extra input is the game clock at loading. Stop after 150 seconds.
    args = base+["--race","--world-tick",str(sample["load_tick"]),"--event","cancel@18000"]
    r = invoke(args,ed,code=3)
    require(r["events"][-1]==[18000,"forfeited"],"short dispatch run")
    drivers = r["race"]["rivals"]
    starts = [d["start"] for d in drivers]
    require(all(b[0]>a[0] for a,b in zip(sample["points"],sample["points"][1:])) and
            sample["points"][-1][0]<r["tick"],"bad dispatch samples")
    counts = count_starts(starts,sample["points"])
    for row in r["standings"]:
        require(len(row)==4+len(drivers) and
                all((p>=0)==(0<t<=row[0]) for t,p in zip(starts,row[4:])),"premature departure")
    return dict(load_tick=sample["load_tick"],starts=starts,counts=counts,
                match=counts==[n for _,n in sample["points"]])


def grid_control(base, ed):
    # This branch needs no F8 observations or explicit slots.
    r = invoke(base+["--race"],ed)
    rivals = r["race"]["rivals"]
    slots = [v["slot"] for v in rivals]
    starts = [v["start"] for v in rivals]
    require(len(set(slots))==len(rivals)==5 and 21 not in slots and r["delivered"] and
            starts[:3]==[1]*3 and starts[4]>starts[3]>1 and r["race"]["field"]==6 and
            all(v["finish"] and not v["retired"] for v in rivals),
            "invalid automatic field")
    for flags in (["--race","--hit","10@3"],["--race","--rival-at","4"],
                  ["--race","--world-tick","20","--competitor","19"],["--solo","--world-tick","0"],
                  ["--solo","--race"],["--solo","--competitor","19"],
                  ["--entrant","19","1","0","0","0"],["--race","--entrant","19","1","nan","0","0"]):
        p = subprocess.run(base+flags,capture_output=True,timeout=10)
        require(p.returncode and (b"invalid" in p.stderr or b"incompatible_options" in p.stderr),
                "accepted invalid race control")
    return dict(slots=slots,starts=starts,finish=[v["finish"] for v in rivals],rank=r["race"]["place"])


def wall_control(base, ed):
    clean = invoke(base+["--solo"],ed)
    require(clean["race"]["field"]==1 and clean["race"]["collisions"]==0 and
            clean["delivered"] and not clean["ahead"] and clean["integrity_ppb"]==10**9,
            "unexpected solo result")
    require(clean["race"]["first_delivery"]==dict(driver=0,tick=clean["tick"],licence_until=0,active=0),
            "unexpected solo licence")
    # Change just the controls approaching the right-hand guard rail.
    commands, remaining = ["Num+"], 2800
    for cmd in clean["commands"][1:]:
        ticks, controls = cmd.split(" ",1)
        n = min(int(ticks),remaining)
        commands.append(f"{n} {controls}")
        remaining -= n
        if not remaining:
            break
    require(not remaining, "short pilot trace")
    commands += ["440 Ctrl+Up Right","300 Ctrl+Up Centre","Num-"]
    r = invoke(base+["--solo"],ed,commands,3)
    require(r["race"]["first_delivery"] is None, "awarded after withdrawal")
    hit, = r["race"]["contacts"]
    require(r["race"]["collisions"]==1 and hit["kind"]=="fence" and hit["delta_v"]>2 and
            2800 < hit["tick"] < 3542 and r["events"][-2:]==[[hit["tick"],"damaged"],[3542,"forfeited"]]
            and 0 < r["integrity_ppb"] < 10**9 and not r["delivered"],"bad sustained collision")
    require(abs(hit["impulse_ns"]/6813-hit["delta_v"])<1e-8 and
            abs(r["integrity_ppb"]-round((1-.005*hit["delta_v"])*1e9))<=1, "wrong damage")
    return dict(tick=hit["tick"], point_mm=[round(hit[k]*1000) for k in ("x","y")],
                impulse_ns=round(hit["impulse_ns"]),delta_mm_s=round(hit["delta_v"]*1000),
                integrity_ppb=r["integrity_ppb"],solo_cents=clean["paid_cents"])


def award_result(actual, original, sample):
    field = [64,*[entry["vehicle"] for entry in original["grid"]]]
    times = [actual["tick"],*actual["finish"]]
    require(len(times)==len(field) and min(times)>0, "missing finisher")
    first = times.index(min(times))
    award = actual["first_delivery"]
    require(award and award["driver"]==first and award["tick"]==times[first] and
            award["licence_until"]>times[first] and
            award["active"]==int(award["licence_until"]>=max(times)), "inconsistent winner")
    credits = actual["rival_micro"]
    require(len(credits)+1==len(field), "missing payments")
    for row in sample["transitions"]:
        i = field.index(row["vehicle"])
        require(i>0 and (credits[i-1]>10000*row["rate_cents"]+5000)==(i==first),
                "rival bonus disagrees with licence")
    return dict(winner=field[first],award_match=field[first]==sample["winner"] and
                int(first==0)==sample["player_licences"])


def measured(r, observed):
    race = r["race"]
    grid, rivals = observed["grid"], race["rivals"]
    require(len(grid)==len(rivals)==5 and race["field"]==6 and r["delivered"] and
            r["received_kg"]==r["kg"]==1713 and not r["on_board_kg"] and
            r["balance_micro"]==r["opening_micro"]+r["transaction_micro"]-
            r.get("service_spent_micro",0)-r.get("fines_micro",0), "incomplete delivery")
    finish = []
    for i, (entry, rival) in enumerate(zip(grid,rivals)):
        tick = rival["finish"]
        require((entry["slot"],entry["start"])==(rival["slot"],rival["start"]) and
                0 < entry["start"] < tick <= r["deadline_tick"] and not rival["retired"] and
                rival["progress_m"] > rival["start_m"]+10000, "incomplete rival")
        require(all(f[4+i]==-1 for f in r["standings"] if f[0]<entry["start"]), "early start")
        positions = [f[4+i] for f in r["standings"] if entry["start"]<=f[0]<tick]
        require(len(positions)>100 and all(0<=b-a<200000 for a,b in zip(positions,positions[1:])),
                "discontinuous drive")
        finish.append(tick)
    earlier = [t for t in finish if t < r["tick"]]
    require(race["place"]==1+len(earlier) and bool(r["ahead"])==bool(earlier) and
            race["world_tick"]==max([r["tick"],*finish]) and
            [e[0] for e in r["events"] if e[1]=="rival_arrived"]==([min(earlier)] if earlier else []),
            "rank or premium inconsistent with crossing")
    require(r["standings"][-1][1]==race["place"], "result changed after payment")
    return dict(tick=r["tick"],rank=race["place"],ahead=r["ahead"],net_cents=r["paid_cents"],
                first_delivery=race["first_delivery"],rival_micro=[v["transaction_micro"] for v in rivals],
                integrity_ppb=r["integrity_ppb"],finish=finish,collisions=race["collisions"],
                replay=True,standings_sha256=hashlib.sha256(json.dumps(r["standings"]).encode()).hexdigest())


def verdict(actual, original):
    outcome = all(actual[k]==original[k] for k in ("rank","ahead","net_cents","integrity_ppb"))
    require(len(actual["finish"])==len(original["grid"])==5, "incomplete timings")
    deltas = [interval_delta(t,r) for t,r in zip(actual["finish"],original["grid"])]
    return dict(outcome=outcome,delta_cents=actual["net_cents"]-original["net_cents"],
                interval_delta_ticks=deltas,intervals_ok=deltas.count(0))


def run(program, goods, stage, source, *, steam_only=False):
    reference = ref.load(source)
    require(digest(goods)==reference["goods"] and digest(ORDERS)==reference["orders"]
            and reference["hz"]==HZ, "wrong orders, goods or time profile")
    report = dict(platform=ref.platform_of(program), program=digest(program),
                  reference=digest(source), primary=PRIMARY, results={}, walls={}, automatic={})
    editions = [PRIMARY] if steam_only else [PRIMARY,"gog"]
    dispatch = ref.load(DISPATCH)
    require(dispatch["reference"]==digest(source) and dispatch["hz"]==HZ,"changed dispatch source")
    report["dispatch_reference"] = digest(DISPATCH)
    awards = ref.load(AWARDS)
    require(awards["reference"]==digest(source) and awards["hz"]==HZ,"changed awards source")
    report["awards_reference"] = digest(AWARDS)
    passes = ref.load(PASSES)
    require(passes["reference"]==digest(source) and passes["hz"]==HZ,"changed pass source")
    report["passes_reference"] = digest(PASSES)
    approach=ref.load(APPROACH)
    require(approach["reference"]==digest(source) and approach["hz"]==HZ,"changed approach source")
    report["approach_reference"]=digest(APPROACH)
    for ed in editions:
        root = ARCHIVE/ed/stage/"game"
        base = [program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21"]
        report["automatic"][ed] = grid_control(base,ed)
        report["walls"][ed] = wall_control(base,ed)
        report["results"][ed] = {}
        for series, location in SERIES.items():
            original = reference["runs"][ed][series]
            evidence = location/f"pilot-{ed}.json"
            require(digest(evidence)==original["evidence"],"changed original")
            ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(evidence)["inputs"])
            admission = dispatch_control(base,ed,dispatch["runs"][ed][series])
            args = base+grid_args(original["grid"])
            pilot = invoke(args,ed)
            replay = invoke(args,ed,pilot["commands"])
            for key in ("commands","trajectory","events","standings","race","tick","receipt",
                        "transaction_micro","integrity_ppb","ahead","balance_micro"):
                require(pilot[key]==replay[key],f"replay {key} mismatch")
            actual = measured(pilot,original)
            expected = passes["runs"][ed][series]
            actual["order_trace"] = pass_trace(pilot["standings"],expected,min(actual["finish"][-2:]))
            actual["pass_match"] = pass_result(actual["order_trace"],original,expected)
            points=approach["runs"][ed][series]
            actual["approach_trace"]=approach_trace(pilot["standings"],points)
            actual.update(approach_result(actual["approach_trace"],original,actual["finish"],points))
            prize = award_result(actual,original,awards["runs"][ed][series])
            report["results"][ed][series] = dict(actual,dispatch=admission,**prize,**verdict(actual,original))
    return report


def merge(paths, source):
    reports = [ref.load(path) for path in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS, "wrong platforms")
    reference = ref.load(source)
    passes = ref.load(PASSES)
    awards = ref.load(AWARDS)
    approach=ref.load(APPROACH)
    dispatch = ref.load(DISPATCH)
    for r in reports:
        require(r["approach_reference"]==digest(APPROACH) and approach["reference"]==digest(source)
                and approach["hz"]==HZ,"mixed approach measurements")
        require(r["passes_reference"]==digest(PASSES) and passes["reference"]==digest(source),
                "mixed pass measurements")
        require(r["awards_reference"]==digest(AWARDS) and awards["reference"]==digest(source),
                "mixed award measurements")
        require(r["dispatch_reference"]==digest(DISPATCH) and dispatch["reference"]==digest(source),
                "mixed dispatch measurements")
        require(r["reference"]==digest(source) and r["primary"]==PRIMARY, "mixed observations")
        require(set(r["results"])==set(r["walls"])==set(r["automatic"])==set(EDITIONS), "wrong editions")
        for ed, samples in r["results"].items():
            require(set(samples)==set(SERIES), "missing series")
            for series, actual in samples.items():
                reference_run = reference["runs"][ed][series]
                observed = dispatch["runs"][ed][series]
                scheduled = actual["dispatch"]
                counts = count_starts(scheduled["starts"],observed["points"])
                require(scheduled["load_tick"]==observed["load_tick"] and counts==scheduled["counts"]
                        and scheduled["match"]==(counts==[n for _,n in observed["points"]]),
                        "bad field counts")
                outcome = verdict(actual,reference_run)
                outcome["pass_match"]=pass_result(actual["order_trace"],reference_run,passes["runs"][ed][series])
                outcome.update(approach_result(actual["approach_trace"],reference_run,actual["finish"],
                                               approach["runs"][ed][series]))
                outcome.update(award_result(actual,reference_run,awards["runs"][ed][series]))
                require(actual["replay"] and all(actual[k]==v for k,v in outcome.items()),
                        "wrong computed verdict")
                require(actual==reports[0]["results"][ed][series],f"{ed}/{series} platform mismatch")
        require(r["walls"]==reports[0]["walls"],"collision platform mismatch")
        require(r["automatic"]==reports[0]["automatic"],"grid platform mismatch")
    return dict(reference=digest(source),dispatch_reference=digest(DISPATCH),awards_reference=digest(AWARDS),
                approach_reference=digest(APPROACH),
                passes_reference=digest(PASSES),primary=PRIMARY,programs={r["platform"]:r["program"]
                for r in reports},results=reports[0]["results"],walls=reports[0]["walls"],
                automatic=reports[0]["automatic"])


def accepted(report, *, strict=False, check_intervals=False, check_awards=False, check_passes=False,
             check_approach=False):
    runs = report["results"][PRIMARY]
    return all(runs[s]["outcome"] and runs[s]["dispatch"]["match"] and
               (not (strict or check_intervals) or runs[s]["intervals_ok"]==5) and
               (not (strict or check_awards) or runs[s]["award_match"]) and
               (not (strict or check_approach) or runs[s]["approach_match"]) and
               (not (strict or check_passes) or runs[s]["pass_match"])
               for s in SERIES)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--extract",action="store_true")
    mode.add_argument("--extract-dispatch",action="store_true")
    mode.add_argument("--extract-awards",action="store_true")
    mode.add_argument("--extract-passes",action="store_true")
    mode.add_argument("--extract-approach",action="store_true")
    mode.add_argument("--merge",type=Path,nargs=3)
    parser.add_argument("--goods",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--source",type=Path,default=SOURCE)
    parser.add_argument("--strict",action="store_true",help="require Steam REF-15 through REF-19 and REF-23")
    parser.add_argument("--check-intervals",action="store_true",help="also require Steam REF-16")
    parser.add_argument("--check-awards",action="store_true",help="also require Steam REF-18")
    parser.add_argument("--check-passes",action="store_true",help="also require Steam REF-19")
    parser.add_argument("--check-approach",action="store_true",help="also require Steam REF-23")
    parser.add_argument("--steam-only",action="store_true",help="single-program development check")
    parser.add_argument("--out",type=Path,required=True)
    args = parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.steam_only and not args.program:
        parser.error("--steam-only needs --program")
    extracting = args.extract or args.extract_dispatch or args.extract_awards or args.extract_passes or args.extract_approach
    verifying = args.strict or args.check_intervals or args.check_awards or args.check_passes or args.check_approach
    if extracting and verifying:
        parser.error("acceptance flags need --program or --merge")
    if args.extract:
        report = extract()
    elif args.extract_approach:
        report = extract_approach(args.source)
    elif args.extract_passes:
        report = extract_passes(args.source)
    elif args.extract_awards:
        report = extract_awards(args.source)
    elif args.extract_dispatch:
        report = extract_dispatch(args.source)
    elif args.merge:
        report = merge(args.merge,args.source)
    else:
        require(args.goods,"missing --goods")
        report = run(args.program.resolve(),args.goods,args.stage,args.source,steam_only=args.steam_only)
    args.out.write_bytes((json.dumps(report,indent=1,allow_nan=False)+"\n").encode())
    if not extracting:
        for ed, groups in report["results"].items():
            for series, item in groups.items():
                print(ed,series,"place",item["rank"],"delta cents",item["delta_cents"],
                      "outcome",item["outcome"],"intervals",item["intervals_ok"],"/ 5",
                      "dispatch",item["dispatch"]["match"],"winner",item["winner"],"award",item["award_match"],
                      "pass",item["pass_match"],"approach",item["approach_match"])
        if verifying and not accepted(report,strict=args.strict,check_intervals=args.check_intervals,
                                      check_awards=args.check_awards,check_passes=args.check_passes,
                                      check_approach=args.check_approach):
            return 2
    return 0


if __name__=="__main__":
    raise SystemExit(main())
