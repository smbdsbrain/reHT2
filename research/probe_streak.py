"""Freight grid, shared career prizes and small independent finish tests."""
import json
import math
import re
import struct
import subprocess
from collections import defaultdict
from pathlib import Path
from tempfile import TemporaryDirectory

from probe_depots import SOURCE,TARGETS,archived,digest,fingerprint,image,randoms,ref,require,supply
from probe_hitch import VEHICLES

RUN="streak-20261225"
ATOMIC=80
CASES=("REF-45","REF-46","REF-47","RIVAL-08","RIVAL-09","ORDER-30","OIL-07","HIRE-21",
       "HIRE-22","HUD-25","RING-17","SAVE-15","FIRM-09")
MODES={"sim":CASES}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"streak")


def rules(root,ed):
    game,u,match,_,_,target=image(root/"king.exe",ed)
    fuel,role,ring,road,store,grant={
        "steam":(0x26389,0x25bf3,0x26ca9,0x19ee8,0x4443c,0x774e0),
        "gog":(0x26469,0x25ce3,0x26d89,0x19fb8,0x4440c,0x77580),
    }[ed]
    # The normal order check precedes the merchandise flags test.
    match(fuel-30,"837d68017418")
    match(fuel,"8b45008d0c408d1488a1")
    match(fuel+14,"f644d030047418")
    match(fuel+43,"eba0")
    match(fuel+45,"a1")
    match(role,"837a20037406b801000000c333c0")
    match(ring-113,"b968010000f7f103d1")
    converters=set()
    for pos in (ring,road,store):
        # Same increment, integer truncation after square root and cap
        # at three. All branches issue grants via the same timer queue.
        match(pos+2,"18020000")
        match(pos+11,"18020000")
        match(pos+(24 if pos==road else 20),"18020000")
        match(pos+47,"40")
        match(pos+60,"d9fa")
        converters.add(target(pos+62))
        match(pos+67,"83f803")
        match(pos+74,"7e09b803000000")
        require(target(pos+112)==grant,"timer queue")
    require(len(converters)==1,"inconsistent integer conversion")
    match(converters.pop()+15,"80cc0c")
    match(road+122,"899918020000")
    match(store+122,"89b018020000")
    return game,dict(flag=(u(fuel+18)&255),excluded=(u(role+3)&255),offset=u(road+2),
                     modulus=u(ring-112),cap=u(store+77))


def entries(root,ev):
    table=(root/"vehicle.tech").read_bytes()
    def raw(i,offset):
        return struct.unpack_from("<f",table,57+i*2416+offset)[0]
    slots={table[57+i*2416+2342:57+i*2416+2372].split(b"\0")[0].lower():i for i in range(43)}
    rows=re.split(rb"\(\s*vehicle\s+",ev.read_bytes())[1:]
    require(len(rows)==len(VEHICLES)==158,"EVehicles count")
    result={}
    for i,entry in enumerate(rows):
        key,model,color,kind,ai=re.match(rb'(\S+)\s+"([^"]+)"\s+(\d+)\s+(\w+)\s+(\([^)]*\)|\w+)',entry).groups()
        require([key.decode(),kind.decode(),int(color)]==VEHICLES[i],"EVehicles order")
        if kind==b"lorry" and b"trucker" in ai:
            result[i]=slots[model.lower()]
    require(len(result)==36 and len(set(result.values()))==9,"driver pool")
    return result,raw


def draw(catalog,seed,owner=None):
    pool=[i for i in catalog if i!=owner]
    stream=randoms(seed)
    result=[]
    for _ in range(5):
        i=pool.pop(next(stream)%len(pool))
        result.extend((i,catalog[i]))
    return result


def grid(ed):
    original=ref.load(ref.EVIDENCE/"race-original.json")["runs"][ed]
    return [[(row["vehicle"],row["slot"]) for row in original[key]["grid"]]
            for key in ("wave14route","ai02")]

def validate_finishes(ed,drivers,results):
    require(len(results)==10,"missing controlled finishes")
    for j,lineup in enumerate(grid(ed)):
        sub=results[5*j:5*j+5]
        require([(row[1],row[2]) for row in sub]==lineup and len(set(k for k,_ in lineup))==5 and
                all(drivers[k]==slot for k,slot in lineup),"F8 driver identity")
        winner=min(range(5),key=lambda i:sub[i][3])
        for k,(batch,_,_,tick,rate,paid) in enumerate(sub):
            require(batch==j and 0<tick<12000 and rate>0 and abs(paid-rate*(1.5 if k==winner else 1))<=1.25,
                    "independent rival payout")


