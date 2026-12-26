"""Roadside population, independent F8 comparisons and short interactive orders."""
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from probe_depots import ARCHIVE, PRODUCTS, TARGETS, archived, digest, fingerprint, ref, require, supply
from probe_incidents import image
from probe_roadworks import group
from probe_shift import same, tools
from probe_traffic_targets import catalogue
from reference.waybill import anm, xai

RUN="roadside-20261226"
ATOMIC=200
NAMES="56719dbb6f2420a8de4ecd1339e39a1a6e1b8c00708af0c00ce641f969fa8d08"
CASES=("REF-66","REF-67","REF-68","REF-69","REF-70","CUT-16","ORDER-20",
       "ORDER-47","ORDER-48","ORDER-49","HITCH-10","HITCH-11","HITCH-12","HITCH-13",
       "FLEET-13","FLEET-14","HUD-38","SAVE-48","SAVE-49","FLOW-34","FLOW-35",
       "FLOW-36","FLOW-37")
MODES={"sim":CASES}
ROLES={16:"marker",32:"empty",64:"crate",96:"loaded",128:"parked"}
PADS=["pos_hidden","pos_base","pos_road","pos_parking"]
TYPES=dict(marker=0,empty=1,crate=0,loaded=2,parked=3)
CENSUS=[10,28,10,10]
LIMITS=[20,30,1200,900,2000]
INPUTS={"steam":[161,6251,365],"gog":[143,5559,318]}


def verdict(case):
    return "match" if case.startswith("REF-") else "internal"


def fleet_program(program):
    return probe_program(program,"roadside")


def constants(path,ed):
    sha,_,_,ptr,real,_=image(path,ed)
    data=path.read_bytes()
    places=[0x1d46f,0x1d7e7,0x1dc1e,0x1e7d6]
    limits=[0x170c7e,0x170a0e,0x2a214,0x2a324,0x2a366]
    if ed=="gog":
        places=[i+0xf0 for i in places]
        limits=[0x17034e,0x1700de,0x2a2f4,0x2a404,0x2a446]
    keys=[data[ptr(i):ptr(i)+16].split(b"\0")[0].decode("ascii") for i in places]
    values=[real(i,"<f" if j==0 else "<d") for j,i in enumerate(limits)]
    require(values==LIMITS and keys==PADS,"unrecognized roadside constants")
    return sha,values


