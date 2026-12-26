"""Independent observations of carrier identities and paint links, plus live headless careers."""
import hashlib
import json
import re
import subprocess as sp
from collections import Counter
from pathlib import Path
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from probe_depots import TARGETS, archived, digest, fingerprint, ref, require, supply
from probe_haulage import ARCHIVE, SERIES, SOURCE, manifests, xai

RUN="population-20261226"
ATOMIC=153
NAMES="8215a1a083ca718ced85dc3600f5df5f672ba771c28c55aa9a4d300dff316319"
CASES=("REF-88","REF-89","REF-90","FLEET-12","FLEET-16","FLEET-17","ART-17","ART-18","ART-19",
       "RIVAL-36","RIVAL-37","RIVAL-38","HIRE-48","HIRE-49","HIRE-50","DEAL-29","FIRM-26","FIRM-27",
       "OIL-08","OIL-09","HITCH-14","SAVE-54","SAVE-55","HUD-43","FLOW-02","FLOW-49","FLOW-50")
MODES={"sim":CASES}


def verdict(case):
    if case=="REF-90":
        return "different"
    return "match" if case.startswith("REF-") else "internal"


def fleet_program(program):
    return probe_program(program,"population")


def tools(program):
    return {"trip":program.with_name("reht2_trip"+program.suffix)}


def reference(ed,root):
    history=ref.load(SOURCE)["runs"][ed]
    first=None
    frames={}
    for slug in SERIES:
        folder=ARCHIVE/"lab"/f"{ed}-{slug}"
        checkpoints=sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:]))
        paths=[folder/"load.pl1",*checkpoints,folder/"before.pl1"]
        chain=hashlib.sha256()
        for index,path in enumerate(paths):
            data=path.read_bytes()
            chain.update(hashlib.sha256(data).digest())
            rows=[r for r in manifests(xai(data),accounts=True,firms=True) if r["kind"]==2]
            ids=[(r["serial"]-99999,r["vehicle"],r.get("trailer",-1)) for r in rows]
            require([r[0] for r in ids]==list(range(2,52)),(slug,index,"carrier IDs"))
            if not index:
                require(Counter(r["activity"] for r in rows)=={257:20,4:3,0:27},"opening activities")
                require(sum("trailer" in r and r["activity"]==257 for r in rows)==8,"waiting trailers")
            if first is None:
                first=ids
            require(ids==first,(slug,index,"vehicle or trailer changed"))
        require(chain.hexdigest()==history[slug]["chain"],"unrecognised F8 chain")
        frames[slug]=[len(paths),chain.hexdigest()]
    links=None
    for quality in ("","1","2","3"):
        data=(root/"COMMON"/f"TRUCKS{quality}.RES").read_bytes()
        rows=data[data.rindex(b"MATERIALS"):].split(b"\0")
        require(rows[0]==b"MATERIALS 730","material table")
        current={}
        for i,s in enumerate(rows[1:731]):
            parts=s.split()
            if b"par" in parts:
                current[i]=int(parts[parts.index(b"par")+1])-1
        require(links in (None,current),"different material links")
        links=current
    require(len(links)==447 and all(v==i+1 for i,v in links.items()),"material links")
    starts=sorted(set(links)-set(links.values()))
    sizes=Counter()
    for i in starts:
        j=i
        while j in links:
            j=links[j]
        sizes[j-i+1]+=1
    require(sizes=={2:12,4:138,5:4,6:1},"palette")
    return dict(frames=frames,drivers=fingerprint(first),groups=[20,3,27],trailers=22,
                links=[len(links),len(starts),fingerprint(sorted(links.items()))]),first,links


def survey(program,root,tables,links):
    p=sp.run([fleet_program(program),"--sample",root,tables/"evehicles.txt"],capture_output=True,timeout=60)
    require(not p.returncode and not p.stderr,("population models",p.stderr[:220]))
    rows=[list(map(int,s.split())) for s in p.stdout.splitlines()]
    require([(r[0],r[2]) for r in rows]==[(i,k) for i in range(158) for k in range(3)],"partial fleet")
    plain={(slot,level):(n,slots) for _,slot,level,paint,n,*slots in rows if not paint}
    require(len(plain)==42*3,"unpainted chassis")
    changed=0
    for i,slot,level,paint,n,*actual in rows:
        count,slots=plain[slot,level]
        require(count==n and n>0 and actual,"missing geometry")
        for _ in range(paint):
            slots=[links.get(m,m) for m in slots]
        require(actual==slots,(i,slot,level,"paint"))
        changed+=actual!=plain[slot,level][1]
    require(changed==348,"nonzero paint without material change")
    return dict(models=len(rows),painted=changed,faces=[sum(r[4] for r in rows if r[2]==l) for l in range(3)],
                digest=fingerprint(rows)),{r[0]:r[3] for r in rows}


