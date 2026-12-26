"""Short load, discharge and restart scenarios using external TECH, stock and goods."""
from itertools import combinations
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from probe_depots import SOURCE,TARGETS,archived,digest,fingerprint,ref,require,supply

RUN="manifest-20261225"
ATOMIC=100
INDEX=ref.EVIDENCE.parent/"pairs.json"
SCENARIOS=tuple(f"ORDER-{n}" for n in range(24,30))+("HUD-24","SAVE-13","SAVE-14")
DUOS=tuple(f"DUO.{slot:02}.{a:03}.{b:03}" for slot,a,b in ref.load(INDEX))
CASES=SCENARIOS+DUOS
MODES={"sim":CASES}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"manifest")


def expected(root,goods,groups):
    """Independent capacity, price and damage calculations from the KB and TECH."""
    path=goods.parent.parent/"cargo.json"
    require(digest(path)==ref.load(SOURCE)["inputs"]["cargo"],"cargo index changed")
    catalogue=ref.load(path)
    protection=re.findall(rb'\)\s+([\d.]+)\s+\d+\s+"',goods.read_bytes())
    require(len(catalogue)==len(protection)==107,"unknown catalogue")
    tech=(root/"vehicle.tech").read_bytes()
    cars,trucks=struct.unpack_from("<2I",tech,33)
    require((cars,trucks)==(17,26),"unsupported fleet")
    ids=sorted(set.union(*groups))
    for slot in range(trucks):
        kg,_,h,w=struct.unpack_from("<4f",tech,57+slot*2416+272)
        trailer,=struct.unpack_from("<I",tech,57+slot*2416+2376)
        truck=slot>=cars
        lots={}
        for i in ids:
            p=catalogue[i]
            if trailer or ("trucks" if truck else "cars") not in p["carriers"]:
                continue
            q=.85*min(kg/p["count"],h*w/p["unit_weight_t"])
            value=10*math.sqrt(float(str(p["max_qty"]).replace("#",""))*q)
            loss=.4*(1-float(protection[i]))
            lots[i]=(q*p["count"],q*p["unit_weight_t"],value,loss if loss>=.01 else 0,
                     (1.2-p["sell_factor"])*value/10)
        for i,j in combinations(lots,2):
            x,u,a,r,m=lots[i]
            y,v,b,s,n=lots[j]
            if x+y>kg or u+v>h*w:
                continue
            base=11.5 if truck else 4
            towns=sum(1<<t for t,stock in enumerate(groups) if {i,j}<=stock)
            yield [slot,i,j],[(x+y)*1000,(u+v)*1000,(1-r)*1e6,(1-s)*1e6,
                             (4.5*(base*2+n)-s*b)*1e6,(3*(base+m)-r*a)*1e6,-(a+b)*1e6,towns]


def fleet(program,root,goods,profile,groups):
    process=subprocess.run([fleet_program(program),"--pairs",root,goods,profile],capture_output=True,timeout=30)
    require(not process.returncode and not process.stderr,("pairs",process.stderr[:240]))
    *lines,last=process.stdout.splitlines()
    rows=[list(map(int,r.split())) for r in lines]
    wanted=list(expected(root,goods,groups))
    indices=ref.load(INDEX)
    require([key for key,_ in wanted]==indices==[r[:3] for r in rows],"invalid capacity filter")
    total=26*math.comb(len(set.union(*groups)),2)
    require(last==f"checked {total} {len(rows)}".encode(),"incomplete scan")
    local=[]
    for row,(key,target) in zip(rows,wanted):
        require(len(row)==11 and all(abs(x-y)<=.5001 for x,y in zip(row[3:],target)),
                ("packing, payment, neighbours or damage",key,row[3:],target))
        for t in range(11):
            if row[-1]&(1<<t):
                local.append([*key,t])
    return dict(candidates=total,pairs=len(rows),slots=len({r[0] for r in rows}),both_orders=len(rows)*2,
                keys=fingerprint(indices),output=fingerprint(rows),local=local)