def observations(ed):
    """Deduplicate *before* predicting cost. Repeated saves are not extra routes."""
    frames,parked,excluded=0,0,0
    identifiers=set()
    times={}
    positions={}
    counts=Counter()
    models={}
    saves=[]
    for save in sorted((ARCHIVE/"lab").glob(ed+"-*/*.pl1"),key=lambda p:p.as_posix().lower()):
        raw=save.read_bytes()
        saves.append([save.parent.name,save.name,hashlib.sha256(raw).hexdigest()])
        actors=anm(raw)
        frames+=1
        kinds=Counter()
        nodes=set()
        ids=set()
        for row in group(xai(raw),b"PRSS",b"PRNT"):
            flag,_,_,node,uid,x,y,z=struct.unpack_from("<5i3d",row)
            require(flag in (*ROLES,1152) and len(row)=={32:349,64:137,96:469}.get(flag,89),
                    ("unknown present",flag,len(row)))
            if flag==1152:
                excluded+=1
                continue
            require(uid not in ids and node not in nodes,"overlap in PRSS")
            ids.add(uid)
            nodes.add(node)
            role=ROLES[flag]
            kinds[role]+=1
            old=positions.setdefault((role,node),(x,y,z))
            require(math.dist(old,(x,y,z))<=.001,"moved RNOD")
            if flag&32:
                variant,=struct.unpack_from("<i",row,97)
                require(147<=variant<=157 and 101000<=uid<=101037,"unknown trailer")
                if flag==96:
                    goods,target,base=struct.unpack_from("<3i",row,345)
                    quantity,price=struct.unpack_from("<2d",row,389)
                    seconds,kind,metres=struct.unpack_from("<dId",row,429)
                    require((base,quantity,price,kind)==(-1,0.,0.,2) and 100<=metres<=100000,"premature price")
                    require(0<=goods<len(PRODUCTS) and ("fuel" in PRODUCTS[goods][1])==(15<=target<=28),
                            "unexpected fuel receiver")
                    require(times.setdefault((role,node,target),(seconds,metres))==(seconds,metres),"changed time")
                continue
            spot,=struct.unpack_from("<i",row,85)
            at=actors.find(struct.pack("<II",uid,3))
            require(at>=0 and 0<=spot<=57,"missing ANM")
            model=actors[at+139:at+165].split(b"\0")[0].decode("ascii")
            require(models.setdefault(spot,model)==model,"ambiguous visual model")
            if flag==64:
                goods,base,target,empty,seconds=struct.unpack_from("<3i2d",row,97)
                require(spot==56 and 0<=goods<len(PRODUCTS) and base==-1 and empty==0 and 0<=target<11 and seconds>0,
                        "invalid crate")
                require(times.setdefault((role,node,target),(seconds,None))==(seconds,None),"changed crate")
            elif flag==16:
                require(spot==57,"unexpected secondary model")
            else:
                parked+=1
                require(spot<56,"parking role")
        require([kinds[k] for k in list(ROLES.values())[:4]]==CENSUS,"changed count in original")
        counts[kinds["parked"]]+=1
        identifiers.update(ids)
    require([frames,parked,excluded]==INPUTS[ed] and len(times)==20,"incomplete F8 sample")
    return (dict(saves=fingerprint(saves),frames=frames,parked=parked,rollers=excluded,ids=len(identifiers),
                 parked_counts=sorted([n,k] for n,k in counts.items())),positions,models,times)


def validate_world(world,sites):
    objects=world["objects"]
    require(world["sites"]==189 and len(objects)==world["spawned"]==98 and not world["removed"],"initial population")
    require(len({o[0] for o in objects})==len({o[1] for o in objects})==98,"duplicate spawn")
    require([world[r] for r in ROLES.values()]==CENSUS+[40],"world inventory")
    for uid,node,kind,model,goods,target,x,y,z in objects:
        pad,point=sites[node]
        require(pad==TYPES[kind] and math.dist(point,(x,y,z))<=.001,"world placement")
        if kind=="loaded":
            require((15<=target<=28)==("fuel" in PRODUCTS[goods][1]),"bad fuel order")
        if kind=="crate":
            require(target<11 and model==56,"hidden object")
    return fingerprint([o[:6] for o in objects])


