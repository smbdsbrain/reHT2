"""Replay parking offers from the first PLYR state, without supplying later changes."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_race import (ARCHIVE, EDITIONS, TARGETS, HZ, PRIMARY, SOURCE as RACE,
                          digest, inspect, manifests, ref, require, xai)
from compare_company import launch
from compare_company_save import expect_error

SOURCE=ref.EVIDENCE/"market-original.json"


def fingerprint(data):
    return hashlib.sha256(json.dumps(data,sort_keys=True,allow_nan=False).encode()).hexdigest()


def samples(folder, known, observe=None, *, standing=False):
    files=[folder/"load.pl1", *sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:])),
           folder/"before.pl1"]
    require(len(files)==known["samples"] and 2<len(files)<200,"unexpected number of saves")
    chain=hashlib.sha256()
    first={}
    frames=[]
    for f in files:
        require(f.stat().st_size<=7000000,"file too large")
        raw=f.read_bytes()
        chain.update(hashlib.sha256(raw).digest())
        data=xai(raw)
        lead=inspect(data)
        require(lead["count"]==1 and lead["source"]==3 and lead["target"]==9 and
                lead["cargo"]==26,"wrong lead order")
        world=round(lead["clock"]*HZ)
        local=round(struct.unpack_from("<d",data,24)[0]*HZ)
        require(0<=local<=world and (not frames or world>frames[-1]["world"]),"bad clock")
        entities=list(manifests(data,positions=True,parking=True,standing=standing))
        require("xyz" in entities[0] and entities[0]["vehicle"]==64,"wrong player")
        if observe is not None:
            observe(entities)
        active={}
        for entity in entities:
            if "anchor" not in entity:
                continue
            node=entity["anchor"]
            state=entity["kind"],entity["activity"]
            if state==(9,256):
                role="sale"
            elif state==(2,257):
                role="hire"
            elif state==(2,3) and node in first and first[node]["role"]=="hire":
                role="expired"
            else:
                continue
            require(node not in active and node<10000 and entity["vehicle"]<158,"invalid stand")
            r=dict(role=role,variant=entity["vehicle"],xyz=entity["xyz"])
            if role=="hire":
                r["until"]=round(entity["until"]*HZ)
                require(0<r["until"]<HZ*7200,"unsupported hiring period")
            active[node]=r
        if not frames:
            first=active
            require(len(first)==47 and sum(r["role"]=="sale" for r in first.values())==35,
                    "different initial population")
        require(set(active)==set(first),"new placement or departure requires a new profile")
        frames.append(dict(world=world,local=local,player=entities[0]["xyz"],active=active))
    require(chain.hexdigest()==known["chain"],"wrong F8 series")
    return frames


def grouped(frames):
    first=frames[0]["active"]
    return dict(observations=len(frames)*len(first),anchors=fingerprint(
        [[node,*r["xyz"]] for node,r in sorted(first.items())]),
        sequence=fingerprint(frames),samples=[
            dict(world=f["world"],local=f["local"],
                 available=sum(r["role"]=="hire" for r in f["active"].values()),
                 changed=sum(first[k]["variant"]!=v["variant"] for k,v in f["active"].items()
                             if first[k]["role"]=="sale"))
            for f in frames])


def archive():
    original=ref.load(RACE)
    return {ed:{s:samples(ARCHIVE/"lab"/f"{ed}-{s}",r) for s,r in series.items()}
            for ed,series in original["runs"].items()}


def reduce_original(collection):
    return dict(race=digest(RACE),runs={ed:{s:grouped(frames) for s,frames in sets.items()}
                                      for ed,sets in collection.items()})


def encode(frames,control=""):
    first=frames[0]["active"]
    lines=[str(len(first))]
    for node,v in sorted(first.items()):
        until=v.get("until",0)
        if control=="expired" and until:
            until=frames[0]["world"]
        lines.append(f'{node} {v["variant"]} {until}')
    lines.append(str(len(frames)))
    for f in frames:
        lines.append(" ".join(map(str,[f["world"],f["world"] if control=="clock" else f["local"],
                                       *f["player"]])))
    return ("\n".join(lines)+"\n").encode()


def trace(cmd,frames,control=""):
    out=subprocess.run(cmd+["--market-trace","42"],input=encode(frames,control),
                       capture_output=True,timeout=60)
    require(not out.returncode and not out.stderr, f"market replay failed {out.stderr[:120]}")
    return json.loads(out.stdout)


def compare(frames,out):
    first=frames[0]["active"]
    require(out["profile"]=="market-v1" and out["sites"]==92 and
            len(out["samples"])==len(frames),"missing frames")
    origin={n:(x,y,z) for n,v,r,x,y,z,t in out["initial"]}
    require(len(origin)==len(out["initial"]) and origin.keys()==first.keys(),"missing coordinates")
    position_misses=hire_misses=changed_misses=variant_misses=0
    history=[]
    for i,(frame,rows) in enumerate(zip(frames,out["samples"])):
        actual={n:(v,role) for n,v,role in rows}
        require(len(actual)==len(rows) and actual.keys()==first.keys(),"wrong actor keys")
        changed=active=0
        for n,r in frame["active"].items():
            v,role=actual[n]
            require(role in ("sale","hire","expired") and 0<=v<158 and
                    (role=="sale")== (first[n]["role"]=="sale"),"wrong offer kind")
            if i==0:
                require(v==r["variant"],"wrong initial variant")
            position_misses+=int(not math.dist(origin[n],r["xyz"])<=1e-6)
            if role!="sale":
                active+=int(role=="hire")
                hire_misses+=int((role,v)!=(r["role"],r["variant"]))
            else:
                different=v!=first[n]["variant"]
                changed+=int(different)
                changed_misses+=int(different!=(r["variant"]!=first[n]["variant"]))
                variant_misses+=int(v!=r["variant"])
        history.append([active,changed])
    return dict(samples=history,position_misses=position_misses,hire_misses=hire_misses,
                changed_misses=changed_misses,variant_misses=variant_misses,trace=fingerprint(out))


def replay(cmd,frames):
    out=trace(cmd,frames)
    require(out==trace(cmd,frames),"nondeterministic offers")
    result=compare(frames,out)
    require(compare(frames,trace(cmd,frames,"expired"))["hire_misses"]>0,"missed expiry control")
    wrong=json.loads(json.dumps(out))
    wrong["initial"][0][3]+=.00001
    require(compare(frames,wrong)["position_misses"]>0,"missed placement control")
    if any(f["local"]!=f["world"] for f in frames):
        require(compare(frames,trace(cmd,frames,"clock"))["changed_misses"]>0,"missed time reset")
    return result


def transactions(cmd,trip):
    with TemporaryDirectory() as tmp:
        path=Path(tmp)/"start.rhtc"
        initial=cmd+["--owned","63","--opening-micro","100000000000","--populate","42"]
        start=launch(initial+["--company-save",path])
        require(launch(initial)==start and len(start["market"])==55,"bad seeded market")
        current=cmd+["--company-load",path]
        require(launch(current)==start,"market changed on load")
        expect_error(current+["--populate","42"],"cannot_populate_market",2)
        spots=start["market"]
        require(len({r[0] for r in spots})==55 and sum(r[2]=="sale" for r in spots)==35 and
                sum(r[2]=="hire" for r in spots)==20,"overlap or missing stand")
        sale=next(r for r in spots if r[2]=="sale" and r[1]!=63)
        hire=next(r for r in spots if r[2]=="hire" and r[1]==72)
        def focus(row):
            return ["--near",*map(str,row[3:6])]
        for row in spots:
            display=launch(current+focus(row))
            require(display["node"]==row[0] and display["selected"]["id"]==row[1] and
                    display["status"]==("seller" if row[2]=="sale" else "candidate"),"wrong focus")
        require(launch(current+["--near","0","0","99999"])["status"]=="outside","range")
        buy=launch(current+focus(sale)+["--buy-here"])
        require(buy["status"]=="bought" and buy["owned"]["id"]==sale[1] and len(buy["market"])==54
                and all(r[0]!=sale[0] for r in buy["market"]),"sale did not release its place")
        require(launch(current+focus(hire)+["--buy-here"])["status"]=="unavailable" and
                launch(current+focus(sale)+["--hire-here","120000000"])["status"]=="unknown",
                "wrong actor")
        old=digest(path)
        refused=launch(current+focus(hire)+["--hire-here","120000000","--company-save",path])
        require(refused["status"]=="no_licence" and digest(path)==old,"failed hire mutated market")
        point=ref.load(RACE)["runs"]["steam"]["ai02"]["grid"][-1]["xyz"]
        receipt=launch(trip+["--company-load",path,"--offer","AUTO_MECCANO","21","--pilot","--race",
                             "--entrant","19","90000",*map(str,point),"--company-save",path])
        require(receipt["delivered"] and receipt["company"]["licences"]==1,"missing earned licence")
        before=launch(current)
        accepted=launch(current+focus(hire)+["--hire-here","120000000","--company-save",path])
        price=accepted["selected"]["price"]*10**6
        require(accepted["status"]=="hired" and accepted["last_driver"]==2 and accepted["employees"]==1
                and accepted["balance_micro"]==before["balance_micro"]-price-120000000
                and not accepted["licences"] and accepted["selected"]["id"]==hire[1] and
                len(accepted["market"])==54 and all(r[0]!=hire[0] for r in accepted["market"]),
                "failed employee transition")
        saved=launch(current)
        require(saved["market"]==accepted["market"] and saved["employees"]==1,"unrestored hire")
        return dict(initial=old,after=digest(path),focus=len(spots),drivers=20,seller=sale[0],candidate=hire[0],
                    hired=hire[1],balance=accepted["balance_micro"],employees=saved["employees"])


def run(program,tables,stage,collection):
    require(reduce_original(collection)==ref.load(SOURCE),"original changed")
    files={k:tables/(k+".txt") for k in ("vd","evehicles","merchandise")}
    inputs={k:digest(f) for k,f in files.items()}
    recorded=ref.load(ref.EVIDENCE/"dealer-reht2.json")["inputs"]
    require(all(v==recorded[k] for k,v in inputs.items()),"different tables")
    result={}
    for ed,sets in collection.items():
        root=ARCHIVE/ed/stage/"game"
        ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(ref.EVIDENCE/f"pilot-{ed}.json")["inputs"])
        trip=[program,"--data",root,"--goods",files["merchandise"],"--vehicles",files["evehicles"]]
        cmd=[program,"--garage",files["vd"],*trip[1:]]
        runs={s:replay(cmd,frames) for s,frames in sets.items()}
        result[ed]=dict(runs=runs,generated=transactions(cmd,trip))
    return dict(reference=digest(SOURCE),platform=ref.platform_of(program),program=digest(program),
                inputs=inputs,results=result)


def validate(result,source):
    require(set(result)==set(EDITIONS),"missing game data")
    for ed,tests in result.items():
        require(set(tests["runs"])==set(source["runs"][ed]),"missing series")
        require(tests["generated"]["focus"]==(55 if tests["generated"].get("drivers")==20 else 47) and tests["generated"]["employees"]==1,
                "missing control")
        for s,r in tests["runs"].items():
            expected=source["runs"][ed][s]["samples"]
            require(len(r["samples"])==len(expected) and all(0<=a<=12 and 0<=b<=35
                    for a,b in r["samples"]),"invalid samples")
            for key,field,cap in (("hire_misses","available",12),("changed_misses","changed",35)):
                i=0 if cap==12 else 1
                low=sum(abs(p[i]-q[field]) for p,q in zip(r["samples"],expected))
                require(low<=r[key]<=cap*len(expected),"invalid miss count")
            require(0<=r["position_misses"]<=len(expected)*47 and
                    r["changed_misses"]<=r["variant_misses"]<=len(expected)*35,"invalid mismatches")


def merge(paths):
    reports=[ref.load(path) for path in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    first=reports[0]
    for r in reports:
        require(r["reference"]==digest(SOURCE) and r["inputs"]==first["inputs"] and
                r["results"]==first["results"],"market mismatch")
    return dict(reference=first["reference"],inputs=first["inputs"],results=first["results"],
                programs={r["platform"]:r["program"] for r in reports})


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    modes=parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--program",type=Path)
    modes.add_argument("--extract",action="store_true")
    modes.add_argument("--merge",nargs=3,type=Path)
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--strict",action="store_true")
    parser.add_argument("--check-rotation",action="store_true")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.program:
        require(args.tables,"missing tables")
        report=run(args.program.resolve(),args.tables,args.stage,archive())
    elif args.merge:
        report=merge(args.merge)
    else:
        report=reduce_original(archive())
    if not args.extract:
        validate(report["results"],ref.load(SOURCE))
    args.out.write_bytes((json.dumps(report,indent=1,allow_nan=False)+"\n").encode())
    failed=False
    if not args.extract:
        for ed,tests in report["results"].items():
            for s,r in tests["runs"].items():
                print(ed,s,"placement",r["position_misses"],"hiring",r["hire_misses"],
                      "changed",r["changed_misses"],"variants",r["variant_misses"])
                if ed==PRIMARY:
                    failed |= args.strict and bool(r["position_misses"] or r["hire_misses"])
                    failed |= args.check_rotation and bool(r["changed_misses"])
    if failed:
        raise SystemExit(2)


if __name__=="__main__":
    main()
