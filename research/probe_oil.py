"""Independent, batched tanker checks. Never starts either game."""
import json
import math
import re
import struct
import subprocess
from collections import defaultdict
from heapq import heappop, heappush
from pathlib import Path
from tempfile import TemporaryDirectory

from probe_depots import SOURCE,TARGETS,archived,digest,fingerprint,image,ref,require,supply,way_chunks
from probe_shortcuts import curve,load
from probe_stations import poses,layout,money_rate

RUN="oil-20261225"
ATOMIC=100
TERMINALS=(1101,1201,1301,1401)
BUYERS=range(15,29)
CABS=[i for i in range(26,39) if i!=37]
BULK=tuple(f"BULK.{k}.{to}" for k in TERMINALS for to in BUYERS)
CASES=tuple(f"OIL-{i:02}" for i in range(1,7))+("REF-43","REF-44")+BULK
MODES={"sim":CASES}
LIMITS=[1500000,1300000,35000000,20000000,300000,230000,1500000,2000000]
OFFSETS={
    "steam":[0x713cd,0x1e0d4,0x154daf,0x154dc4,0x154ddb,0xdb7ef,0xdb7f9,0xdb842],
    "gog":[0x7141d,0x1e1c4,0x1544bf,0x1544d4,0x1544eb,0xdb74f,0xdb759,0xdb7a2],
}
TOWNS="CC_FUEL BB_FUEL AM_FUEL AX_FUEL BA_GS AG_GS07 AG_GS10 AG_GS15 AJ_GS0 CE_GS AR_GS1 AR_GS0 DQ_GS AU_GS0 AC_GS0 AE_GS0 CC_GS0 DC_GS0".split()
SIGNS=[*range(21,34),35]
PRICES=[23,32,34,35,40,27,31,35,33,37,37,39,40,53]
PUMPS="ba ag_07 ag_10 ag_15 aj ce ar1 ar dq au ac ae cc dc".split()
ROADS="ba ag_07 ag_10 ag_15 aj ce00 ar10 ar dq0 au0 ac ae cc00 dc10".split()


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"oil")


def limits(root,ed):
    known,_,match,_,real,_=image(root/"king.exe",ed)
    actual=[]
    for p,op in zip(OFFSETS[ed],["dc0d","dc0d","d80d","d80d","dc1d","d80d","d80d","d805"]):
        match(p-2,op)
        actual.append(round(real(p,"<d" if op.startswith("dc") else "<f")*1e6))
    require(actual==LIMITS,"tank constants")
    return known,actual


def pumps(root):
    anchors=list(poses(root))
    number=lambda key: PUMPS.index(key.lower().split("benzo_")[1])
    raw=layout(root,anchors,{k:(0,0) for k,_,_ in anchors})[0]
    prices={number(k):money_rate(p) for k,p,_ in anchors if "benzo" in k.lower()}
    require([prices[i] for i in range(14)]==PRICES,"WAY sign order")
    return sorted([15+number(k),*[round(v*1000) for v in p]] for k,_,p,_,_,_,_,fuel,_,_ in raw if fuel)


