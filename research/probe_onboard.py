"""Transmissions, loaded suspension travel and F3 from the same headless build."""
import json
import re
import struct
import subprocess as sp
from pathlib import Path
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from probe_depots import TARGETS, digest, fingerprint, ref, require
from probe_hitch import reference
from probe_tail import tools
from probe_wheels import profile

RUN="onboard-20261226"
ATOMIC=189
NAMES="2849361c2f0e02b147e883fd9e1c2124699ef914597b9b51deb0f5a96c09caed"
CASES=("DETAIL-01","DETAIL-06","SERVICE-08")
MODES={"sim":CASES}
SCENES={
    "steam":"6278b1a70a9c2f88d2b9901c4ae752f842e949b7f84dc2fef007b7671e9fc489",
    "gog":"5162ff5866f3d5ca116db18c4ffd3b2bbef7e922c3f5d0722ee70672871c9272",
}


def fleet_program(program):
    return probe_program(program,"onboard")


def recordings(ed):
    # Replay only the user's key transitions. The HUD samples stay here,
    # separate from input ticks and from the native test process.
    path=ref.EVIDENCE/f"ref0-{ed}.json"
    doc=ref.load(path)
    trials=[]
    for group,run in doc["runs"].items():
        if run["mode"]!="sim":
            continue
        for index,one in enumerate(run["passes"]):
            frames={(kind,key):((a+b)*120+1000000)//2000000
                    for kind,key,a,_,b,_ in one["commands"]}
            start=frames["keydown","Up"]
            end=frames["keyup","Up"]
            brake=frames["keydown","Down"]
            full=("keydown","Control_L") in frames
            if full:
                require(frames["keydown","Control_L"]<start and frames["keyup","Control_L"]>=end,
                        "unexpected timing of the modifier")
            ticks=[int(full),start,end-start,brake-end,frames["keyup","Down"]-brake]
            samples=one["changes"]
            observed=max(x[3] for x in samples)
            require(samples[0][-1]==samples[-1][-1]=="N" and not samples[-1][3],"original not stationary")
            gears=[next((x[3] for x in samples if x[5]==str(g)),None) for g in (1,2,3)]
            trials.append(dict(name=f"{group}/{index}",keys=ticks,peak=observed,first=gears))
    require(len(trials)==12 and sum(x["keys"][0] for x in trials)==5,"missing pedal runs")
    return doc,trials,digest(path)


def exercise(program,root,vehicles,grip,trials):
    commands="".join(" ".join(map(str,x["keys"]))+"\n" for x in trials)
    proc=sp.run([fleet_program(program),"--scan",root,grip],input=commands.encode(),
                timeout=45,capture_output=True)
    require(not proc.returncode and not proc.stderr,("power train",proc.returncode,proc.stderr[:250]))
    cab,pin,rejected,old,new=[],[],[],[],[]
    for line in proc.stdout.decode().splitlines():
        kind,*numbers=line.split()
        group={"cab":cab,"pin":pin,"rejected":rejected,"run":old,"tyres":new}[kind]
        group.append(list(map(int,numbers)))
    # An independent B3D pivot scan determines which pairs can hitch and
    # what static mass they transmit. Submitted loads never come from the C++ result.
    _,rigs=reference(root,vehicles)
    tech=(root/"vehicle.tech").read_bytes()
    def raw(i,offset,fmt="f"):
        return struct.unpack_from("<"+fmt,tech,57+i*2416+offset)[0]
    require(len(cab)==39 and [row[0] for row in cab]==list(range(39)),"missing chassis")
    for slot,*gears in cab:
        require(len(gears)==8 and all(0<g<raw(slot,144,"I") for g in gears),"gear outside TECH")
    refused=[list(k) for k,v in rigs.items() if v[2]==6]
    require(rejected==refused and len(rejected)+len(pin)==len(rigs)==52,"pin compatibility")
    require([r[:2] for r in pin]==[list(k) for k,v in rigs.items() if v[2]==8],"saddle order")
    for tractor,towed,passive,level,trim in pin:
        mass=raw(towed,96)
        payload=raw(tractor,272)
        saddle=rigs[tractor,towed][13]/1.e6*(mass+payload)/(mass+.85*payload)
        travel=min(150,109*saddle/raw(tractor,96))
        require(abs(380-passive-travel)<.51 and abs(trim-travel)<.51 and level==380,
                ("self-levelling",tractor,towed,passive,level,trim,travel))
    require(len(old)==len(new)==len(trials),"missing launch or control")
    for trial,basic,physical in zip(trials,old,new):
        for result in (basic,physical):
            require(result[1:-2:3]==[2,1,3,1,4,1,3,1,2,1] and result[-1]==0,
                    ("engagement or stop",result))
        trial.update(simple=basic[-2],actual=physical[-2],delta=physical[-2]-trial["peak"],
                     shifts=[physical[i:i+3] for i in range(0,len(physical)-2,3)])
    return dict(transmission=cab,attached=pin,refused=rejected,tests=trials)


