"""Short articulated-truck tests against external TECH, B3D, EVehicles and executable constants."""
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from probe_depots import INVENTORY,SOURCE,TARGETS,archived,b3d,digest,fingerprint,image,ref,require,supply

LEGACY="hitch-20261225"
RUN="hitch-20261225b"
ATOMIC=104
SCENARIOS=tuple(f"HITCH-{n:02}" for n in range(1,10))+("DRIVE-08","FLEET-09","ORDER-21","REF-42")
VEHICLES=INVENTORY["kb"]["evehicles"]
TRACTORS=[i for i,(_,kind,_) in enumerate(VEHICLES) if kind=="tractor"]
TRAILERS=[i for i,(_,kind,_) in enumerate(VEHICLES) if kind=="semitrailer"]
LINKS=tuple(f"LINK.{i:03}.{j:03}" for i in TRACTORS for j in TRAILERS)
RIGS=tuple(f"RIG.{i:02}.{j:02}" for i in range(26,39) for j in range(39,43))
CASES=SCENARIOS+LINKS+RIGS
MODES={"sim":CASES}
OFFSETS={
    "steam":[0x170a0e,0x15f34e,0x15f404,0x15f47b,0x15dd06,0x15b857,0x15b871,0x16aaf7,0x2a214,0x2a26e],
    "gog":[0x1700de,0x15ea5e,0x15eb14,0x15eb8b,0x15d456,0x15af67,0x15af81,0x16a207,0x2a2f4,0x2a34e],
}
LIMITS=[30000000,100000000,300000,200000,3000000,2356194,785398,10000,1200,5000]


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"hitch")


def limits(root,ed):
    known,_,match,_,real,_=image(root/"king.exe",ed)
    ops=("dc15","d81d","dc1d","dc1d","d81d","dc1d","dc1d","dc05","dc1d","dc1d")
    values=[]
    for i,p in enumerate(OFFSETS[ed]):
        match(p-2,ops[i])
        value=real(p,"<f" if i in (1,4) else "<d")
        values.append(round(value*(10**6 if i<7 else 1)))
    require(values==LIMITS,"reference thresholds")
    return known,values


def arc(saddle,pin,axle):
    # Reconstruct the path from the previous wheel support and the new pivot.
    body=0j
    wheel=complex(saddle-pin+axle)
    for step in range(1,121):
        angle=step*.008
        forward=complex(math.cos(angle),math.sin(angle))
        body+=.1*forward
        joint=body+saddle*forward
        rear=(joint-wheel)/abs(joint-wheel)
        wheel=joint+(axle-pin)*rear
    centre=joint-pin*rear
    return angle-math.atan2(rear.imag,rear.real),centre.real,centre.imag


def reference(root,ev):
    tech=(root/"vehicle.tech").read_bytes()
    def raw(i,offset,fmt="f"):
        return struct.unpack_from("<"+fmt,tech,57+i*2416+offset)[0]
    def name(i,offset):
        return raw(i,offset,"30s").split(b"\0")[0].decode("cp1251")
    entries=re.split(rb"\(\s*vehicle\s+",ev.read_bytes())[1:]
    require(len(entries)==len(VEHICLES),"vehicle count")
    models={name(i,2342).lower():i for i in range(26,43)}
    catalog={}
    for i in TRACTORS+TRAILERS:
        key,model=re.match(rb'(\S+)\s+"([^"]+)"',entries[i]).groups()
        require(key.decode()==VEHICLES[i][0],"EVehicles order")
        catalog[i]=models[model.decode().lower()]
    links=[]
    for i in TRACTORS:
        offered=set(re.findall(rb"[A-Za-z0-9_]+",entries[i]))
        for j in TRAILERS:
            links.append([i,j,catalog[i],catalog[j],int(VEHICLES[j][0].encode() in offered)])
    model=root/"COMMON"/"TRUCKS.B3D"
    data=model.read_bytes()
    wheels={k:struct.unpack_from("<3f",data,start+76) for depth,k,kind,start in b3d(model)[0]
            if not depth and kind==24 and "Wheel" in k}
    def mount(i):
        _,axle,z=wheels[name(i,2302)+"Wheel0Space"]
        offset=2000 if i<39 else 2012
        require(raw(i,offset)==0,"off-centre mount")
        return raw(i,offset+4),raw(i,offset+8)+raw(i,100)-z,axle
    rigs={}
    for i in range(26,39):
        sa,ha,_=mount(i)
        for j in range(39,43):
            king,hb,axle=mount(j)
            pin=king+raw(i,2048)
            capacity=raw(i,272)
            ok=abs(ha-hb)<=.3
            expected=[i,j,8 if ok else 6,sa,pin,axle,ha,hb,int(j==41),raw(j,280)*raw(j,284),capacity,
                      raw(i,96)+raw(j,96),raw(i,200)+raw(j,200)]
            if ok:
                load=(raw(j,96)+capacity*.85)*(raw(j,40)-axle)/(king-axle)
                expected.extend([load,*arc(sa,pin,axle)])
            rigs[i,j]=[x if n in (0,1,2,8) else 1e6*x for n,x in enumerate(expected)]
    return links,rigs