def graph(root):
    # Separate WAY decoder and shortest paths. Flow and 3D height matter.
    _,_,lanes,ends=load(root/"ENV")
    anchors={}
    for path in (root/"ENV").glob("*.way"):
        tree=dict(way_chunks(path.read_bytes()))["WTWR"]
        for _,room in way_chunks(dict(way_chunks(tree))["GDAT"]):
            for tag,chunk in way_chunks(room):
                if tag=="RNOD":
                    node=dict(way_chunks(chunk))
                    key=node["NNAM"].rstrip(b"\0").decode().lower()
                    anchors[key]=struct.unpack("<3d",node["POSN"])
    roads=defaultdict(list)
    for flags,pts,factor,_ in lanes:
        line=curve(pts,8) if flags&1 else pts
        cost=sum(map(math.dist,line,line[1:]))*factor
        a,b=line[0],line[-1]
        if not flags&72:
            roads[a].append((b,cost))
        if not flags&68:
            roads[b].append((a,cost))
    # Match precision seams only at dangling endpoints. BG05 also has
    # a pair of surveyed five-centimetre seams at the same elevation.
    def join(a,b):
        roads[a].append((b,0))
        roads[b].append((a,0))
    local=defaultdict(list)
    for p,edges in ends.items():
        if len(edges)<=2:
            local[tuple(round(x) for x in p)].append(p)
    for points in local.values():
        for p in points:
            if len(ends[p])==1:
                for q in points:
                    if p!=q and math.dist(p,q)<=.00005:
                        join(p,q)
    for x,y in [(1627.2,1627.25),(1622.8,1622.75)]:
        join((x,3330.,15.),(y,3330.,15.))
    costs={}
    for k in TERMINALS:
        at=anchors["gasholder_bb" if k==1201 else f"node_store_{k}"]
        queue=[(0,at)]
        dist={}
        while queue:
            cost,p=heappop(queue)
            if p in dist:
                continue
            dist[p]=cost
            for q,c in roads[p]:
                if q not in dist:
                    heappush(queue,(cost+c,q))
        for to,suffix in enumerate(ROADS,15):
            costs[k,to]=dist[anchors["node_car_fuel_"+suffix]]
    return costs


def postings(archive,costs):
    samples=[]
    drift=[]
    priced=set()
    for _,frames in archive:
        for tick,rows,names in frames:
            require(names[11:]==["TOWN_"+v for v in TOWNS],"TWNS order")
            for (k,col),(good,to,_,ms) in rows.items():
                if k<1100:
                    continue
                require(good==35 and k in TERMINALS and to in BUYERS,"bad tank post")
                samples.append([tick,k,col,to,ms])
                predicted=round(costs[k,to]*100)
                priced.add((k,to))
                if abs(predicted-ms)>1:
                    drift.append([k,to,ms,predicted])
    return dict(rows=len(samples),routes=len(priced),trace=fingerprint(samples),different=len(drift),
                changes=sorted(map(list,set(map(tuple,drift)))))


def fleet(program,root,goods,profile,thresholds):
    raw=subprocess.run([fleet_program(program),"--fleet",root,goods,profile],capture_output=True,timeout=40)
    require(not raw.returncode and not raw.stderr,("fleet",raw.returncode,raw.stderr[:160]))
    parsed=defaultdict(list)
    for line in raw.stdout.decode().splitlines():
        tag,*values=line.split()
        parsed[tag].append(list(map(int,values)))
    require(parsed["l"]==[thresholds] and set(parsed)==set("lprv"),"compiled thresholds")
    forecourts=sorted(parsed["p"])
    require(len(forecourts)==15 and sorted([to,x,y,z] for to,_,x,y,z in forecourts)==pumps(root) and
            [r[0] for r in forecourts if r[1]]==list(BUYERS) and [r[0] for r in forecourts if not r[1]]==[27],
            "physical pumps")
    computed=graph(root)
    costs={}
    for k,to,number,seed,m,mm in parsed["r"]:
        require(number==SIGNS[to-15] and 0<seed<=1000 and 100000<=mm<=100000000 and (k,to) not in costs,
                "dispatch pair")
        costs[k,to]=m/1e6
        require(abs(computed[k,to]-m/1e6)<.05,("WAY cost",k,to,computed[k,to],m/1e6))
    require(len(costs)==56,"terminal coverage")
    tech=(root/"vehicle.tech").read_bytes()
    def field(i,off):
        return struct.unpack_from("<f",tech,57+i*2416+off)[0]
    volume=field(41,280)*field(41,284)
    legs=set()
    receipts=0
    for k,to,i,q,t,paid,first,n in parsed["v"]:
        require(i in CABS and (k,to,i) not in legs and n==1+(to==27),"incompatible pair")
        legs.add((k,to,i))
        m=costs[k,to]
        quantity=.85*min(field(i,272)/1000,volume/.8)
        rate=4.5*(m*.115+.31*math.sqrt(800*quantity))
        require(q==round(quantity*1e6) and abs(t-round(m*130000))<=1 and abs(paid-round(rate*1e6))<=1 and
                abs(first-round(rate*1.5e6))<=1,"mass, time or payment")
        receipts+=n
    require(len(legs)==672 and receipts==720,"incomplete tanker sweep")
    return dict(routes=sorted(parsed["r"]),pumps=fingerprint(forecourts),loads=len(legs),receipts=receipts,
                rates=fingerprint(sorted(parsed["v"]))),costs


