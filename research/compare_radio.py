"""Check the headless CB model against geometry, not an observed original CB interface."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from compare_market import (ARCHIVE, EDITIONS, TARGETS, RACE, SOURCE as MARKET,
                            digest, fingerprint, grouped, launch, expect_error, ref, require, samples)

ROLES=("police","mafia","rival","dealer","driver")


def actors(rows):
    require(rows and rows[0].get("kind")==1 and rows[0]["vehicle"]==64,"invalid listener")
    peers=[]
    for i,r in enumerate(rows,1):
        if "kind" not in r:
            continue
        kind,flags=r["kind"],r["flags"]
        role=0 if kind==5 else 1 if kind==6 else 2 if flags&128 else 3 if flags&64 else 4
        peers.append((i,role,*r["xyz"]))
    return tuple(rows[0]["xyz"]),peers


def archive():
    original=ref.load(RACE)
    market=ref.load(MARKET)
    require(market["race"]==digest(RACE),"different F8 source")
    for ed,sets in original["runs"].items():
        for series,known in sets.items():
            observations=[]
            frames=samples(ARCHIVE/"lab"/f"{ed}-{series}",known,
                           lambda rows: observations.append(actors(rows)))
            require(grouped(frames)==market["runs"][ed][series],"different observation series")
            yield ed,series,observations


def encode(scenes):
    lines=[str(len(scenes))]
    for point,peers in scenes:
        lines.append(" ".join(map(str,[len(peers),*point])))
        lines.extend(" ".join(map(str,row)) for row in peers)
    return ("\n".join(lines)+"\n").encode()


def predict(scene):
    pos,rows=scene
    eligible=[(role,math.dist(pos,xyz),-i) for i,role,*xyz in rows if i!=1 and math.dist(pos,xyz)<=100]
    # Minimise by distance and then prefer the later slot. The last winner
    # in the input is the initial focus. Slots increase in manifest order.
    expected=[]
    for role,key in enumerate(ROLES):
        candidates=[(d,j) for r,d,j in eligible if r==role]
        if candidates:
            distance,minus_id=min(candidates)
            expected.append([key,-minus_id,math.floor(distance*1000+.5),0])
    return dict(mode="tuning",selected=max((s[1] for s in expected),default=None),
                stations=expected),len(eligible)


def compare(scenes,reply):
    require(reply["profile"]=="radio-v1" and len(reply["samples"])==len(scenes),"bad scan length")
    roles=Counter()
    empty=multiple=ties=seen=misses=0
    for scene,actual in zip(scenes,reply["samples"]):
        expected,n=predict(scene)
        seen+=len(scene[1])-1
        winners=expected["stations"]
        empty+=not winners
        multiple+=len(winners)>1
        ties+=n>len(winners)
        roles.update(r[0] for r in winners)
        misses+=expected!=actual
    return dict(samples=len(scenes),peers=seen,empty=empty,multiple=multiple,competing=ties,
                roles={k:roles[k] for k in ROLES},misses=misses,geometry=fingerprint(scenes),
                scans=fingerprint(reply["samples"]))


def scan(program,scenes):
    proc=subprocess.run([program,"--radio-scan"],input=encode(scenes),capture_output=True,timeout=60)
    require(not proc.returncode and not proc.stderr,f"scan rejected {proc.stderr[:120]}")
    return compare(scenes,json.loads(proc.stdout))


def seller(garage):
    with TemporaryDirectory() as tmp:
        path=Path(tmp)/"radio.rhtc"
        initial=launch(garage+["--owned","63","--opening-micro","100000000000","--populate","42",
                               "--company-save",path])
        saved=garage+["--company-load",path,"--company-save",path]
        seller=next(r for r in initial["market"] if r[2]=="sale")
        near=["--near",str(seller[3]),str(seller[4]),str(seller[5]+30)]
        call=saved+near+["--call-dealer"]
        order=["--reserve","72","120000000"]
        digest_before=digest(path)
        require(launch(saved+near)["status"]=="outside","walk-up radius")
        absent=launch(saved+["--near","0","0","99999","--call-dealer",*order])
        require(absent["status"]=="empty" and not absent["transaction_micro"],"empty radio purchase")
        expect_error(call+["--collect"],"incompatible_options",2)
        expect_error(call+["--buy-here"],"incompatible_options",2)
        browse=launch(call+["--browse","N+"])
        require(browse["status"]=="browsing" and browse["node"]==seller[0] and
                browse["seller"]==seller[1] and browse["range_mm"]==30000 and
                digest_before==digest(path),"dealer identity or balance changed")
        paid=launch(call+order)
        require(paid["status"]=="reserved" and paid["node"]==seller[0] and
                paid["transaction_micro"]==-120000000 and paid["reserved"]["id"]==72 and
                paid["owned"]["id"]==63,"radio payment missing")
        receipt=digest(path)
        again=launch(call+order)
        require(again["status"]=="pending" and not again["transaction_micro"] and
                digest(path)==receipt,"paid twice")
        collected=launch(saved+["--collect"])
        require(collected["status"]=="bought" and collected["owned"]["id"]==72 and
                not collected["reserved"] and collected["balance_micro"]==89880000000,
                "radio purchase after restart")
        return dict(node=paid["node"],seller=paid["seller"],distance_mm=paid["range_mm"],
                    fee=paid["transaction_micro"],reservation=receipt,owned=collected["owned"]["id"],
                    final_micro=collected["balance_micro"])


KEYS=("toggle@1 call@23400 scan@35520 next@39000 call@39000 order@39000 "
      "next@43800 next@43800 call@43800 back@48000 toggle@50000")


def interleave(commands,events=KEYS):
    """Split drive blocks so live keys arrive at the exact same simulation ticks."""
    pending=[(int(t),key) for key,t in (s.split("@") for s in events.split())]
    cursor=0
    lines=[]
    for text in commands:
        head,_,tail=text.partition(" ")
        drive=head.isdigit()
        end=cursor+(int(head) if drive else 1)
        if not drive:
            lines.append(text)
        while pending and pending[0][0]<=end:
            tick,key=pending.pop(0)
            require(tick>=cursor and (drive or tick==end),"invalid CB schedule")
            if drive and cursor<tick:
                lines.append(f"{tick-cursor} {tail}")
            lines.append("CB "+key)
            cursor=tick
        if drive and cursor<end:
            lines.append(f"{end-cursor} {tail}")
        cursor=end
    require(not pending,"unreached commands")
    return ("\n".join(lines)+"\n").encode()


def stable(run):
    ignore={"setup_us","run_us","peak_rss_bytes","trajectory","standings","commands","cb","cb_pending"}
    return {k:v for k,v in run.items() if k not in ignore}


def signal_ranges(base,plain):
    # A separate replay, radio off, sampled on the normal refresh grid.
    # Radio ids start at two. The fourth and fifth entrants are 5 and 6.
    commands=[]
    tick=0
    for cmd in plain["commands"]:
        count,_,keys=cmd.partition(" ")
        if not count.isdigit():
            commands.append(cmd)
            tick+=1
            continue
        left=int(count)
        while left:
            n=min(left,12-tick%12) if tick<48000 else left
            commands.append(f"{n} {keys}")
            tick+=n
            left-=n
    proc=subprocess.run(base+["--player"],capture_output=True,timeout=120,
                        input=("\n".join(commands)+"\n").encode())
    require(not proc.returncode and not proc.stderr,"signal replay failed")
    *frames,receipt=proc.stdout.splitlines()
    require(stable(json.loads(receipt))==stable(plain),"sampling changed trajectory")
    ranges=[]
    for line in frames:
        snap=json.loads(line)
        t=snap["tick"]
        if not 39000<=t<=48000 or t%12:
            continue
        rivals=snap["race"]["rivals"]
        require(len(rivals)==5 and all(r["start"] and r["start"]<=t and
                not r["finish"] and not r["retired"] for r in rivals),"wrong field")
        distances=[math.dist(snap["xyz"],r["xyz"]) for r in rivals]
        require(min(distances[:3])>100.,"unexpected rival in range")
        ranges.append([t,*[round(d*1000) for d in distances[3:]]])
    return ranges


def verify_links(events,ranges):
    require([r[0] for r in ranges]==list(range(39000,48001,12)),"incomplete signal geometry")
    changes=[]
    selected=None
    for t,d5,d6 in ranges:
        peers={k:d for k,d in ((5,d5),(6,d6)) if d<=100000}
        if t in (39000,43800):
            selected=6 if t==39000 else 5
            require(selected in peers,"called outside the radio range")
        if selected and selected not in peers:
            selected=min(peers,key=lambda k:(peers[k],-k),default=None)
            changes.append((t,selected or 129))
    refresh=[e for e in events if e["command"]=="refresh"]
    require([(e["tick"],e["selected"]) for e in refresh]==changes and
            all(e["result"]=="lost" and e["mode"]=="tuning" for e in refresh),
            "lost signal inconsistent with measured positions")
    for e in refresh:
        t=e["tick"]
        peers=[[i,d] for i,d in enumerate(ranges[(t-39000)//12][1:],5) if d<=100000]
        require([s[1:3] for s in e["stations"] if s[0]=="rival"]==peers and
                any(s[:2]==["driver",129] for s in e["stations"]),"different replacement station")


def drive(trip):
    base=trip+["--offer","AUTO_MECCANO","21","--race"]
    pilot=base+["--pilot","--trajectory"]
    plain=launch(pilot)
    schedule=[x for key in KEYS.split() for x in ("--cb",key)]
    timed=launch(pilot+schedule+["--cb","call@864000"])
    require(plain["delivered"] and "cb" not in plain and timed["cb_pending"]==1 and
            stable(plain)==stable(timed) and all(plain[k]==timed[k] for k in
            ("trajectory","standings","commands")),"radio changed world, controls or receipt")
    events=timed["cb"]
    require([(r["command"],r["result"]) for r in events]==[
        ("toggle","empty"),("call","empty"),("scan","ok"),
        ("next","ok"),("call","ok"),("order","unavailable"),("refresh","lost"),
        ("next","ok"),("next","ok"),("call","ok"),("refresh","lost"),("refresh","lost"),("back","ok"),("toggle","empty")],
        "unexpected radio transitions")
    require(events[1]["selected"] is None and events[2]["selected"]==129 and
            [s[0] for s in events[3]["stations"]]==["rival","driver"] and
            events[7]["selected"]==129 and events[12]["mode"]=="off","bad initial or final focus")
    ranges=signal_ranges(base,plain)
    verify_links(events,ranges)
    for start,driver,replacement in ((4,6,5),(9,5,6)):
        call=events[start]
        lost=events[start+(2 if start==4 else 1)]
        require(call["mode"]=="talking" and call["selected"]==driver and
                lost["mode"]=="tuning" and lost["selected"]==replacement,"bad live identity")
    proc=subprocess.run(base+["--player","--cb-live"],capture_output=True,timeout=120,
                        input=interleave(plain["commands"]))
    require(not proc.returncode and not proc.stderr,"external driver failed")
    lines=proc.stdout.splitlines()
    live=json.loads(lines[-1])
    require(json.loads(lines[2])["cb"]["result"]=="empty" and live["cb_pending"]==0 and
            live["cb"]==events and stable(live)==stable(plain),"interactive replay changed")
    return dict(blocks=len(plain["commands"]),commands=fingerprint(plain["commands"]),
                tick=live["tick"],paid_cents=live["paid_cents"],events=events,ranges=ranges)


def run(program,tables,stage):
    files={k:tables/(k+".txt") for k in ("vd","evehicles","merchandise")}
    inputs={k:digest(f) for k,f in files.items()}
    recorded=ref.load(ref.EVIDENCE/"dealer-reht2.json")["inputs"]
    require(all(v==recorded[k] for k,v in inputs.items()),"different tables")
    result={ed:dict(runs={}) for ed in EDITIONS}
    for ed,series,cases in archive():
        result[ed]["runs"][series]=scan(program,cases)
    for ed,row in result.items():
        root=ARCHIVE/ed/stage/"game"
        ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(ref.EVIDENCE/f"pilot-{ed}.json")["inputs"])
        trip=[program,"--data",root,"--goods",files["merchandise"]]
        garage=[program,"--garage",files["vd"],*trip[1:],"--vehicles",files["evehicles"]]
        row.update(garage=seller(garage),trip=drive(trip))
    return dict(reference=digest(MARKET),platform=ref.platform_of(program),program=digest(program),
                inputs=inputs,results=result)


def validate(result,source):
    require(set(result)==set(EDITIONS),"missing game data")
    for ed,tests in result.items():
        require(set(tests["runs"])==set(source["runs"][ed]),"missing series")
        require(tests["garage"]["fee"]==-120000000 and tests["garage"]["owned"]==72 and
                tests["trip"]["blocks"]>0 and len(tests["trip"]["events"])==14,"missing control")
        events=tests["trip"]["events"]
        verify_links(events,tests["trip"]["ranges"])
        require([(e["selected"],e["result"]) for e in events if e["command"]=="refresh"]==
                [(5,"lost"),(6,"lost"),(129,"lost")] and
                [e["selected"] for e in events if e["mode"]=="talking" and e["command"]=="call"]==[6,5],
                "changed live participants")
        for s,r in tests["runs"].items():
            count=len(source["runs"][ed][s]["samples"])
            require(r["samples"]==count and 0<=r["misses"]<=count and 0<=r["empty"]<=count and
                    0<=r["multiple"]<=count-r["empty"] and 0<=r["competing"]<=count-r["empty"]
                    and set(r["roles"])==set(ROLES) and all(0<=n<=count for n in r["roles"].values())
                    and count-r["empty"]+r["multiple"]<=sum(r["roles"].values())<=r["peers"],
                    "invalid radio summary")


def merge(paths):
    reports=[ref.load(path) for path in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    first=reports[0]
    for r in reports:
        require(r["reference"]==digest(MARKET) and r["inputs"]==first["inputs"] and
                r["results"]==first["results"],"radio mismatch")
    return dict(reference=first["reference"],inputs=first["inputs"],results=first["results"],
                programs={r["platform"]:r["program"] for r in reports})


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    modes=parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--program",type=Path)
    modes.add_argument("--merge",nargs=3,type=Path)
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--strict",action="store_true")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.program:
        require(args.tables,"missing tables")
        report=run(args.program.resolve(),args.tables,args.stage)
    else:
        report=merge(args.merge)
    validate(report["results"],ref.load(MARKET))
    args.out.write_bytes((json.dumps(report,indent=1,allow_nan=False)+"\n").encode())
    failed=False
    for ed,tests in report["results"].items():
        for s,r in tests["runs"].items():
            print(ed,s,"samples",r["samples"],"peers",r["peers"],"misses",r["misses"])
            failed |= bool(r["misses"])
    if args.strict and failed:
        raise SystemExit(2)


if __name__=="__main__":
    main()