def verify_career(rows):
    cash=40000000000
    elapsed=unexpired=streak=0
    require(len(rows)==11,"missing legs")
    for k,row in enumerate(rows,1):
        trip,wins,driver,grant,count,panel,now,until,first,paid,balance,version,size,stamp=row
        require(trip==k and driver==int(k==9) and now>elapsed and 0<first<=now-elapsed,"finish chronology")
        streak=0 if k in (9,11) else streak+1
        expected=min(3,math.isqrt(streak+1)) if streak else 0
        unexpired+=expected
        cash+=948449150 if k==9 else 1422673725
        require(wins==streak and grant==(1 if driver else expected) and count==panel==unexpired and
                until==(first+(360+next(randoms(42))%360)*120 if grant else 0) and
                balance==cash and paid==(948449150 if k==9 else 1422673725) and
                version==(8 if streak else 2) and size==132+8*count+8*bool(streak) and stamp>0,
                ("career, grants, payment or persistence",k))
        elapsed=now
    require(elapsed<360*120,"test spans the shortest possible licence")


def fleet(program,root,goods,ev,ed):
    drivers,read=entries(root,ev)
    ids=" ".join(str(key) for lineup in grid(ed) for key,_ in lineup)
    p=subprocess.run([fleet_program(program),"--fleet",root,goods,ev],input=ids.encode(),capture_output=True,timeout=25)
    require(not p.returncode and not p.stderr,(p.returncode,p.stderr[:200]))
    out=defaultdict(list)
    for line in p.stdout.decode().splitlines():
        tag,*values=line.split()
        out[tag].append(list(map(int,values)))
    require(set(out)==set("gdapw") and out["g"]==[[0]+[min(3,math.isqrt(i+1)) for i in range(1,13)]],"tier boundaries")
    validate_finishes(ed,drivers,out["d"])
    verify_career(out["w"])
    require(out["a"]==[[seed,*draw(drivers,seed,63)] for seed in range(1,129)],"variant choice")
    reused=sum(len(set(row[2::2]))<5 for row in out["a"])
    require(reused==83 and len(set(item for row in out["a"] for item in row[1::2]))==35,"missing livery")
    require([(r[0],r[1]) for r in out["p"]]==[(i,j) for i in range(26,39) for j in range(39,43)
            if (i==37)==(j==40)],"articulation sweep")
    def capacity(front,rear,liquid=False):
        kg,volume=(1000,.8) if liquid else (6,.16)
        return min(read(front,272)/kg,read(rear,280)*read(rear,284)/volume)
    for front,rear,ms,price,*roster in out["p"]:
        liquid=rear==41
        unit,factor=(800,.89) if liquid else (700,.75)
        amount=.85*capacity(front,rear,liquid)
        rate=4.5*(115+(1.2-factor)*math.sqrt(amount*unit))
        require(ms==325000 and price==round(rate*1e6),"leader price")
        if liquid:
            require(not roster,"fuel should have no competition")
            continue
        require(len(roster)==20 and [v for i,v in enumerate(roster) if i%4<2]==draw(drivers,100*front+rear),
                "ordinary trailer field")
        for _,slot,quantity,cost in zip(*[roster[i::4] for i in range(4)]):
            q=capacity(slot,slot)
            require(abs(quantity-round(q*1e6))<=1 and abs(cost-round(1e6*rate*q/amount))<=1,"unit charge")
    return dict(drivers=out["d"],career=out["w"],grants=out["g"][0],hitches=len(out["p"]),
                prices=fingerprint(out["p"]),seeds=len(out["a"]),shared=reused,selection=fingerprint(out["a"]))


def cli(program,root,goods,ev,profile,oil,accept):
    args=[program,"--data",root,"--goods",goods,"--vehicles",ev,"--depot",profile,"26",
          "--from","1201" if oil else "0401","--trailer","41" if oil else "39","--seed","1",
          "--player","--race","--navigation","--hud"]
    commands=["Num+","T","T","120 Up Centre","Num-"]
    def run(lines,*extra,rc=3):
        p=subprocess.run([*args,*extra],input=("\n".join(lines)+"\n").encode(),capture_output=True,timeout=20)
        require(p.returncode==rc and not p.stderr,(p.returncode,p.stderr[:200]))
        return [{k:v for k,v in json.loads(x).items() if k not in ("run_us","setup_us","peak_rss_bytes")}
                for x in p.stdout.splitlines()]
    rows=run(commands)
    require(len(rows)==6 and rows[2]["hud"]["order"] is None and rows[3]["on_board_kg"]==16150,"toggle order")
    panel=rows[1]["hud"]["order"]
    race=rows[-1]["race"]
    require(not race["first_delivery"] and panel["field"]==race["field"],"early award")
    result=dict(field=panel["field"],rank=panel["place"],grid=[[r["variant"],r["slot"],r["start"]] for r in race["rivals"]],
                forecast=panel["estimate_micro"],maximum=panel["maximum_micro"],events=rows[-1]["events"])
    if accept:
        dest=profile.with_name("oil.rhtt" if oil else "dry.rhtt")
        run(commands[:2],"--save",dest,"--at","2",rc=0)
        require(run(commands[2:],"--resume",dest)==rows[2:],"roster replay drift")
        result["journal"]=digest(dest)
    verify_cli(result,oil)
    return result