def survey(program,root,source,ed,world,full):
    native=fleet_program(program)
    nodes,_,ways=catalogue(source/"ENV")
    sites={i:(k,xyz) for i,(flag,_,name,xyz) in enumerate(nodes)
           for k,prefix in enumerate(PADS) if flag==1 and name.startswith(prefix+"_")}
    result=dict(way=ways,inventory=validate_world(world,sites))
    if not full:
        return result
    sha,limits=constants(source/"king.exe",ed)
    sampled,positions,models,orders=observations(ed)
    # No financial terms or timing data in the route request.
    pairs=[(n,t) for n,(pad,_) in sites.items() if pad in (0,2)
           for t in (list(range(11))+(list(range(15,29)) if pad==2 else []))]
    clock=[(metres,seconds) for seconds,metres in orders.values() if metres is not None]
    requests="".join(f"R {n} {t}\n" for n,t in pairs)+"".join(f"T {m:.17g}\n" for m,_ in clock)
    proc=subprocess.run([native,"--survey",root],input=requests,text=True,capture_output=True,timeout=60)
    require(proc.returncode==0 and not proc.stderr,("bad survey",proc.returncode,proc.stderr[:160]))
    scanned,aliases,distances,seconds={},{},{},[]
    local={}
    measured=None
    for line in proc.stdout.splitlines():
        k,*a=line.split()
        if k=="S":
            scanned[int(a[0])]=(int(a[1]),tuple(map(float,a[2:5])))
            local[int(a[0])]=int(a[5])
        elif k=="V":
            aliases[int(a[0])]=a[1]
        elif k=="R":
            distances[int(a[0]),int(a[1])]=int(a[2])
        elif k=="T":
            seconds.append(float(a[0]))
        elif k=="L":
            measured=list(map(float,a))
        else:
            raise ValueError("unexpected report")
    require(set(sites)==set(scanned) and len(aliases)==58 and measured==limits,"incomplete native survey")
    for i,(kind,point) in sites.items():
        require(scanned[i][0]==kind and math.dist(scanned[i][1],point)<=.001,"wrong RNOD index")
    for (role,node),pos in positions.items():
        require(scanned[node][0]==TYPES[role] and math.dist(scanned[node][1],pos)<=.001,"wrong archived position")
    require(all(aliases[k]==v for k,v in models.items()),("ANM mismatch",[(k,v,aliases[k]) for k,v in models.items() if aliases[k]!=v]))
    require(len(seconds)==len(clock)==10 and all(abs(x-y)<=1e-8 for x,(_,y) in zip(seconds,clock)),"trailer timing")
    require(len(pairs)==len(distances)==1232 and set(pairs)==set(distances),"missing direction")
    rows=[]
    for (role,node,t),(s,m) in sorted(orders.items()):
        expected=round((s*10 if m is None else m)*1000)
        rows.append([role,node,t,expected,distances[node,t]])
    missed=[[a,b] for (a,b),length in distances.items() if length<0]
    blocked=[[n,t] for n,t in pairs if local[n] & (1<<t)]
    require(missed==blocked,"bad local destination filter")
    result["blocked"]=blocked
    result.update(game=sha,limits=measured,sites=[sum(s[0]==k for s in scanned.values()) for k in range(4)],
                  **sampled,positions=len(positions),models=len(models),aliases=fingerprint(models),
                  seconds=sorted([round(x*1000000),round(y*1000000)] for x,(_,y) in zip(seconds,clock)),
                  routes=rows,requests=len(pairs),unavailable=missed,
                  network=fingerprint([[n,t,distances[n,t]] for n,t in pairs]))
    return result