def scenes(program,tables,root,ed,source=None,accept=False):
    doc,tests,ref_hash=recordings(ed)
    vehicles=tables/"evehicles.txt"
    _,raw=profile(source or root,ed)
    exe=tools(program)["trip"]
    with TemporaryDirectory(prefix="reht2-onboard-") as tmp:
        folder=Path(tmp)
        grip=folder/"grip.rhtg"
        grip.write_bytes(raw)
        out=exercise(program,root,vehicles,grip,tests)
        out.update(grip=digest(grip),fleet=digest(vehicles),names=digest(tables/"vd.txt"),source=ref_hash)
        def drive(ticks,*opts):
            args=[exe,"--headless","--data",root,"--tables",tables,
                  "--world","--job","0302","0900","AUTO_MECCANO","--vehicle",21,"--mute","--lite",
                  "--quality",2,"--instruments","--grip",grip,"--ticks",ticks,*opts]
            p=sp.run(list(map(str,args)),capture_output=True,timeout=70)
            require(not p.returncode and not p.stderr,(ed,p.returncode,p.stderr[:250]))
            return json.loads(p.stdout)
        start=("--keys-at",1,"UP,CTRL")
        view=("--layout",ed)
        out["start"]=drive(1,*view,*start,"--page",3)["instruments"]
        compare(out,doc)
        if accept:
            whole,cut,split=(folder/(name+".rhtu") for name in ("whole","cut","split"))
            regular=drive(225,*view,*start,"--run-save",whole)
            a=drive(108,*view,*start,"--run-save",cut)
            b=drive(117,*view,"--run-load",cut,"--run-save",split)
            require(a["ticks"]==108 and b["ticks"]==regular["ticks"]==225 and
                    regular["job"]==b["job"] and regular["instruments"]==b["instruments"] and
                    whole.read_bytes()==split.read_bytes(),"power history lost after RHTU")
            alternate=drive(225,*view,*start,"--mph","--language","en" if ed=="steam" else "ru",
                            "--currency","EUR" if ed=="steam" else "USD")
            require(regular["job"]==alternate["job"] and regular["speed"]==alternate["speed"],
                    "changing the units affected the trajectory")
            out.update(normal=regular["instruments"],alternate=alternate["instruments"],
                       speed_mm_s=round(regular["speed"]*1000),journal=digest(split))
            check(out,ed)
        return out


def compare(out,doc):
    rows=out["start"]["rows"]
    order,initial=doc["order"],doc["initial"]
    symbol="€" if doc["currency"]=="EUR" else "$"
    require(out["start"]["title"]=="F3 / "+initial["vehicle"],"vd label differs")
    require(out["start"]["unit"]=="kmh" and out["start"]["speed"]==initial["kmh"] and
            out["start"]["gear"]==initial["gear"] and len(rows)==13,"startup instruments")
    require(rows[7][1].startswith(f"{order['mass_t']:.2f} / ") and
            rows[8][1].startswith(f"{order['volume_m3']:.2f} / ") and
            rows[9][1].endswith("%02d:%02d"%divmod(order["limit_s"],60)) and
            rows[10][1].endswith(" / "+symbol+str(order["reward_max"])) and
            rows[11][1]==symbol+str(initial["value"]) and rows[12][1]==symbol+str(initial["cash"]),
            "F3 and original order disagree")
    require(rows[7][0]==("ВЕС ГРУЗА" if doc["language"]=="ru" else "WEIGHT") and
            rows[0][1].startswith("250 ") and rows[3][2]==76 and rows[7][2]==16 and rows[8][2]==64,
            "wrong instrument labels or vehicle")
    for x in out["tests"]:
        require(x["delta"]==x["actual"]-x["peak"] and x["shifts"][-1][1:]==[1,0],"peak or stop differs")
        if doc["edition"]=="steam":
            require(abs(x["delta"])<=1,("primary reference misses one display unit",x))
    require(sum(abs(x["delta"]) for x in out["tests"])<
            sum(abs(x["simple"]-x["peak"]) for x in out["tests"]),"wheel model regressed")


def check(batch,ed):
    doc,tests,ref_hash=recordings(ed)
    require(batch["source"]==ref_hash and len(tests)==len(batch["tests"]) and
            all({k:v[k] for k in t}==t for t,v in zip(tests,batch["tests"])),"changed original readings")
    compare(batch,doc)
    a,b=batch["normal"],batch["alternate"]
    require(a["unit"]=="kmh" and b["unit"]=="mph" and
            (a["speed"],b["speed"])==tuple(int(batch["speed_mm_s"]*f/1000) for f in (3.6,2.25)) and
            a["rows"][0][0]!=b["rows"][0][0] and a["rows"][12][1][0]!=b["rows"][12][1][0] and
            a["rows"][12][1][1:]==b["rows"][12][1][1:] and a["gear"]==b["gear"] and
            a["ride_mm"]==b["ride_mm"]<380,"presentation drift")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "incomplete instrument suite")
    bins=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        bins.extend(group.values())
    require(len(set(bins))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in bins),"trip hashes")
    require(data["onboard"]==ref.load(ref.EVIDENCE/"crossing-reht2.json")["crossing"],"goods changed")
    for ed,result in data["results"].items():
        require(set(result)=={"onboard"},"wrong series")
        batch=result["onboard"]
        require(fingerprint(batch)==SCENES[ed],"altered longitudinal or F3 measurements")
        check(batch,ed)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,"sim",platform) for case in CASES for ed in ("steam","gog") for platform in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/onboard-reht2.md" and
                        r["original"]=="evidence/onboard-original.md" for r in rows),"stale instrument scenarios")