def verify_cli(row,oil):
    require(row["events"]==[[0,"offered"],[1,"accepted"],[1,"loaded"],[2,"uncoupled"],[3,"coupled"],[124,"forfeited"]],
            "player script")
    require(row["rank"]==row["field"]==(1 if oil else 4) and row["grid"]==([] if oil else
            [[61,17,1],[59,17,1],[93,25,1],[72,19,0],[67,18,0]]) and
            row["forecast"]==(5206887346 if oil else 2555582303) and row["maximum"]==(5206887346 if oil else 3833373454),
            "dispatch or forecast")


def scenes(program,tables,root,ed,source=None,accept=True):
    goods=tables/"merchandise.txt"
    ev=tables/"evehicles.txt"
    require(digest(goods)==ref.load(SOURCE)["inputs"]["goods"],"unsupported table")
    game,limits=rules(source or root,ed)
    blob,_=supply(list(archived(ed)),goods)
    with TemporaryDirectory() as folder:
        profile=Path(folder)/"stock.rhto"
        profile.write_bytes(blob)
        return dict(game=game,tech=digest(root/"vehicle.tech"),limits=limits,ev=digest(ev),stock=digest(profile),
                    fleet=fleet(program,root,goods,ev,ed),dry=cli(program,root,goods,ev,profile,False,accept),
                    oil=cli(program,root,goods,ev,profile,True,accept))


def verdict(case):
    return "match" if case.startswith("REF-") else "internal"


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC and data["streak"]==ref.load(SOURCE)["inputs"]["goods"],
            "career inputs")
    require({"zero","tiers","third","eighth","rival_late","term_draw","same_end","fuel_bonus","job_fuel",
             "job_queue","job_hired_save","ring_next","ring_prefix","save_legacy","save_nested","save_fuel",
             "grid_radio","grid_distinct","grid_money","grid_duplicate"}<=set(data["cases"]),"missing branches")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    reference=ref.load(ref.EVIDENCE/"hitch-reht2.json")["results"]
    require(digest(ref.EVIDENCE/"race-original.json")=="1038ca7bf6bdde6524d5541fa4f6e12aa4058261595b106df9cbae8a0cc588ef",
            "different F8 source")
    for ed,result in data["results"].items():
        s=result["streak"]
        witness=reference[ed]["hitch"]
        require(all(s[k]==witness[k] for k in ("stock","ev","tech","game")) and
                s["limits"]==dict(flag=4,excluded=3,offset=536,modulus=360,cap=3),"edition or parameters")
        f=s["fleet"]
        require(f["hitches"]==37 and f["seeds"]==128 and f["shared"]==83 and
                f["selection"]=="2427255e1fc9a51b85d48c3f9e063f2ca402d2d376136056a3290440c4a13c72" and
                f["prices"]=="b73675a8662d811203771f5493adeb6960bd9a14b7d97ca70a4362f90df0d68f" and
                f["grants"]==[0,1,1,2,2,2,2,2,3,3,3,3,3],"grid, rates or tiers")
        verify_career(f["career"])
        require(fingerprint(f["career"])=="cf09d75c8eab6629c303b8a38b1333765c062005995981023cf8bb095bc48b2f",
                "continuation changed")
        drivers={i:slot for lineup in grid(ed) for i,slot in lineup}
        validate_finishes(ed,drivers,f["drivers"])
        require(fingerprint(f["drivers"])==("71e440790b5ed85738446ed6a8852f0ea795d9fe29c2413665570dbcb0b49d56"
                if ed=="steam" else "5a9c5107b4a5a8d25568f22844741078fa7b39ae4b42b0f298ce632bfd67d15e"),"finish drift")
        for key in ("dry","oil"):
            verify_cli(s[key],key=="oil")
            hashes.append(s[key]["journal"])
    require(len(set(hashes))==10 and all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),"binaries and saves")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/streak-reht2.md"
                        and r["original"]=="evidence/streak-original.md" for r in rows),"stale streak cells")