def session(program,root,goods,profile,scene,accept):
    args=[program,"--data",root,"--goods",goods,"--depot",profile,"26","--from","1201",
          "--seed","1","--player","--hud"]
    if scene=="pickup":
        args+=["--pickup-trailer","41","--trailer-gap-mm","14000","--solo"]
        commands=["T","X","360 Up Centre","T","Num-"]
    elif scene=="impact":
        args+=["--trailer","41","--hit","11@2"]
        commands=["Num+","1 Release Centre","360 Release Centre","1 Release Centre","2250 Release Centre","Num-"]
    else:
        args+=["--trailer","41","--solo","--navigation"]
        commands=["Num+","T","T","180 Up Left","Num-"]

    def run(lines,*extra,rc=3):
        p=subprocess.run([*args,*extra],input=("\n".join(lines)+"\n").encode(),capture_output=True,timeout=15)
        require(p.returncode==rc and not p.stderr,(scene,p.returncode,p.stderr[:220]))
        return [{k:v for k,v in json.loads(x).items() if k not in ("run_us","setup_us","peak_rss_bytes")}
                for x in p.stdout.splitlines()]
    rows=run(commands)
    require(len(rows)==len(commands)+1,"incomplete player script")
    masses=[r["on_board_kg"] for r in rows[:-1]]
    signs=[(r["hud"]["order"] or {}).get("station_number") for r in rows[:-1]]
    active=rows[4 if scene=="pickup" else 1]
    line=active["manifest"]["lines"][0]
    require(active["hud"]["order"]["kg"]==16150 and active["hud"]["order"]["m3"]==12.92 and
            line["town"]==17 and line["cargo_id"]==35 and active["hud"]["order"]["maximum_micro"]==line["estimate_micro"],
            "tanker HUD")
    end=rows[-1]
    result=dict(masses=masses,signs=signs,accepted=line["accepted"],deadline=line["deadline"],
                premium=line["estimate_micro"],debit=end["transaction_micro"],events=end["events"])
    if scene=="impact":
        result["fire"]=[list(r["trailer"]["fire"][k] for k in ("lit","flashes","kicks","fires","spent")) for r in rows[2:-1]]
        result["integrity"]=rows[-2]["manifest"]["lines"][0]["integrity_ppb"]
    elif scene=="depot":
        result["route_mm"]=active["navigation"]["cost_mm"]
        require(rows[4]["trailer"]["attached"] and abs(rows[4]["trailer"]["angle"])>.005,"tanker turn")
    if accept and scene!="impact":
        index=3 if scene=="pickup" else 2
        tick=rows[index]["tick"]
        dest=profile.with_name(scene+".rhtt")
        run(commands[:index],"--save",dest,"--at",str(tick),rc=0)
        require(dest.read_bytes()[:4]==b"RHTT" and run(commands[index:],"--resume",dest)==rows[index:],"order replay")
        result["save"]=[tick,digest(dest)]
    verify_scene(scene,result)
    return result


def verify_scene(scene,row):
    pickup=scene=="pickup"
    masses={"depot":[0,16150,0,16150,16150],"pickup":[0,0,0,0,16150],"impact":[0]+[16150]*5}[scene]
    require(row["masses"]==masses and row["signs"]==[23 if mass else None for mass in masses] and
            row["accepted"]==(363 if pickup else 0) and row["deadline"]==row["accepted"]+99860 and
            row["premium"]==5206887346 and row["debit"]==-1136661779,"load, destination, clock or charge")
    events=row["events"]
    if scene=="impact":
        require(row["fire"]==[[True,0,0,0,False],[True,3,3,0,False],[True,3,3,12,False],[False,14,14,0,True]]
                and row["integrity"]==975800000,"ignition and integrity")
        flashes=[tick for tick,name in events if name=="tank_flash"]
        kicks=[tick for tick,name in events if name=="tank_kick"]
        require(len(flashes)==14 and all(abs(t-2-180*i)<=29 for i,t in enumerate(flashes)) and
                kicks==[t+4 for t in flashes] and [2,"tank_ignited"] in events and [363,"tank_fires"] in events and
                [flashes[-1]+240,"tank_spent"] in events and events[-1]==[2614,"forfeited"],"burst timing")
    elif pickup:
        require(events==[[0,"offered"],[0,"approach_trailer"],[1,"hitch_refused"],[2,"reverse"],[363,"coupled"],
                         [363,"accepted"],[363,"loaded"],[364,"forfeited"]],"roadside")
    else:
        require(row["route_mm"]==6401341 and events==[[0,"offered"],[1,"accepted"],[1,"loaded"],
                [2,"uncoupled"],[3,"coupled"],[184,"forfeited"]],"coupling and route")