def scenes(program,tables,root,ed,source=None,accept=False):
    ref0,first,links=reference(ed,source or root)
    models,paints=survey(program,root,tables,links)
    result=dict(source=ref0,models=models)
    with TemporaryDirectory(prefix="reht2-population-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
        base=[tools(program)["trip"],"--data",root,"--tables",tables,"--supply",stock,"--lite",
              "--mute","--quality","2","--world","--career","0104","--seed","38","--visual-report","--headless"]

        def run(*options,ticks=7,free=True,slot=21,launch=True):
            cmd=[*base,"--vehicle",slot,"--ticks",ticks]
            if free:
                cmd.append("--free")
            if launch:
                cmd.append("--population")
            p=sp.run(list(map(str,(*cmd,*options))),capture_output=True,timeout=90)
            require(not p.returncode and not p.stderr,(ed,options,p.returncode,p.stderr[:220]))
            data=json.loads(p.stdout)
            a,c=data["career"],data["company"]
            require(a["board"]==c["clock"]==data["roadside"]["clock"],"clocks")
            pop=data["population"]
            rows=pop["drivers"]
            require([(r["id"],r["variant"]) for r in rows]==[(i,v) for i,v,_ in first],"driver variants")
            require([r["id"] for r in rows if r["trailer"]>=0]==[i for i,_,t in first if t>=0],"tractor roster")
            require(all(r["paint"]==paints[r["variant"]] for r in [*rows,*pop["visible"]]),"appearance")
            park={r["id"] for r in rows if r["stand"]>=0}
            work={r["id"] for r in rows if r["code"]}
            race={r["carrier"] for r in data["job"]["rivals"]}
            require(not (park&work or park&race or work&race) and len(park)==20,"double booking")
            require(len(work)==len([w for w in a["workers"] if w["due"]]) and
                    all(w["distance"]>0 for w in a["workers"] if w["due"]),"idle job")
            for r in rows:
                if not r["code"]:
                    continue
                bulk=r["code"]>=1101
                require(bulk==(147<=r["trailer"]<=150)==(r["cargo"]==35)==(15<=r["target"]<=28),
                        ("wrong trailer",r))
                require(r["cash"]<40000000000 or next(w["distance"] for w in a["workers"] if w["driver"]==r["id"])<5,
                        "missing operating cost")
            return data

        def summary(data):
            d=data["population"]["drivers"]
            busy=[a for a in d if a["code"]]
            waiting=[a for a in d if a["stand"]>=0]
            tanks=sorted(a["code"] for a in busy if a["cargo"]==35)
            return [len(waiting),len(busy),len(data["job"]["rivals"]),len(set(a["code"] for a in busy)),
                    sum(r["trailer"]>=0 for r in waiting),tanks]

        def state(data):
            return [data["population"],data["career"]["workers"],data["company"],data["visual"]["slots"]]

        tape,tail,whole,save,end=(folder/s for s in ("first.rhtk","tail.rhtk","whole.rhtk","early.rhtc","late.rhtc"))
        start=run("--variant",64,"--run-save",tape,"--company-save",save)
        rows=start["population"]["drivers"]
        result["opening"]=summary(start)
        result["actual"]=dict(identities=len(rows),same_rear=sum(r["trailer"]==t for r,(_,_,t)
            in zip(rows,first) if t>=0),combinations=fingerprint([(r["id"],r["trailer"]) for r in rows]),
            slots=start["visual"]["slots"],cash=start["company"]["cash"])
        grid=run("--variant",64,free=False)
        result["race"]=summary(grid)
        late=run("--business",3,"load","--variant",64)
        result["call"]=summary(late)
        require(late["career"]["loads"]==1 and late["career"]["ticket"]!=0,"missed physical pickup")
        park=run("--stand",234,"--business",1,"hire")
        v=park["population"]["visible"]
        result["waiting"]=[[r["key"],r["variant"],r["paint"],r["level"],r["faces"]] for r in v
                           if r["key"] in (234,234|0x10000000)]
        require(park["career"]["log"][-1]["result"]=="no_licence" and len(park["career"]["market"])==55,
                "hire without licence")
        if accept:
            short=run("--run-load",tape,"--run-save",tail,ticks=6,launch=False)
            full=run("--run-save",whole,"--variant",64,"--company-save",end,ticks=13)
            require(tail.read_bytes()==whole.read_bytes() and state(short)==state(full),"journal split")
            require(int.from_bytes(save.read_bytes()[4:8],"little")==15,"missing schedule in company")
            after=run("--company-load",save,ticks=6,launch=False)
            require(state(after)==state(full),"company continuation")
            result["save"]=[15,start["ticks"],short["ticks"],after["company"]["clock"],len(end.read_bytes())]
            purchases=[]
            for node in (135,158):
                trade=run("--stand",node,"--business",1,"buy","--business",3,"buy","--cash",200000)
                a=trade["career"]
                actions=[r for r in a["log"] if r["action"]=="buy"]
                require([r["result"] for r in actions]==["bought","unavailable"] and len(a["market"])==54 and
                        not any(r[0]==node for r in a["market"]),"duplicate sale")
                purchases.append([node,trade["company"]["variant"],actions[0]["delta"],
                                  trade["company"]["cash"],trade["visual"]["slots"]])
            require(purchases[0][4]==start["visual"]["slots"],"wrong finish after trade")
            result["trade"]=purchases
            tow=run("--near-find",101036,"--keys-at",1,"T,UP","--keys-at",2,"UP",slot=26)
            r=tow["roadside"]["rig"]
            result["tow"]=[r["slot"],r["attached"],tow["career"]["loads"],len(tow["warehouse_page"])]
            result["boundary"]=summary(run("--company-load",end,ticks=3588,launch=False))
    check(ed,result,accept)
    return result


def check(ed,d,accept):
    keys={"source","models","opening","actual","race","call","waiting"}
    if accept:
        keys.update(("save","trade","tow","boundary"))
    require(isinstance(d,dict) and set(d)==keys,"population sections")
    archive=ref.load(SOURCE)["runs"][ed]
    frames={k:[archive[k]["saves"],archive[k]["chain"]] for k in SERIES}
    require(d["source"]==dict(frames=frames,groups=[20,3,27],trailers=22,
            drivers="ff7adaca1377e727a0c8363f1a3c7be6e4f47ea9991f20b5f82dfcdd35c79e5a",
            links=[447,155,"a85d1a385226b0f2b8e774603f71513f96280da55f6ac8bf86f7836f669b33e6"]),
            "population references")
    require(d["models"]==dict(models=474,painted=348,faces=[197343,153508,100901],
            digest="2d00cb0530e09cc3ab1558e399ea9ec8a8a42fd753f03ef1595311e487ac4d9f"),"fleet detail")
    require(d["actual"]==dict(identities=50,same_rear=2,cash=40000000000,
            combinations="d2f55543e32c96a1ad4c8c3dc7bd1f04455464874db33f137011850cf9b85cf8",
            slots=[0,4,19,26,27,28,29,32,35,36,42,43,44,45,47,48,53,54,58,62,66,69,455,474]),
            "carrier identity or paint")
    tanks=[1101,1201,1301,1401]
    require(d["opening"]==[20,27,0,27,9,tanks] and d["race"]==[20,25,5,25,9,tanks] and
            d["call"]==[20,27,2,27,9,tanks],"driver allocation")
    require(d["waiting"]==[[234,110,3,0,1389],[268435690,147,0,0,1292]],"parked rig")
    if accept:
        require(d["save"]==[15,7,13,13,805176],"population clock or save")
        require(fingerprint(d["trade"])=="63f51b0e6bada8b5e7681fb32659682f0a0751064336b7174ae8fec4ef35265d",
                "purchase or visual refresh")
        require(d["tow"]==[41,1,1,10],"tanker pickup")
        require(d["boundary"]==d["opening"],"driver allocation after decision")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong population cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"population binaries")
    require(data["population"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        require(set(result)=={"population"},"unexpected scene")
        check(ed,result["population"],True)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/population-reht2.md"
                        and r["original"]=="evidence/population-original.md" for r in rows),"stale population cells")
