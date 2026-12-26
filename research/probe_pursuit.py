"""Short encounters on the player's data. No process control or image capture."""
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from coverage_inventory import b3d
from probe_depots import TARGETS, archived, digest, fingerprint, ref, require, supply
from probe_incidents import image
from probe_shift import same, tools
from probe_soundscape import ORIGINAL, bank

RUN="pursuit-20261226"
ATOMIC=221
CASES=("LAW-15","LAW-17","MAFIA-03","FLEET-07","HIT-06","HIT-10","SAVE-46","SAVE-47","FLOW-32","FLOW-33")
MODES={"sim":CASES}
NAMES="d9728481557e82052a4ada8fbccf2f7dfa75544b40fae498aba23a60d5cc1a94"
MODEL="6166475b72d14f241ec1e3727a7629576ba344435d52107e5c972e0c472839df"
# File offsets in the archived Steam image. Read-only references to constants.
OFFSETS=(0x168279,0x1682d0,0x16831c,0x168383,0x168440,0x16844d,0x168468,0x168489,
         0x1664c0,0x1664f3,0x1664f9,0xd14a8,0xd14fc,0xd1726,0xd1799,0xd180f,0xd198f,0xd1ab3,0xd1b6c,
         0x16753f,0x167545,0x1675a7,0x16794d,0x167992,0x16799f,0x1679ce,0x1679db)
VALUES=[50,10,20,.3,20,3,15,1,60,.2,25,.3,100,30000,20000,150,40,30,30,1500,.00003125,
        round(1/6100,10),round(1/32767,10),.2,.3,.03,.3]
KEYS=["PLAYER_ROBBED_BY_MAFIA","PLAYER_ROBBED_BY_POLICE","ATTACKED_BY_MAFIA","LOAD_SEIZED"]


def fleet_program(program):
    return probe_program(program,"pursuit")


def verdict(case):
    return "internal"


def roles(tech,fleet):
    data=tech.read_bytes()
    slots={data[57+i*2416+2342:57+i*2416+2372].split(b"\0")[0].lower():i for i in range(43)}
    items=re.findall(rb'\(\s*vehicle\s+(\S+)\s+"([^"]+)"\s+(\d+)\s+(\w+)\s+(\([^)]*\)|\w+)\s+(\d+)',fleet.read_bytes())
    require(len(items)==158,"incomplete fleet")
    result=[]
    for i,(tag,name,color,kind,ai,price) in enumerate(items):
        if tag.startswith(b'JEEP_') or b'mafia' in ai or b'police' in ai:
            result.append([i,slots[name.lower()],int(color),int(price),
                           int(b'trucker' in ai),int(b'police' in ai),int(b'mafia' in ai),int(b'traffic' in ai)])
    return result


def sources(root,tables,ed):
    game=root/"king.exe"
    sha,u,_,ptr,real,_=image(game,ed)
    data=game.read_bytes()
    constants=[]
    for base in OFFSETS:
        at=base if ed=="steam" else base-(0xa0 if base<0x100000 else 0x8f0)
        require(data[at] in (0xd8,0xd9,0xdc,0xdd) and data[at+1]&0xc7==5,"unexpected operand")
        constants.append(round(real(at+2,"<d" if data[at]>=0xdc else "<f"),10))
    operand=0x45212 if ed=="steam" else 0x451e2
    pos=ptr(operand)
    require(data[pos:pos+11]==b"LOAD_SEIZED" and data.count(struct.pack("<I",u(operand)))==1,"message operand")
    table=(tables/"Ms.txt").read_bytes().upper()
    flags=[[table.count(k.encode()),data.upper().count(k.encode())] for k in KEYS]
    rows=b3d(root/"COMMON"/"TRUCKS.B3D")[0]
    starts=[i for i,(d,k,t,x) in enumerate(rows) if not d and k=="k50"]
    require(len(starts)==1,"missing aircraft")
    start=starts[0]
    end=next(i for i in range(start+1,len(rows)) if rows[i][0]==0)
    model=fingerprint([(d,k,t) for d,k,t,x in rows[start:end]])
    sounds=bank(root/"COMMON"/"COMMON.RES",["helicopt","shoot","hit_bullet"])
    return dict(game=sha,tech=digest(root/"vehicle.tech"),fleet=roles(root/"vehicle.tech",tables/"evehicles.txt"),
                sounds=[sounds["key"],sounds["rates"]],model=[rows[start][3],end-start,model],
                constants=constants,messages=[flags,operand,pos])