def fleet(program,root,ev,thresholds):
    links,expected=reference(root,ev)
    p=subprocess.run([fleet_program(program),"--fleet",root,ev],capture_output=True,timeout=12)
    require(not p.returncode and not p.stderr,("fleet",p.returncode,p.stderr[:200]))
    out=p.stdout.decode().splitlines()
    require(len(out)==1+len(LINKS)+len(RIGS) and out[0]=="l "+" ".join(map(str,thresholds)),
            "missing combinations or threshold drift")
    require(out[1:1+len(LINKS)]==["v "+" ".join(map(str,line)) for line in links],"catalog restrictions")
    rigs=[]
    for key,line in zip(expected,out[1+len(LINKS):]):
        row=[int(v) for v in line.split()[1:]]
        require(line.startswith("p ") and len(row)==len(expected[key]),("incomplete chassis",key))
        for n,(value,want) in enumerate(zip(row,expected[key])):
            require(abs(value-want)<=.5001,("wrong chassis or path",key,n,value,want))
        rigs.append(row)
    return dict(links=len(links),listed=sum(x[-1] for x in links),catalog=fingerprint(links),
                rigs=len(rigs),fits=sum(r[2]==8 for r in rigs),path=fingerprint(rigs),
                excluded=[r[:2] for r in rigs if r[2]!=8],steps=sum(120 for r in rigs if r[2]==8))


# chassis, trailer, unladen combination, payload, solo tractor, withdrawal
DRIVES={
    "pickup":(26,39,9265,16150,7265,-1211685528),
    "depot":(26,39,9265,16150,7265,-1211685528),
    "storm":(37,40,16000,17000,12000,-1243163121),
    "platform":(31,42,7100,10200,5100,-962950013),
}