def drive(program,root,goods,profile,mode,accept):
    # All three tests follow the same physical path to the neighbouring gate.
    args=[program,"--data",root,"--goods",goods,"--depot",profile,"21","--from","0401",
          "--seed","1","--face-gate","0402","--player","--hud"]
    args+=dict(solo=["--solo","--navigation"],race=["--race"],loss=["--hit","80@483"])[mode]
    def run(commands,*extra,rc=3):
        result=subprocess.run([*args,*extra],input=commands.encode(),capture_output=True,timeout=20)
        require(result.returncode==rc and not result.stderr,(mode,result.returncode,result.stderr[:160]))
        return [json.loads(k) for k in result.stdout.splitlines()]
    pickup="Num+\n480 Up Centre\nNum+\n"
    turn="2 Up Left\n"
    tail="2 Down Right\nNum-\n"
    rows=run(pickup+turn+tail)
    require(len(rows)==7,"missing keyboard responses")
    _,first,near,pair,after,brake,end=rows
    before=near["manifest"]
    m=pair["manifest"]
    require(rows[0]["manifest"]["mass_kg"]==5100 and not rows[0]["manifest"]["lines"] and
            first["manifest"]["gate"]==401 and before["gate"]==m["gate"]==402 and
            before["mass_kg"]==11900 and m["mass_kg"]==12300 and pair["on_board_kg"]==7200 and
            m["clock"]==482 and m["revisions"]==96 and not m["receipts"] and m["course"]=="0800",
            "drive to adjacent gate")
    require(before["lines"]==m["lines"][:1] and
            [[c[k] for k in ("gate","cargo_id","town","accepted","deadline")] for c in m["lines"]]==
            [[401,43,8,0,48782],[402,59,5,482,191344]],"terms changed during pickup")
    hud=pair["hud"]["order"]
    gauges=[hud[k] for k in ("cargo_id","field","mass_permille","volume_permille","left_ticks")]
    require(gauges==[43,{"solo":1,"race":4,"loss":0}[mode],899,965,48300],"mixed cargo HUD")
    receipts=end["manifest"]["receipts"]
    lost=mode=="loss"
    require([r["outcome"] for r in receipts]==(["lost","forfeited"] if lost else ["forfeited"]*2) and
            [r["tick"] for r in receipts]==([483,487] if lost else [487,487]) and
            [r["amount_micro"] for r in receipts]==[-786245393,-1308680155] and
            not end["manifest"]["lines"] and end["on_board_kg"]==0 and end["manifest"]["mass_kg"]==5100 and
            end["transaction_micro"]==end["balance_micro"]-end["opening_micro"]==-2094925548,"debits")
    if lost:
        current=after["hud"]["order"]
        require(after["manifest"]["course"]=="0500" and after["manifest"]["mass_kg"]==5500 and
                len(after["manifest"]["lines"])==1 and current["cargo_id"]==59 and
                current["integrity_ppb"]==408000000 and current["left_ticks"]==191344-484 and
                current["estimate_micro"]==7768584950,"survivor, reroute or HUD")
    result=dict(gauges=gauges,course=after["manifest"]["course"],tick=end["tick"],
                debit=end["transaction_micro"],events=end["events"],receipts=receipts)
    if accept:
        # Use a new process and compare every response after the checkpoint.
        # Save after the collision in one variant, after loading in the others.
        checkpoint=484 if lost else 482
        dest=profile.with_name(mode+".rhtj")
        prefix,suffix=(pickup+turn,tail) if lost else (pickup,turn+tail)
        run(prefix,"--save",dest,"--at",str(checkpoint),rc=0)
        resumed=run(suffix,"--resume",dest)
        def stable(row):
            return {k:v for k,v in row.items() if k not in ("run_us","setup_us","peak_rss_bytes")}
        require([stable(r) for r in resumed]==[stable(r) for r in rows[4 if lost else 3:]],
                "replay changes the next steps")
        result.update(saved=checkpoint,bytes=dest.stat().st_size,journal=digest(dest))
    return result