def scenes(program,tables,root,ed,source=None,accept=True):
    goods=tables/"merchandise.txt"
    require(digest(goods)==ref.load(SOURCE)["inputs"]["goods"],"unsupported table")
    game,thresholds=limits(source or root,ed)
    archive=list(archived(ed))
    blob,_=supply(archive,goods)
    with TemporaryDirectory() as folder:
        profile=Path(folder)/"stock.rhto"
        profile.write_bytes(blob)
        sweep,costs=fleet(program,root,goods,profile,thresholds)
        result=dict(game=game,tech=digest(root/"vehicle.tech"),limits=thresholds,stock=digest(profile),
                    fleet=sweep,archive=postings(archive,costs))
        for scene in ("depot","pickup","impact"):
            result[scene]=session(program,root,goods,profile,scene,accept)
        return result


def verdict(case,ed):
    if case=="REF-43":
        return "match" if ed=="steam" else "different"
    return "match" if case=="REF-44" else "internal"


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC and data["oil"]==ref.load(SOURCE)["inputs"]["goods"],
            "oil inputs")
    require({"sphere","driveway","stale","van","dry_rate","opposite","bridge","take_clock","take_arrive",
             "tilt_hit","empty_barrier","lag","detach_fire","cool","pump_manual","pump_balance","heat_reset"}<=set(data["cases"]),"missing branch")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    boards=ref.load(ref.EVIDENCE/"depots-reht2.json")["results"]
    for ed,result in data["results"].items():
        s=result["oil"]
        files=ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]
        require(s["tech"]==files["vehicle.tech"] and s["game"]==files["king.exe"] and s["limits"]==LIMITS
                and s["stock"]==boards[ed]["depots"]["stock"],"oil sources")
        fleet=s["fleet"]
        require(fleet["pumps"]=="db0b1111d979e0231b6277063961943841faaeef35ed6a25d45b9719bc0bc9ac" and
                fleet["rates"]=="4f89e9738030270bae051052fc7a6c221e11caa8f60bfd52658b500473c20642" and
                fingerprint(fleet["routes"])=="af82b3619c48bd78d73d3decc4f62f9a969b01e15c024353168a4fa3a138e48a" and
                len(fleet["routes"])==56 and fleet["loads"]==672 and fleet["receipts"]==720,"route or receipt drift")
        expected=(dict(rows=520,routes=34,trace="76cf1ec73ed88490eec087e100380de732ed948e9c59b5ac971e91e17ea762be",
                       different=0,changes=[]) if ed=="steam" else
                  dict(rows=544,routes=42,trace="a570ab3d2c943241f115d8dadb1d066502003e63d20f5e1f436bc6cecb510544",
                       different=7,changes=[[1401,18,1901866,825679]]))
        require(s["archive"]==expected,"F8 time drift")
        for scene in ("depot","pickup","impact"):
            verify_scene(scene,s[scene])
            if scene!="impact":
                tick,stamp=s[scene]["save"]
                require(tick==(2 if scene=="depot" else 362),"resume tick")
                hashes.append(stamp)
    require(len(set(hashes))==10 and all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),"binaries and saves")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"],r["edition"]) and r["actual"]=="evidence/oil-reht2.md"
                        and r["original"]=="evidence/oil-original.md" for r in rows),"stale oil cells")
