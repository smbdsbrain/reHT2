"""Reduce archived F8 manifests and exercise freight-v1 without launching the game."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess

import ref_compare as ref
from check_delivery import EDITIONS
from coverage_inventory import way
from ref_inputs import digest, require
from reference.waybill import xai, inspect

ARCHIVE = ref.ROOT/".local/ref0"
SOURCE = ref.EVIDENCE/"orders-original.json"
SERIES = {"wave14route": ref.EVIDENCE/"wheel", "ai02": ref.EVIDENCE}
TARGETS = {"win32", "win64", "linux64"}


def manifests(data, *, positions=False, accounts=False, parking=False, routing=False, standing=False, firms=False):
    """Walk aligned PLRS children. Never scan for a magic byte pattern inside a payload."""
    def end(p, tag, parent):
        require(p+8 <= parent and data[p:p+4] == tag, f"missing {tag}")
        stop = p+8+struct.unpack_from("<I", data, p+4)[0]
        require(stop <= parent, f"truncated {tag}")
        return stop

    require(end(0, b"TOTL", len(data)) == len(data), "XAI tail")
    start = end(8, b"GLBL", len(data))+3
    stop = end(start, b"PLRS", len(data))
    p = start+8
    while p < stop:
        tail = end(p, b"PLYR", stop)
        label = data.index(b"\0", p+8, tail)
        require(label-p <= 72, "long player name")
        require(end(label+1, b"PLYD", tail) == tail, "PLYD tail")
        v = label+9
        limit = end(v, b"PVEH", tail)
        require(limit-v in (260, 380), "unsupported vehicle record")
        count, = struct.unpack_from("<I", data, v+252)
        require(limit == v+260+120*count, "unsupported order list")
        vehicle, = struct.unpack_from("<I", data, v+8)
        result = dict(vehicle=vehicle)
        if count:
            row = v+256
            cargo, target, origin, _, node = struct.unpack_from("<5I", data, row)
            quantity, rate = struct.unpack_from("<2d", data, row+44)
            duration, kind, metres = struct.unpack_from("<dId", data, row+84)
            require(kind == 1 and all(math.isfinite(x) and x > 0
                    for x in (quantity, rate, metres, duration)), "unsupported order")
            result = dict(vehicle=vehicle, cargo=cargo, source=origin, target=target, node=node,
                          quantity=quantity, rate=rate, duration=duration, metres=metres)
        # A semitrailer has its own record *before* DSST. Older observations
        # deliberately use only the subset with DSST immediately after PVEH.
        if firms and data[limit:limit+4]==b"SVEH":
            next_part=end(limit,b"SVEH",tail)
            require(next_part>=limit+12,"short SVEH")
            result["trailer"]=struct.unpack_from("<I",data,limit+8)[0]
            limit=next_part
        account = (accounts or parking or firms) and data[limit:limit+4] != b"SVEH"
        if (count and (positions or routing or standing)) or account:
            block = end(limit, b"DSST", tail)
            stop_state = end(block, b"SBLK", tail)
            label_at = end(block+88, b"GILT", stop_state)+1
            require(label_at+4 <= stop_state, "short driver label")
            size, = struct.unpack_from("<I", data, label_at)
            pos = label_at+4+size
            require(1 <= size <= 72 and pos+72 <= stop_state and not data[pos-1],
                    "invalid driver label")
            if firms:
                require(stop_state-pos>=126+70,"truncated standings")
                result["kind"],_,result["activity"]=struct.unpack_from("<3I",data,block+8)
                result["serial"]=struct.unpack_from("<I",data,block+60)[0]
                result["share"]=struct.unpack_from("<d",data,stop_state-70)[0]
                require(0<=result["share"]<=1,"bad saved share")
            if standing and (count or parking):
                result["_standing"]=memoryview(data)[pos:stop_state]
                result["_flags"],=struct.unpack_from("<I",data,block+12)
            if standing and parking:
                result["_destinations"]=memoryview(data)[limit:block]
                result["_serial"],=struct.unpack_from("<I",data,block+60)
            if routing and count:
                require(pos+90 <= stop_state,"short road state")
                # Return bounded slices only to the route-specific reader.
                result["_routing"]=(data[limit:block],data[block+32:block+48],data[pos+81:pos+90])
            if positions:
                xyz = struct.unpack_from("<3d", data, pos+48)
                require(all(abs(x)<1e6 for x in xyz), "invalid pose")
                result["xyz"] = xyz
            if parking:
                role, flags, activity, until, _, anchor = struct.unpack_from("<3Id2I",data,block+8)
                require(math.isfinite(until), "invalid driver timer")
                result.update(kind=role, flags=flags, activity=activity, until=until, anchor=anchor)
            if account and accounts:
                # The private key is only used to join records in memory. Vehicle
                # variants may be shared by several unrelated drivers.
                require(pos+126<=stop_state, "short driver state")
                n, = struct.unpack_from("<I", data, pos+98)
                base = pos+122+10*n
                require(base+4<=stop_state, "bad marker list")
                k, = struct.unpack_from("<I", data, base)
                require(k<=1024 and base+4+8*k<=stop_state, "bad licence list")
                times = struct.unpack_from(f"<{k}d", data, base+4)
                cash, = struct.unpack_from("<d", data, block+80)
                require(math.isfinite(cash) and all(math.isfinite(t) for t in times), "bad account")
                result.update(_driver=data[p+8:label], cash=cash, licences=times)
        if count or account:
            yield result
        p = (tail+3) & ~3
        require(p <= stop and not any(data[tail:p]), "bad player padding")
    require(p == stop, "bad PLRS length")


def series_orders(folder, evidence, vehicles, slots, products, nodes):
    checkpoints = sorted(folder.glob("checkpoint*.pl1"), key=lambda f:int(f.stem[10:]))
    files = [folder/"load.pl1", *checkpoints, folder/"before.pl1"]
    require(checkpoints and len(files) < 200, "missing or excessive checkpoints")
    hashes = hashlib.sha256()
    rows = {}
    observations = 0
    damage_changes = []
    previous = None
    for f in files:
        require(f.stat().st_size <= 7_000_000, "large save")
        raw = f.read_bytes()
        sha = hashlib.sha256(raw).digest()
        if f.stem in ("load","before"):
            require(sha.hex() == evidence["saves"][f.stem]["sha256"], "wrong original series")
        hashes.update(sha)
        data = xai(raw)
        lead = inspect(data)
        require(lead["count"] == 1 and lead["cargo"] == 26 and
                (lead["source"], lead["target"]) == (3,9), "wrong lead order")
        sample = dict(point=f.stem, elapsed=lead["duration"]-lead["remaining"],
                      integrity=lead["integrity"])
        if previous and sample["integrity"]!=previous["integrity"]:
            damage_changes.append([previous,sample])
        previous = sample
        group = list(manifests(data))
        require(group and group[0]["vehicle"] == 64 and group[0]["quantity"] == lead["quantity"]
                and group[0]["rate"] == lead["rate"], "unexpected driver")
        for index, row in enumerate(group):
            # Identify a shared job from its endpoints, source node and product,
            # without consulting the two measured quantities or either rate.
            shared = all(row[k] == group[0][k] for k in ("cargo","node","source","target"))
            row["role"] = "player" if not index else "rival" if shared else "other"
            row["slot"] = slots[vehicles[row["vehicle"]]["name"].lower()]
            row["key"] = products[row["cargo"]]["id"]
            tag = nodes[row["node"]]
            require(len(tag)==15 and tag.startswith(f'node_store_{row["source"]:02d}') and
                    tag[-2:].isdigit(), "wrong WAY order")
            row["depot"] = tag[-4:]
            identity = tuple(row[k] for k in ("role","vehicle","cargo","source","target","node"))
            require(rows.setdefault(identity,row) == row, "different order terms within run")
            observations += 1
    return dict(saves=len(files), observations=observations, chain=hashes.hexdigest(),
                damage_changes=damage_changes, rows=list(rows.values()))


def extract(kb, stage):
    vehicles = ref.load(kb/"evehicles.json")
    products = ref.load(kb/"cargo.json")
    require(len(vehicles) == 158 and len(products) == 107, "unknown index layout")
    sources = {"goods": digest(kb/"sch_decoded/merchandise.txt"),
               "vehicles":digest(kb/"evehicles.json"), "cargo":digest(kb/"cargo.json")}
    runs = {}
    for ed in EDITIONS:
        runs[ed] = {}
        root = ARCHIVE/ed/stage/"game"
        tech = (root/"vehicle.tech").read_bytes()
        require(len(tech) == 224205 and struct.unpack_from("<I",tech,25)[0] == 43, "TECH layout")
        slots = {tech[57+i*2416+2342:57+i*2416+2372].split(b"\0")[0].decode("ascii").lower():i
                 for i in range(43)}
        require(len(slots) == 43, "ambiguous TECH")
        ways = sorted((root/"ENV").iterdir(),key=lambda p:p.name.lower())
        nodes = [node for f in ways if f.suffix.lower()==".way"
                 for _,_,names in way(f) for node in names]
        require(len(nodes)==762,"wrong WAY catalogue")
        for series, location in SERIES.items():
            path = location/f"pilot-{ed}.json"
            evidence = ref.load(path)
            require(evidence["edition"]==ed and evidence["source"]=="king.exe/wine-sim-pilot",
                    "unexpected evidence")
            ref.identify({name:digest(root/name) for name in ref.DATA},evidence["inputs"])
            record = series_orders(ARCHIVE/"lab"/f"{ed}-{series}",evidence,vehicles,slots,products,nodes)
            for row in record["rows"]:
                product = products[row["cargo"]]
                limit, _, height, area = struct.unpack_from("<4f",tech,57+2416*row["slot"]+272)
                # Cross-check actual F8 quantity using the independent inventory.
                # Field names here follow cargo.json, whose units are misleading.
                row["derived_kg"] = row["quantity"]*product["count"]
                row["derived_m3"] = row["quantity"]*product["unit_weight_t"]
                row["mass_fill"] = row["derived_kg"]/limit
                row["volume_fill"] = row["derived_m3"]/(height*area)
            runs[ed][series] = dict(record, reference=digest(path))
    return dict(source="F8/XAI/PLRS/PLYR/PLYD/PVEH", inputs=sources, runs=runs)


def validate_terms(row, card, party):
    require((card["from"], card["to"], card["cargo"], card["cargo_id"]) ==
            (row["depot"], f'{row["target"]:02d}00', row["key"], row["cargo"]),
            "wrong endpoints or cargo")
    require((party["slot"] if row["role"]=="rival" else party["truck"]) == row["slot"], "wrong slot")
    require(abs(party["kg_exact"]-row["derived_kg"])<1e-7,"wrong mass")
    if row["role"]!="rival":
        limit = "mass" if row["mass_fill"]>=row["volume_fill"] else "volume"
        require(card["limit"]==limit and abs(row["derived_m3"]*1000-card["volume_l"])<1e-6,
                "wrong volume or limit")
    error = {"quantity":abs(row["quantity"]-party["quantity"]),
             "rate":abs(row["rate"]-party["rate"]),
             "metres":abs(row["metres"]-card["priced_m"]),
             "seconds":abs(row["duration"]-card["duration_s"])}
    require(error["quantity"] < 1e-8 and max(error.values()) < 1e-6,
            f'{row["depot"]} {row["key"]} {row["role"]} {error}')
    return error


def invoke(args, ed, code=0):
    p = subprocess.run(args,capture_output=True,timeout=30)
    require(p.returncode == code and not p.stderr, f"freight-v1 failed {p.stderr[:120]}")
    r = json.loads(p.stdout)
    require(r["profile"]=="freight-v1" and r["goods_count"]==107 and r["contract_mm"]==0 and
            r["dataset"]=="e43c1a10ae7e5ac" and r["edition"]==EDITIONS[ed][1], "wrong profile")
    return r


def trip(args, ed, evidence, lead):
    from compare_freight import play_again
    saves = evidence["saves"]
    panel = evidence["panel"]
    require(panel["rival_arrived"]==1 and saves["load"]["cash"]==40000, "unexpected contract")
    # Timing is synthetic. Test the order after an earlier finish, not a rival's AI.
    drive = args+["--pilot","--trajectory","--rival-at","1200"]
    paid = invoke(drive,ed)
    validate_terms(lead,paid,paid)
    require(paid["kg"]==paid["received_kg"]==1713 and paid["on_board_kg"]==0 and
            paid["integrity_ppb"]==1000000000 and paid["delivered"] and paid["ahead"]==1 and
            paid["maximum"]==panel["maximum"] and paid["receipt"]["gross"]==panel["receipt"]["gross"]
            and paid["balance_micro"]==paid["opening_micro"]+paid["transaction_micro"], "bad trip")
    replay = play_again(drive,paid,False)
    actual = round((saves["paid"]["cash"]-saves["idle"]["cash"])*100)
    if saves["before"]["integrity"]==1:
        require(paid["paid_cents"]==actual and paid["receipt"]==panel["receipt"], "intact receipt")
    drop = invoke(args+["--pilot","--event","cancel@600"],ed,3)
    loss = round((saves["minus-paid"]["cash"]-saves["minus-idle"]["cash"])*100)
    require(drop["events"][-1]==[600,"forfeited"] and drop["paid_cents"]==loss and
            not drop["received_kg"] and not drop["on_board_kg"] and not drop["delivered"], "bad forfeit")
    # Same keys, no measured final state. Report the difference even for an
    # archive whose collisions cannot yet be produced from road geometry.
    return dict(tick=paid["tick"], replay=replay, net_cents=paid["paid_cents"],
                observed_cents=actual, delta_cents=paid["paid_cents"]-actual,
                original_integrity=saves["before"]["integrity"], drop_cents=loss)


def event_controls(base, ed):
    # Synthetic world inputs after loading, independent of the F8 comparisons.
    args = base+["--offer","AUTO_MECCANO","21","--opening-micro","0","--player",
                 "--hit","20@2","--hit","20@3","--rival-at","3"]
    p = subprocess.run(args,input=b"Num+\n1 Release Centre\n1 Release Centre\nNum-\n",
                       capture_output=True,timeout=15)
    require(p.returncode==3 and not p.stderr,"feedback failed")
    *frames, final = map(json.loads,p.stdout.splitlines())
    require([f["tick"] for f in frames]==[0,1,2,3] and
            [f["integrity"] for f in frames]==[1,1,.9,.81] and
            [f["ahead"] for f in frames]==[0,0,0,1] and
            frames[1]["quote_cents"]>frames[2]["quote_cents"]>frames[3]["quote_cents"] and
            final["balance_cents"]==final["paid_cents"]==-446999 and
            final["events"][-1]==[4,"forfeited"],"live forecast, damage or debt")
    lost = invoke(base+["--offer","AUTO_MECCANO","21","--hit","200@2"],ed,3)
    require(lost["events"][-1]==[2,"lost"] and lost["paid_cents"]==-446999 and
            not lost["on_board_kg"] and not lost["received_kg"],"lost cargo")


def compare(program, goods, stage, ed, records, *, cards_only=False):
    require(set(records)==set(SERIES), "missing reference group")
    root = ARCHIVE/ed/stage/"game"
    base = [program,"--data",root,"--goods",goods]
    if not cards_only:
        event_controls(base,ed)
    groups = {}
    for series, run in records.items():
        path = SERIES[series]/f"pilot-{ed}.json"
        require(digest(path)==run["reference"], "archive changed")
        evidence = ref.load(path)
        ref.identify({k:digest(root/k) for k in ref.DATA},evidence["inputs"])
        rows = run["rows"]
        lead = rows[0]
        rivals = [row for row in rows if row["role"]=="rival"]
        require(lead["role"]=="player" and lead["slot"]==21 and lead["key"]=="AUTO_MECCANO" and
                len(rivals)+1==evidence["panel"]["entrants"]==6 and
                sum(r["role"]=="player" for r in rows)==1, "wrong party")
        require({r["slot"] for r in rivals} & {r["slot"] for r in rows if r["role"]=="other"},
                "missing ordinary driver on a competing model")
        results = []
        errors = []
        for row in rows:
            if row["role"]=="rival":
                continue
            args = base+["--from",row["depot"],"--to",f'{row["target"]:02d}00',
                         "--offer",row["key"],str(row["slot"])]
            if row is lead:
                for other in rivals:
                    args.extend(["--competitor",str(other["slot"])])
                drive = args
            card = invoke(args+["--plan"],ed)
            require(card["status"]=="planned" and card["limit"] in ("mass","volume"), "bad quote")
            errors.append(validate_terms(row,card,card))
            results.append([row["slot"],row["key"],card["limit"],round(card["quantity"],9),
                            round(card["rate"],6),round(card["priced_m"],6),round(card["duration_s"],6)])
            if row is lead:
                require(card["maximum"]==evidence["panel"]["maximum"] and
                        round(card["volume_l"]/1000,2)==45.67 and card["fragility_pct"]==25
                        and round(card["kg_exact"]/1000,2)==1.71 and len(card["competitors"])==len(rivals),
                        "warehouse card")
                for rival, party in zip(rivals,card["competitors"]):
                    errors.append(validate_terms(rival,card,party))
                    results.append([rival["slot"],rival["key"],"rival",round(party["quantity"],9),
                                    round(party["rate"],6),round(card["priced_m"],6),round(card["duration_s"],6)])
        require(len(results)==len(rows) and {"mass","volume","rival"}=={r[2] for r in results},
                "incomplete manifest")
        groups[series] = dict(terms=results, trip=None if cards_only else trip(drive,ed,evidence,lead),
                              max_error={k:max(e[k] for e in errors) for k in errors[0]})
    zil = [r for s in records.values() for r in s["rows"] if r["slot"]==21 and r["role"]!="rival"]
    require(any(r["volume_fill"]>.84 and r["mass_fill"]<.3 for r in zil) and
            any(r["mass_fill"]>.84 and r["volume_fill"]<.3 for r in zil), "no density control")
    for key,slot,reason in (("ABSENT","21",b"unknown_product"),("AUTO_MECCANO","2",b"unsupported_load"),
                            ("AUTO_MECCANO","26",b"unsupported_load")):
        p = subprocess.run(base+["--offer",key,slot,"--plan"],capture_output=True,timeout=30)
        require(p.returncode==2 and reason in p.stderr and not p.stdout, "accepted invalid offer")
    return groups


def merge(paths, source):
    reports = [ref.load(path) for path in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS, "three different builds required")
    results = reports[0]["results"]
    require(set(results)==set(EDITIONS) and all(set(g)==set(SERIES) for g in results.values()),
            "incomplete reports")
    observed = ref.load(source)["runs"]
    for report in reports:
        require(set(report["results"])==set(EDITIONS) and
                all(set(g)==set(SERIES) for g in report["results"].values()),"missing platform series")
        require(report["reference"]==digest(source), "mixed observations")
        for ed,groups in report["results"].items():
            for series,record in groups.items():
                require(len(record["terms"])==len(observed[ed][series]["rows"]), "missing orders")
                require(record.get("trip") and "delta_cents" in record["trip"],"missing delivery")
                require(set(record["max_error"])=={"rate","metres","quantity","seconds"} and
                        all(math.isfinite(x) and x>=0 for x in record["max_error"].values()), "invalid errors")
                require(max(record["max_error"].values())<1e-6 and
                        record["max_error"]["quantity"]<1e-8,"error budget exceeded")
                for field in ("terms","trip"):
                    require(record[field]==results[ed][series][field],f"platform mismatch {ed} {series} {field}")
    return dict(reference=digest(source), binaries={r["platform"]:r["program"] for r in reports},
                results=results, max_error={k:max(run["max_error"][k] for r in reports
                    for groups in r["results"].values() for run in groups.values())
                    for k in ("rate","quantity","metres","seconds")})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--extract",type=Path,help="user's game_kb/data directory")
    mode.add_argument("--merge",type=Path,nargs=3)
    parser.add_argument("--goods",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--source",type=Path,default=SOURCE)
    parser.add_argument("--cards-only",action="store_true",help="skip all driving, compare terms only")
    parser.add_argument("--strict",action="store_true",help="exit 2 on any net payment difference")
    parser.add_argument("--out",type=Path,required=True)
    args = parser.parse_args()
    require(args.stage.isalnum(),"invalid stage")
    if args.cards_only and (not args.program or args.strict) or (args.strict and args.extract):
        parser.error("--cards-only needs --program, --strict needs a full comparison")
    if args.extract:
        report = extract(args.extract,args.stage)
    elif args.merge:
        report = merge(args.merge,args.source)
        print(report["max_error"])
    else:
        source = ref.load(args.source)
        require(args.goods and digest(args.goods)==source["inputs"]["goods"],"wrong merchandise table")
        program = args.program.resolve()
        platform = ref.platform_of(program)
        report = dict(platform=platform,program=digest(program),reference=digest(args.source),results={})
        for ed in EDITIONS:
            result = compare(program,args.goods,args.stage,ed,source["runs"][ed],cards_only=args.cards_only)
            report["results"][ed]=result
            print(platform,ed,sum(len(v["terms"]) for v in result.values()),"orders")
            if not args.cards_only:
                print([v["trip"]["delta_cents"] for v in result.values()],"net differences in cents")
    args.out.write_bytes((json.dumps(report,indent=1)+"\n").encode())
    if args.strict and any(r["trip"]["delta_cents"] for g in report["results"].values() for r in g.values()):
        print("Net payment differs from the original. See the saved report.")
        return 2
    return 0


if __name__=="__main__":
    raise SystemExit(main())