def scenes(program,tables,root,ed,source=None,accept=False):
    binary=tools(program)["trip"]
    flags=["--data",root,"--headless","--lite","--mute","--world","--quality",2,
           "--career","0104","--seed",38,"--tables",tables,"--free"]
    samples=[
        ("world",21,0,"--list-finds"),
        ("crate",21,231000,""),
        ("empty",26,101000,""),
        ("loaded",26,101029,""),
        ("lorry",21,101029,"--business 1 hitch"),
        ("tractor",26,231000,"--business 1 collect"),
        ("package",21,231004,"--keys-at 1 NUM+,UP --keys-at 2 UP"),
        ("return",26,101000,"--keys-at 1 T --keys-at 4 T --keys-at 8 DOWN --keys-at 10 T --keys-at 15 DOWN --keys-at 20 T"),
        ("tanker",26,101036,"--keys-at 1 T,UP --keys-at 2 UP"),
        ("cancel",26,101029,"--business 1 hitch --business 4 drop --business 10 hitch"),
        ("forfeit",21,231007,"--business 1 collect --business 4 drop --business 9 collect"),
    ]
    with TemporaryDirectory(prefix="reht2-yard-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
        def run(slot,serial,keys,ticks,*extra,invalid=None):
            start=["--near-find",serial] if serial else []
            args=(*flags,"--supply",stock,"--vehicle",slot,*start,*keys.split(),"--ticks",ticks,*extra)
            p=subprocess.run([binary,*map(str,args)],capture_output=True,timeout=60)
            if invalid:
                require(p.returncode==2 and invalid in p.stderr and not p.stdout,("expected error",invalid,p.stderr[:90]))
                return
            require(not p.returncode and not p.stderr,(ed,slot,serial,keys,p.returncode,p.stderr[:180]))
            d=json.loads(p.stdout)
            require(d["ticks"]==d["roadside"]["clock"]==d["company"]["clock"] and d["slot"]==slot,
                    "clocks or vehicle changed")
            return d
        def split(trial):
            name,slot,serial,first,after=trial
            cut=12
            a,b,c=(folder/(name+suffix+".rhtk") for suffix in ("-start","-tail","-whole"))
            prefix=run(slot,serial,first,cut,"--run-save",a)
            if name=="tow":
                run(slot,101030,"",2,"--run-load",a,invalid=b"incompatible career journal")
            resumed=run(slot,serial,after,28,"--run-load",a,"--run-save",b)
            full=run(slot,serial,first+" "+after,40,"--run-save",c)
            same(resumed,full)
            require(b.read_bytes()==c.read_bytes() and
                    all(resumed.get(k)==full.get(k) for k in ("roadside","career","controls")),"RHTK split mismatch")
            data=a.read_bytes()
            return name,prefix,full,[data[:4].decode(),data[4],cut,full["ticks"]]
        splits=[
            ("tow",26,101029,"--keys-at 1 T,UP","--keys-at 13 T,UP --keys-at 16 UP,CTRL"),
            ("box",21,231000,"--keys-at 1 ENTER,UP --keys-at 2 UP","--business 17 collect --keys-at 20 UP,CTRL"),
            ("detach",26,101029,"--business 1 hitch --business 4 hitch","--business 14 hitch"),
        ]
        if not accept:
            samples=[samples[i] for i in (0,6,7,8)]
        with ThreadPoolExecutor(max_workers=3) as pool:
            jobs={key:pool.submit(run,slot,obj,keys,40 if keys else 2) for key,slot,obj,keys in samples}
            tapes=[pool.submit(split,s) for s in splits] if accept else []
            world=jobs.pop("world").result()["roadside"]
            result={"source":survey(program,root,source or root,ed,world,accept)}
            for key,job in jobs.items():
                result[key]=sample(job.result())
            if accept:
                result["resume"]=[]
                for task in tapes:
                    name,prefix,total,record=task.result()
                    result[name]=sample(total)
                    result["resume"].append(record)
                    if name=="detach":
                        result["uncoupled"]=sample(prefix)
                run(26,999999,"",1,invalid=b"unknown roadside object")
    check(result,accept)
    return result


def sample(d):
    r,j,c=d["roadside"],d["job"],d["career"]
    rig=r.get("rig",{})
    require(r["clock"]==d["ticks"] and r["removed"]==r["collected"] and
            r["spawned"]-r["removed"]==sum(r[name] for name in ROLES.values()),
            ("unbalanced inventory",r))
    if r["offer"]:
        require(c["ticket"]>=1<<63 and j["ahead"]==1 and not j["rivals"] and j["winner"]==-1
                and not j["credit_micro"] and c["due"]==j["deadline"] and j["gross_micro"]>0,
                ("invalid offer",c["ticket"],c["due"],j["deadline"]))
    return dict(panel=[r["title"],r["hint"],r["models"]],
                inventory=[r["collected"],r["released"],r["crate"],r["empty"],r["loaded"]],
                rig=[rig.get("serial",0),rig.get("attached",0),rig.get("indicator",0)],
                job=[j["product"],j["to"],j["cargo"],j["mass_kg"],j["deadline"],j["gross_micro"]] if r["offer"] else [],
                cash=d["company"]["cash"],actions=[x["result"] for x in c["log"] if x["action"]!="drive"])


def check_sources(ed,x):
    require(isinstance(x,dict),"missing reference data")
    require(x["game"]==ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"]
            and x["way"]=="85b2f8b7566202dd5e7722446c826f8c86acf036849e8ade7bd72ee58a0b7379"
            and x["inventory"]=="815ed9ccbd9b9e1745c8a7586c1f0860cdd63f9964106863ef05ab52134065f5"
            and x["limits"]==LIMITS and x["sites"]==[62,29,22,76],"inputs or measured bounds")
    if ed=="steam":
        saves="bb1c7b6f7892491ca346ff45ac63d3b0cb2189733c9fee8e2b66dace0e277e79"
        aliases="7b1525958e31387e037de8a659cd943dad48d6d03ff88c4b6d1e7c6fda182f07"
        counted=[133,58,122,[[37,23],[38,60],[40,78]]]
    else:
        saves="b6eb14a9968d7b5d625b88548858caf04df78d9ae9ded299b53db870ffb926be"
        aliases="8aa927ece2e44c123237ef0376c24d89ad3c7e1c6f6498e66f331790835e248f"
        counted=[127,56,120,[[37,25],[38,43],[40,75]]]
    require(x["saves"]==saves and x["aliases"]==aliases and
            [x["positions"],x["models"],x["ids"],x["parked_counts"]]==counted and
            [x["frames"],x["parked"],x["rollers"]]==INPUTS[ed],"archived population")
    require(x["network"]=="ecd77a46ab412b88a1595bc8e4a17e2b59bf4fe9642b0a959e442a0f6dbea7bd" and
            x["requests"]==1232 and x["unavailable"]==x["blocked"]==[[123,17],[132,18]],"directions")
    require(fingerprint(x["seconds"])=="4560d48bd5d9b62406ffe932730130224ba7771d5daa8ff33ee6cbffe895573d",
            "given length and time")
    rows=x["routes"]
    require(isinstance(rows,list) and len(rows)==20 and all(isinstance(r,list) and len(r)==5 for r in rows) and
            fingerprint([r[:4] for r in rows])=="84d1b3540a6fa2c4d564ebc5d1b2139d54606d10e2de4cdeeddcba2c2734965f"
            and all(type(r[4]) is int and abs(r[3]-r[4])<=2000 for r in rows),"independent route cost")


def check(d,full=True):
    empty=[0,0,10,28,10]
    box=[1,0,9,28,10]
    attached=[1,0,10,28,9]
    no=[0,0,0]
    def case(name,display,counts,rig,job,actions,cash=40000000000):
        require(d.get(name)==dict(panel=display,inventory=counts,rig=rig,job=job,cash=cash,actions=actions),
                ("roadside scene",name,d.get(name)))
    case("package",[0,0,0],box,no,["COMPUTER_GAMES","0100",6800,11900,203654,7091036109],["collected"])
    case("return",[27,22,3],[2,1,10,27,10],[101000,1,1],[],["coupled","released","coupled"])
    case("tanker",[27,22,1],attached,[101036,1,1],["FUEL","1900",16150,26415,45288,1660922708],["collected"])
    if not full:
        return
    case("crate",[26,20,1],empty,no,[],[])
    case("empty",[29,21,3],empty,no,[],[])
    case("loaded",[28,21,1],empty,no,[],[])
    case("lorry",[28,21,1],empty,no,[],["incompatible"])
    case("tractor",[26,20,1],empty,no,[],["no_body"])
    case("cancel",[29,21,1],[1,1,10,29,9],no,[],["collected","forfeited","released"],36513597907)
    case("forfeit",[13,13,0],box,no,[],["collected","forfeited","missing"],36098269618)
    cake=["C_CAKES","0600",1215,10480,201785,3269621725]
    case("tow",[27,22,1],attached,[101029,1,1],cake,["collected"])
    case("detach",[27,22,1],[1,1,10,28,9],[101029,1,1],cake,["collected","released","coupled"])
    case("uncoupled",[30,21,1],[1,1,10,28,9],[101029,0,2],
         [*cake[:2],0,7265,*cake[4:]],["collected","released"])
    case("box",[0,0,0],box,no,["C_CHOCOLATES","0800",6800,11900,149235,2013489855],["collected","loaded"])
    require(d.get("resume")==[["RHTK",v,12,40] for v in (3,3,1)],"incomplete resume checks")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong roadside cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"roadside binaries")
    require(data["roadside"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        require(set(result)=={"roadside"},"unexpected scene")
        d=result["roadside"]
        require(d.get("source") and isinstance(d["source"],dict),"missing sources")
        check_sources(ed,d["source"])
        check(d)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/roadside-reht2.md"
                        and r["original"]=="evidence/roadside-original.md" for r in rows),"stale roadside cells")