def drive(program,root,goods,profile,scene,accept):
    cab,rear,empty,kg,solo,charge=DRIVES[scene]
    pickup=scene=="pickup"
    args=[program,"--data",root,"--goods",goods,"--depot",profile,str(cab),"--from","0401",
          "--seed","1","--face-gate","0402","--player","--hud","--solo"]
    if pickup:
        args+=["--pickup-trailer",str(rear),"--trailer-gap-mm","14000"]
        commands=["T","X","360 Up Centre","T","T","T","240 Down Centre","X","180 Up Left","Num-"]
    else:
        args+=["--trailer",str(rear)]
        commands=["Num+","T","T","180 Up Left","100 Down Centre","Num-"]
    def run(lines,*extra,rc=3):
        p=subprocess.run([*args,*extra],input=("\n".join(lines)+"\n").encode(),capture_output=True,timeout=12)
        require(p.returncode==rc and not p.stderr,(scene,p.returncode,p.stderr[:220]))
        return [json.loads(k) for k in p.stdout.splitlines()]
    rows=run(commands)
    require(len(rows)==len(commands)+1,"missing states")
    if pickup:
        start,miss,reverse,near,loaded,loose,linked,brake,forward,bend,end=rows
        require(miss["trailer"]["result"]==5 and near["trailer"]["waiting"] and
                not near["manifest"]["lines"] and near["trailer"]["cargo_kg"]==kg and
                reverse.get("reverse") and near["gear"]==0 and near["speed_m_s"]<-3 and
                8<math.dist(near["xyz"],start["xyz"])<9 and brake["speed_m_s"]==0 and
                not forward.get("reverse") and forward["gear"]==1 and bend["speed_m_s"]>2,
                "miss, reverse, brake, select forward")
    else:
        start,loaded,loose,linked,bend,brake,end=rows
        require(start["trailer"]["attached"] and not start["trailer"]["cargo_kg"] and
                0<=brake["speed_m_s"]<bend["speed_m_s"],"empty trailer, braking")
    states=[start,loaded,loose,linked,bend]
    lamps=[s["hud"]["hitch"] for s in states]
    masses=[s["manifest"]["mass_kg"] for s in states]
    require(lamps==[0 if pickup else 1,1,2,1,1] and
            masses==[solo if pickup else empty,empty+kg,solo,empty+kg,empty+kg],"HUD or mass")
    line=loaded["manifest"]["lines"][0]
    require(line["accepted"]==(363 if pickup else 0) and line["deadline"]==63417+line["accepted"] and
            line["ticket"]==33 and line["town"]==8 and all(s["manifest"]["lines"]==[line] for s in states[1:]),
            "cargo or deadline changed")
    for s in states[1:]:
        t=s["trailer"]
        require(t["cargo_kg"]==kg and t["attached"]==(s is not loose) and t["supports_down"]==(s is loose)
                and s["on_board_kg"]==(0 if s is loose else kg) and bool(s["hud"]["order"])==t["attached"],
                "ownership and supports")
        if t["attached"]:
            require(abs(t["tractor_axles_kg"]+t["trailer_axles_kg"]-empty-kg)<.0001 and
                    abs(t["tractor_axles_kg"]-solo-t["saddle_kg"])<.0001,"load imbalance")
    require(.02<bend["trailer"]["angle"]<1 and
            abs(bend["yaw"]-bend["trailer"]["yaw"]-bend["trailer"]["angle"])<1e-8 and
            not bend["trailer"]["contacts"] and end["transaction_micro"]==charge and
            len(end["manifest"]["receipts"])==1 and end["manifest"]["receipts"][0]["outcome"]=="forfeited",
            "articulation or charge")
    result=dict(masses=masses,lamps=lamps,accepted=line["accepted"],deadline=line["deadline"],
                bend_urad=round(bend["trailer"]["angle"]*1e6),events=end["events"],debit=end["transaction_micro"])
    if accept:
        saves=[]
        for index in ([3,5,9] if pickup else [4]):
            checkpoint=rows[index]["tick"]
            dest=profile.with_name(f"{scene}-{checkpoint}.rhtt")
            run(commands[:index],"--save",dest,"--at",str(checkpoint),rc=0)
            resumed=run(commands[index:],"--resume",dest)
            def stable(r):
                return {k:v for k,v in r.items() if k not in ("run_us","setup_us","peak_rss_bytes")}
            require(dest.read_bytes()[:4]==b"RHTT" and [stable(r) for r in resumed]==[stable(r) for r in rows[index:]],
                    ("replay drift",scene,checkpoint))
            saves.append([checkpoint,dest.stat().st_size,digest(dest)])
        result["saves"]=saves
    return result