def check_sources(ed,x):
    prev=ref.load(ref.EVIDENCE/"continuity-reht2.json")["results"][ed]["continuity"]
    require(all(x[k]==prev[k] for k in ("game","tech")),"installation changed")
    require(x["constants"]==VALUES and x["model"]==[17603776,171,MODEL],"flight model or values")
    require(x["messages"]==[[[1,0],[1,0],[1,0],[1,1]],
            0x45212 if ed=="steam" else 0x451e2,0x26f288 if ed=="steam" else 0x26e288],"seizure branch")
    require(x["sounds"]==[ORIGINAL[ed],[22050,11025,44100]],"rotor or gun samples")
    expected=[[i,4 if i<40 else 2 if i<42 else 3,i-36 if i<40 else i%2,42000 if i<40 else 36000,1,0,0,0]
              for i in range(36,44)]
    require(x["fleet"]==expected+[[49,5,0,46000,0,0,1,0],[54,7,0,32000,0,1,0,0]],"police or gangster role")


def scenes(program,tables,root,ed,source=None,accept=False):
    binary=tools(program)["trip"]
    flags=["--data",root,"--headless","--lite","--mix","--world","--vehicle",21,"--quality",2,"--traffic",1]
    contract=["--job","0302","0900","AUTO_MECCANO","--rival",21,"--goods",tables/"merchandise.txt",
              "--fleet",tables/"evehicles.txt"]
    gas="--keys-at 1 UP,ENTER --keys-at 2 UP,CTRL"
    def run(args,*extra,career=None,invalid=b""):
        opts=contract if career is None else career
        p=subprocess.run([binary,*map(str,[*flags,*opts,*args.split(),*extra])],capture_output=True,timeout=45)
        if invalid:
            require(p.returncode==2 and invalid in p.stderr and not p.stdout,"invalid input accepted")
            return
        require(not p.returncode and not p.stderr,(ed,p.returncode,p.stderr[:300],args))
        d=json.loads(p.stdout)
        require(d["sound"]["rates"][32:]==[11025,44100] and d["sound"]["frames"]==d["ticks"]-d.get("resumed",0),"missing effects")
        return d

    result={}
    def air(d):
        r=d["road"]
        a=r["pursuit"]
        require(r["rotors"]==2 and r["air_triangles"]==1020 and a["sorties"]==a["calls"]==1 and
                d["sound"]["starts"][21]==d["sound"]["starts"][27]==1,"no rotor or air warning")
        return [a["air"],a["warning"],a["sight"],a["stops"],a["departures"],a["altitude_mm"],
                r["police_micro"],d["job"]["balance_micro"],r["notice"]]

    def barrage(d):
        r=d["road"]
        a=r["pursuit"]
        events=d["job"]["events"]
        shots=[t for t,k in events if k=="gang_fire"]
        hits=[t for t,k in events if k=="bullet"]
        require(len(shots)==a["shots"]==d["sound"]["starts"][32] and
                len(hits)==a["hits"]==d["sound"]["starts"][33] and set(hits)<=set(shots),"missing hit or sound")
        return [shots,hits,r["cab_ppb"],r["radio_micro"],d["job"]["balance_micro"],r["notice"]]

    # Each worker reads the same installation. Private journals and the
    # order of the returned observations are independent of completion order.
    base=["--post 6 --ticks 640",
          "--gang --ticks 990 --at 820 cb-toggle --at 821 cb-call --at 822 cb-truce --at 823 cb-confirm"]
    if not accept:
        with ThreadPoolExecutor(3) as pool:
            hover,paid,fight=pool.map(run,[*base,"--gang --ticks 940"])
        result.update(air=air(hover),payment=barrage(paid),burst=barrage(fight))
        check(result,False)
        return result

    base.extend(["--post 6 --ticks 140 --keys-at 1 ENTER --keys-at 2 -","--gang --ticks 601",
                 "--gang "+gas+" --keys-at 650 UP,F5 --keys-at 651 UP,F6 --keys-at 652 UP,7 --keys-at 653 UP,F11 --ticks 800",
                 gas+" --keys-at 335 UP,CTRL,LEFT --ticks 535"])
    with ThreadPoolExecutor(3) as pool:
        reading=pool.submit(sources,source or root,tables,ed)
        hover,paid,stationary,early,keys,turn=pool.map(run,base)
        result.update(air=air(hover),payment=barrage(paid),source=reading.result())
    check_sources(ed,result["source"])
    require("pursuit" not in stationary["road"],"stationary pursuit")
    require("pursuit" not in early["road"],"fired before demand elapsed")
    run("--post 5 --ticks 1",invalid=b"expected post speed")
    require("pursuit" not in keys["road"] and keys["road"]["radio_micro"]==7000000000,"unexpected shots after agreement")
    result["keys"]=[[e["key"],e["tick"]] for e in keys["road"]["commands"]]
    require(not turn["rollover"]["roof"] and abs(turn["rollover"]["angle"]-1.57079633)<1.e-6
            and not turn["speed"] and not turn["contacts"] and not turn["controls"]["rpm"],"side slide")
    result["side"]=[turn["job"]["events"][-4:],turn["job"]["integrity_ppb"]]
    with TemporaryDirectory(prefix="reht2-pursuit-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
        career=["--career","0104","--seed",38,"--tables",tables,"--supply",stock]
        def split(tag,before,after,cut,end,career=None):
            path=folder/f"first-{cut}.bin"
            tail=folder/f"tail-{cut}.bin"
            full=folder/f"full-{cut}.bin"
            prefix=run(f"{tag} {before} --ticks {cut}","--run-save",path,career=career)
            if tag=="--post 10":
                run("--post 11 --ticks 1","--run-load",path,invalid=b"incompatible journey")
            restored=run(f"{tag} {after} --ticks {end-cut}","--run-load",path,"--run-save",tail,career=career)
            total=run(f"{tag} {before} {after} --ticks {end}","--run-save",full,career=career)
            same(restored,total)
            require(restored.get("controls")==total.get("controls") and restored.get("rollover")==total.get("rollover")
                    and tail.read_bytes()==full.read_bytes(),"different controls or bytes after resume")
            data=path.read_bytes()
            return prefix,total,[data[:4].decode(),data[4],cut,end,restored["job"]["progress_mm"]]

        trials=[("--post 10",gas,"--keys-at 420 DOWN",380,720),("--gang","","",810,940),
                ("",gas+" --keys-at 750 UP,CTRL,RIGHT","--keys-at 1031 F12 --keys-at 1032 UP",830,1199),
                ("","--keys-at 1 ENTER --keys-at 2 UP,CTRL","--keys-at 150 DOWN",110,208,career)]
        with ThreadPoolExecutor(3) as pool:
            samples=list(pool.map(lambda row:split(*row),trials))
        (_,obey,_),(_,last,_),(roof,tow,_),(_,company,_)=samples
        require(obey["job"]["events"][-1]==[684,"police_fine"] and not obey["speed"],"stop at post")
        result["stop"]=air(obey)
        result["burst"]=barrage(last)
        require(roof["rollover"]["roof"] and roof["controls"]["off"] and not roof["contacts"] and
                "rollover" not in tow and tow["speed"]>0 and tow["contacts"] and tow["road"]["calls"]==1,
                "failed recovery")
        result["roof"]=[roof["job"]["events"][-2:],roof["job"]["integrity_ppb"],tow["job"]["integrity_ppb"],
                        tow["road"]["service_micro"],tow["job"]["balance_micro"],tow["job"]["events"][-1]]
        result["career"]=[company["job"]["cargo"],company["road"]["fuel_ppb"],company["company"]["cash"]]
        result["resume"]=[record for _,_,record in samples]
    check(result)
    return result


def check(d,full=True):
    require(d["air"]==["hover",2,1,0,0,35000,0,40000000000,20],"air intercept")
    require(d["burst"]==[list(range(673,926,36)),[673,709,745,817,889,925],90000000,0,40000000000,19],"fire sequence")
    require(d["payment"]==[list(range(673,818,36)),[673,709,745,817],60000000,7000000000,33000000000,1],"truce or payment")
    if not full:
        return
    require(d["keys"]==[[k,649+i] for i,k in enumerate(("cb-toggle","cb-call","cb-truce","cb-confirm"))],"CB sequence")
    require(d["stop"]==["depart",0,0,1,1,37400,250000000,39750000000,0],"fine or retreat")
    require(d["side"]==[[[377,"roll_side"],[377,"damaged"],[425,"wall"],[425,"damaged"]],927085134],"side")
    require(d["roof"]==[[[776,"roll_roof"],[776,"damaged"]],940000000,940000000,1000000000,39000000000,[1030,"rescue"]],"roof")
    require(d["career"]==[6800,998963181,40000000000],("career",d["career"]))
    require(d["resume"]==[["RHTU",3,380,720,39875],["RHTU",1,810,940,58544],["RHTU",3,830,1199,60991],
                          ["RHTK",3,110,208,3865]],("split recordings",d["resume"]))


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong pursuit cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"pursuit binaries")
    require(data["pursuit"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        require(set(result)=={"pursuit"},"unexpected scene")
        d=result["pursuit"]
        require(d.get("source") and isinstance(d["source"],dict),"missing sources")
        check_sources(ed,d["source"])
        check(d)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/pursuit-reht2.md"
                        and r["original"]=="evidence/pursuit-original.md" for r in rows),"stale pursuit cells")