def scenes(program,tables,root,ed,source=None,accept=True):
    goods=tables/"merchandise.txt"
    require(digest(goods)==ref.load(SOURCE)["inputs"]["goods"],"unsupported table")
    tech=digest(root/"vehicle.tech")
    require(tech==ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["vehicle.tech"],"wrong TECH")
    blob,groups=supply(list(archived(ed)),goods)
    with TemporaryDirectory() as folder:
        profile=Path(folder)/"stock.rhto"
        profile.write_bytes(blob)
        result=dict(tech=tech,stock=digest(profile),fleet=fleet(program,root,goods,profile,groups))
        for mode in ("solo","race","loss"):
            result[mode]=drive(program,root,goods,profile,mode,accept)
        return result


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC,"manifest builds")
    require({"deadline_skip","deadline_tie","missing_destination","clock_shift","shorter_second","play_joint","save_pair","play_partial","mixed_finish",
             "play_expire","save_partial","play_rank_change","save_wrong_race","save_checksum",
             "save_changed_state","crossing","lost_one","joint_round","repost"}<=set(data["cases"]),
            "missing atomic cases")
    require(data["manifest"]==ref.load(SOURCE)["inputs"]["goods"],"wrong table")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    require(len(set(hashes))==6,"duplicate programs")
    boards=ref.load(ref.EVIDENCE/"depots-reht2.json")["results"]
    indices=ref.load(INDEX)
    require(len(DUOS)==len(set(DUOS))==228 and indices==sorted(indices),"pair index")
    journals=set()
    for ed,result in data["results"].items():
        s=result["manifest"]
        require(s["tech"]==ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["vehicle.tech"]
                and s["stock"]==boards[ed]["depots"]["stock"],"fleet or stock changed")
        f=s["fleet"]
        require([f[k] for k in ("candidates","pairs","slots","both_orders")]==[111228,228,18,456]
                and f["keys"]==fingerprint(indices) and f["output"]==
                "6c4904e826a0d887b148f040984fb61c96e9d8fc36293cc57d91e588251366f3","pair sweep")
        require(len(f["local"])==25 and all(row[:3] in indices for row in f["local"]) and
                fingerprint(f["local"])=="3d2d75f7c30acad9914eae6f86a0d10f8794df078a7036abbd3b53859207c4eb","depot geometry")
        for mode,field in (("solo",1),("race",4),("loss",0)):
            scene=s[mode]
            lost=mode=="loss"
            events=[[0,"offered"],[1,"accepted"],[1,"loaded"],[482,"loaded_more"]]
            if lost:
                events+=[[483,"damaged"],[483,"lost"]]
            require(scene["events"]==events+[[487,"forfeited"]] and scene["tick"]==487 and
                    scene["saved"]==(484 if lost else 482) and scene["bytes"]==(48 if lost else 44) and
                    scene["gauges"]==[43,field,899,965,48300] and scene["course"]==("0500" if lost else "0800"),
                    "input, HUD, journal or destination")
            require(scene["receipts"]==[
                dict(ticket=33,gate=401,town=8,tick=483 if lost else 487,outcome="lost" if lost else "forfeited",
                     premium=False,integrity_ppb=0 if lost else 10**9,amount_micro=-786245393),
                dict(ticket=35,gate=402,town=5,tick=487,outcome="forfeited",premium=False,
                     integrity_ppb=408000000 if lost else 10**9,amount_micro=-1308680155)] and
                    scene["debit"]==-2094925548,"duplicate receipt or debit")
            journals.add(scene["journal"])
    require(len(journals)==6 and all(re.fullmatch(r"[a-f0-9]{64}",v) for v in [*hashes,*journals]),
            "missing or repeated journal")
    def common(ed):
        return {k:{p:v for p,v in s.items() if p!="journal"} if isinstance(s,dict) else s
                for k,s in data["results"][ed]["manifest"].items()}
    require(common("gog")==common("steam"),"edition drift in controlled scenes")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/manifest-reht2.md"
                        and r["original"]=="evidence/manifest-original.md" for r in rows),"stale manifest cells")