def scenes(program,tables,root,ed,source=None,accept=True):
    goods=tables/"merchandise.txt"
    ev=tables/"evehicles.txt"
    require(digest(goods)==ref.load(SOURCE)["inputs"]["goods"],"unsupported table")
    known,thresholds=limits(source or root,ed)
    blob,_=supply(list(archived(ed)),goods)
    with TemporaryDirectory() as folder:
        profile=Path(folder)/"stock.rhto"
        profile.write_bytes(blob)
        result=dict(tech=digest(root/"vehicle.tech"),trucks=digest(root/"COMMON"/"TRUCKS.B3D"),stock=digest(profile),
                    ev=digest(ev),game=known,limits=thresholds,fleet=fleet(program,root,ev,thresholds))
        for scene in DRIVES:
            result[scene]=drive(program,root,goods,profile,scene,accept)
        return result


def verdict(case):
    return "match" if case=="REF-42" else "internal"


def audit(data,matrix=False):
    require(data["run"] in (RUN,LEGACY) and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC,"hitch builds")
    require({"search_nearest","remove_empty","wrong_owner","takeover","height_equal","direction_outside",
             "distance_over","jackknife","break_equal","break_roll","wall","reverse_lockout","loose_expiry",
             "late_rejoin","rejoin_finish","take_timer","take_deliver","rear_wheels","axle_load",
             "save_turn","save_loose","save_approach","save_wrong_magic"}<=set(data["cases"]),"missing branches")
    require(data["hitch"]==ref.load(SOURCE)["inputs"]["goods"],"wrong table")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    boards=ref.load(ref.EVIDENCE/"depots-reht2.json")["results"]
    journals=[]
    for ed,result in data["results"].items():
        s=result["hitch"]
        files=ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]
        require(s["tech"]==files["vehicle.tech"] and s["game"]==files["king.exe"] and s["limits"]==LIMITS
                and s["stock"]==boards[ed]["depots"]["stock"]
                and s["ev"]=="811cd904268fa1d8534d0d6c4c5a25ad5b31a8424bd662c76131325215b7ce87"
                and s["trucks"]=="67368ebf7c98b419c3034559e93eb10d10a455a5a4c54d1f1b87df5d6eb992f1",
                "hitch inputs")
        f=s["fleet"]
        require(f["links"]==len(LINKS)==572 and f["rigs"]==len(RIGS)==52 and f["listed"]==484 and
                f["steps"]==4440 and f["fits"]==37 and
                f["excluded"]==[[i,j] for i in range(26,39) for j in range(39,43) if (i==37)!=(j==40)]
                and f["catalog"]=="7a15a3b6535030c1170e57c4f5989276b790882c19578342504fbffd0a0dd43a"
                and f["path"]=="6c7e0fd4cecc1e791de6cabffb42d755c66e5603b2220ef7dfc5760c0ce549d5","chassis sweep")
        for mode,(_,_,empty,kg,solo,charge) in DRIVES.items():
            t=s[mode]
            pre=mode=="pickup"
            events=([[0,"offered"],[0,"approach_trailer"],[1,"hitch_refused"],[2,"reverse"],[363,"coupled"],
                     [363,"accepted"],[363,"loaded"],[364,"uncoupled"],[365,"coupled"],[606,"forward"],[787,"forfeited"]]
                    if pre else [[0,"offered"],[1,"accepted"],[1,"loaded"],[2,"uncoupled"],[3,"coupled"],[284,"forfeited"]])
            require(t["masses"]==[solo if pre else empty,empty+kg,solo,empty+kg,empty+kg] and
                    t["lamps"]==[0 if pre else 1,1,2,1,1] and t["events"]==events and t["debit"]==charge and
                    t["accepted"]==(363 if pre else 0) and t["deadline"]==(48782 if data["run"]==LEGACY else 63417)+t["accepted"] and
                    t["bend_urad"]==dict(storm=145267,platform=88400).get(mode,108367) and
                    [v[:2] for v in t["saves"]]==([[362,44],[364,48],[786,60]] if pre else [[183,44]]),
                    "hitch movement, ownership or journal")
            journals.extend(h for _,_,h in t["saves"])
    require(len(set(hashes+journals))==18 and all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes+journals),
            "missing or repeated journal or binary")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/hitch-reht2.md"
                        and r["original"]=="evidence/hitch-original.md" for r in rows),"stale hitch cells")
