"""Gate sequence, permissions, AA terrain and short journeys on external data."""
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import json
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from coverage_inventory import b3d
from probe_depots import TARGETS, PRODUCTS, archived, digest, fingerprint, ref, require, supply
from probe_incidents import image
from probe_shift import same, tools
from probe_traffic_targets import catalogue

RUN="access-20261226"
ATOMIC=182
NAMES="7695bf4f36777614e9f2fed45a6676eb1db63e3c27a575bbd295905c7227c698"
CASES=("REF-71","REF-72","REF-73","REF-74","REF-75","ACCESS-01","ACCESS-02","ACCESS-03",
       "ACCESS-04","ACCESS-05","ACCESS-06","ACCESS-07","ACCESS-08","ORDER-23","ORDER-50",
       "CUT-10","WORLD-16","WORLD-17","HIT-18","LAW-18","HUD-39","SAVE-50","FLOW-38","FLOW-39",
       "REF-76","FLEET-15","FLOW-40")
MODES={"sim":CASES}
GATES={"room_db_018":3,"room_db_019":2,"room_db_020":1,"room_db_004":2}
GRID=193


def verdict(case):
    if case in ("REF-75","REF-76"):
        return "different"
    return "match" if case.startswith("REF-") else "internal"


def fleet_program(program):
    return probe_program(program,"access")


def rules(game,ed):
    p=game/"king.exe"
    sha,u,check,ptr,_,target=image(p,ed)
    data=p.read_bytes()
    town,action,anchor,scale,wear={
        "steam":(0x1f072,0x132ffe,0x172809,0x253228,0x24da58),
        "gog":(0x1f162,0x13272e,0x171ed9,0x252218,0x24ca48)}[ed]
    # The town flag is reset and rebuilt from an order list, stride 144.
    check(town-226,"535556578b7c24148b576080e67f895760")
    check(town-1,"be")
    check(town+55,"8b476080cc8089476081c590000000")
    check(ptr(town),"544f574e5f414100")
    check(action-155,"8b88840500008b7e043bcf74318b888805000089888c050000")
    check(action-93,"837e040275118b80680200008990d0510000")
    check(action-27,"f6c480")
    check(action-17,"83b88c050000037515")
    check(action-2,"c782d051000022000000")
    check(action+19,"83b8880500000375728b8880050000")
    check(action+63,"f6c480754a6a57")
    require(target(action-35)==target(action+55),"player flags accessor")
    labels=re.findall(rb'(?m)^\s*"([^"]*)"',(game/"mess.txt").read_bytes())
    phrase=("ЗАПРЕТНАЯ ЗОНА" if ed=="steam" else "NO ENTRY").encode("cp1251")
    require(labels[87].startswith(phrase),"wrong warning")
    # Terrain centre, two spans, level, four raw intervals per contact edge.
    x,y,a,b=[struct.unpack_from("<f",data,anchor+i)[0] for i in (0,17,-8,-13)]
    z,_,unit,_,_,_,sx,sy=struct.unpack_from("<8f",data,scale)
    return dict(game=sha,labels=digest(game/"mess.txt"),
                permissions=[0x8000,u(action+4),data[action+69],round(100*struct.unpack_from("<d",data,wear)[0])],
                terrain=[x,y,a,b,round(z,1),round(1/unit),sx,sy])


def history(code):
    # Independent trace oracle based on the observed comparisons in the two
    # programs. Zero means no message. The upper bit denotes a live permit.
    signs=[0,0,0]
    sent=firing=False
    alerts=attacks=passes=clears=0
    for _ in range(4):
        mark,allowed=code&3,bool(code&4)
        code>>=3
        if not mark:
            continue
        moved=signs[-1]!=mark
        if moved:
            signs.append(mark)
        if mark==2:
            clears+=int(firing)
            firing=False
            if signs[-2]==3 and not (sent or allowed):
                sent=True
                alerts+=1
        if mark==1:
            sent=False
            if signs[-3]==3:
                if allowed:
                    passes+=int(moved)
                elif not firing:
                    firing=True
                    attacks+=1
    return "".join(str(int(v)) for v in [*signs[-3:],sent,alerts,attacks,passes,clears,firing])


def geometry(program,root,tables,stock):
    raw=[(root/"ENV"/f"terrain{i}.raw").read_bytes() for i in range(3)]
    vertices=[]
    for i in range(GRID):
        x,u=divmod(i*4,257)
        for j in range(GRID):
            y,v=divmod(j*4,257)
            tile=2
            if x+y==2:
                tile=int((x==0 and v>=u) or (y==0 and u>=v))
            vertices.append(struct.unpack_from("<H",raw[tile],2*(u*257+v))[0])
    require(all(len(b)==132098 for b in raw),"bad tile size")
    # Read owning room and portal names independently of C++ world streaming.
    gates={}
    exits={}
    water=[]
    hashes=[]
    for region in ("aa","da","db"):
        path=root/"ENV"/(region+".b3d")
        hashes.append(digest(path))
        data=path.read_bytes()
        for depth,key,kind,pos in b3d(path)[0]:
            if not depth:
                room=key if kind==19 else None
                if room:
                    exits[room]=[]
            if not room:
                continue
            if kind==30:
                peer=data[pos+56:pos+88].split(b"\0")[0].decode("ascii").split(":")[-1]
                exits[room].append(peer)
            if kind==13:
                action,arg,length=struct.unpack_from("<3I",data,pos+56)
                if action==27:
                    require(depth==1 and not length and room not in gates,"ambiguous post")
                    gates[room]=arg
                if action==16 and room=="room_aa_000":
                    water.append(struct.unpack_from("<f",data,pos+68)[0])
    require(gates==GATES and water==[447],"post or water data")
    points={key:point for _,region,key,point in catalogue(root/"ENV")[0]
            if region=="aa" and key.startswith(("pos_hidden_","node_store_"))}
    run=subprocess.run([fleet_program(program),"--survey",root,tables/"merchandise.txt",stock],capture_output=True,timeout=60)
    require(not run.returncode and not run.stderr,("access survey",run.stderr[:140]))
    h=[]; traces=[]; signs={}; stores=[]; delta={}; flooded=[]; valley=[]
    docks={}; approach=[]; reloads=[]; memory=0
    for line in run.stdout.decode("ascii").splitlines():
        tag,*row=line.split()
        if tag=="H":
            h.extend(map(int,row))
        elif tag=="B":
            name,value,cover,*links=row
            require(name not in signs and links==exits[name] and int(cover)==int(name=="room_da_190"),"portal mismatch")
            signs[name]=int(value)
        elif tag=="D":
            require(not approach,"duplicate driveway")
            approach=list(map(int,row))
        elif tag=="A":
            gate,slot,arrived,stopped,least,airborne,hits,ticks=map(int,row)
            key=gate,slot
            require(key not in docks and gate==arrived and stopped and least==4 and not airborne
                    and not hits and 0<ticks<3000,("driveway",key,row))
            docks[key]=ticks
        elif tag=="L":
            gate,behind,item,paid_at,amount,end,outgoing,dest,kg=row
            record=[int(gate),int(behind),int(paid_at),int(amount),int(end),int(dest),int(kg)]
            require(item=="SUGAR" and outgoing=="RDIAMOND" and record[2]<record[4]
                    and record[6]==6800,("inbound and reload",record))
            reloads.append(record)
        elif tag=="T":
            memory=int(row[1])
            require(int(row[0])==GRID*GRID and 148996<=int(row[1])<165000,"unbounded terrain")
        elif tag=="V":
            require(row[0]=="room_aa_000" and row[7:]==exits[row[0]],"valley gates")
            valley=list(map(int,row[1:7]))
        elif tag=="G":
            code,located,*xyz=map(int,row)
            require(code==located,"incorrect loading/receiver event")
            stores.append([code,*xyz])
        elif tag=="P":
            key=row[0]
            wheels,wet,level,material=map(int,row[1:])
            require(key not in delta and wheels==4 and material>0,"no wheel support")
            delta[key]=level-round(points[key][2]*1000)
            require(wet==int(points[key][2]<447),"unknown water state")
            if wet:
                flooded.append(key)
        elif tag=="S":
            require(row==[history(len(traces))],("history",len(traces),row))
            traces.append(row[0])
        else:
            raise ValueError("unrecognised map survey row")
    require(memory and signs==dict(gates,room_da_190=0) and set(points)==set(delta) and h==vertices and len(traces)==4096,
            "incomplete terrain, post or state survey")
    require(set(docks)=={(gate,slot) for gate in range(1000,1005) for slot in range(39)}
            and len(reloads)==8 and approach==[-1267]*3,"incomplete yard or changed approach")
    deliveries=sorted([*key,ticks] for key,ticks in docks.items())
    yard=dict(docks=len(docks),min_ticks=min(docks.values()),max_ticks=max(docks.values()),
              arrivals=fingerprint(deliveries),driveway_mm=approach,reloads=sorted(reloads))
    return dict(**yard,files=fingerprint(hashes+[digest(root/"ENV"/"aa.way")]),markers=signs,stores=sorted(stores),
                samples=len(h),vertices=fingerprint(h),heights=delta,flooded=flooded,valley=valley,
                traces=len(traces),history=fingerprint(traces))


def market(program,root,tables,stock,samples):
    groups=Counter()
    native=Counter()
    bookings=[]
    for _,frames in samples:
        for tick,posts,towns in frames:
            require(towns[10]=="TOWN_AA","town/order id")
            for (gate,col),(item,to,_,ms) in posts.items():
                if gate//100==10 or to==10:
                    bookings.append((gate,to,item,ms))
                    if gate//100==10:
                        groups[PRODUCTS[item][0]]+=1
                    else:
                        native[gate//100]+=1
    requests=[(gate,dest,slot,item) for gate in range(1001,1005) for dest in range(10)
              for slot,item in ((21,29),(0,62),(0,70))]
    commands=["Sites 0","All 0",*(f"Quote 0 {slot} {gate} {to} {item}" for gate,to,slot,item in requests)]
    proc=subprocess.run([program,"--depot-scan","--data",root,"--goods",tables/"merchandise.txt","--supply",stock],
                        input=("\n".join(commands)+"\n").encode(),capture_output=True,timeout=45)
    require(not proc.returncode and not proc.stderr,("quotes",proc.stderr[:140]))
    layout,opening,*quotes=map(json.loads,proc.stdout.splitlines())
    legs={(gate,to):(load,city) for gate,to,load,city in layout["legs"] if gate//100==10 or to==10}
    errors=[abs(ms*10-legs[gate,to][1]) for gate,to,_,ms in bookings]
    posts=[p for p in opening["posts"] if p[0]//100==10]
    require(len(posts)==8 and all(p[2] in ((29,) if not p[1] else (62,70)) and p[3]<10 for p in posts),"invalid gate")
    require(len(legs)==80 and len(native)==10 and len(quotes)==120,"incomplete AA market")
    for args,quote in zip(requests,quotes):
        require(quote and min(quote[:4])>0 and quote[5]>0 and abs(quote[0]*10-legs[args[:2]][1])<=5,"invalid rate")
    return dict(saves=sum(len(frames) for _,frames in samples),offers=len(bookings),goods=dict(groups),
                incoming=sum(native.values()),max_mm=max(errors),pairs=len(set(r[:2] for r in bookings)),
                routes=len(legs),quotes=len(quotes),market=fingerprint([posts,quotes]),orders=fingerprint(bookings))


TRIALS={
    "warn":(21,1100,"0104 --free --section room_db_018 room_db_021"),
    "air":(21,2600,"0104 --free --section room_db_018 room_db_021"),
    "ground":(21,2600,"0104 --free --section room_db_018 room_db_021 --traffic 1 --patrols"),
    "turn":(21,2200,"0104 --free --section room_db_020 room_db_017"),
    "forest":(21,1210,"0104 --free --section room_db_005 room_db_003"),
    "cover":(21,1,"0104 --free --section room_da_190 room_aa_000"),
    "emerge":(21,560,"0104 --free --section room_da_190 room_aa_000"),
    "noentry":(21,3,"0102 --free"),
    "carry":(21,4,"0102 --free --business 1 load"),
    "drop":(21,6,"0102 --free --business 1 load --business 4 drop --business 6 collect"),
    "ore":(21,4,"1001 --free --business 1 load"),
    "gems":(0,4,"1002 --free --business 1 load"),
    "stones":(0,4,"1003 --free --business 1 load"),
    "car":(0,4,"1004 --free --business 1 load"),
    "mail":(0,4,"1001 --free --business 1 load"),
    "tractor":(26,4,"1001 --free --business 1 load"),
    "forfeit":(21,6,"1001 --free --business 1 load --business 4 drop --business 6 collect"),
    "dead":(21,5120,"0104 --free --section room_db_018 room_db_021"),
    "transit":(21,1380,"0104 --free --section room_da_190 room_aa_000"),
    "reverse":(21,1800,"0104 --free --section room_db_000 room_aa_000"),
}
CORE={"air","turn","emerge","carry","ore","gems"}


def sample(name,d):
    job,road,career,world=(d[key] for key in ("job","road","career","world"))
    require(d["ticks"]==TRIALS[name][1] and d["contacts"]==4 and not d["impacts"],(name,"ground"))
    z=road["access"]
    air=road.get("pursuit")
    log=career["log"][1:]
    bill=[]
    if job["product"]:
        require(job["phase"]=="driving" and log and log[0]["result"]=="ok" and
                job["product"] in d["warehouse_page"][1] and "BASE" in d["warehouse_page"][6],"waybill or page")
        bill=[job["product"],job["to"],job["kg"],job["deadline"],log[0]["rate"],job["gross_micro"]]
    else:
        require(job["phase"]=="empty" and not job["cargo"],"cargo not released")
    require(job["balance_micro"]==career["log"][-1]["cash"] and not road["police_micro"],"unposted amount")
    changes=[[tick,event] for tick,event in job["events"] if event.startswith("entry_")]
    attack=[]
    if air:
        shots=[t for t,event in job["events"] if event=="air_fire"]
        hits=[t for t,event in job["events"] if event=="bullet"]
        require(air["sorties"]==air["intercepts"]==1 and not air["stops"] and not air["calls"] and
                air["shots"]==len(shots) and air["hits"]==len(hits) and set(hits)<=set(shots)
                and max(world["dents"])>0 and road["rotors"]==2 and road["air_triangles"]==1020,
                (name,"helicopter model, contact and shot stream"))
        attack=[air["air"],air["warning"],shots[0],len(shots),len(hits),road["cab_ppb"],air["departures"]]
    return dict(rooms=[r[5:] for r in world["rooms"]],terrain=[world["tunnel"],world["heightfield"]],
                markers=z["markers"],entry=[z[k] for k in ("permit","warnings","admitted","violations","active",
                    "disabled","message","panel")],changes=changes,air=attack,bill=bill,cash=job["balance_micro"],
                actions=[q["result"] for q in log])


def scenes(program,tables,root,ed,source=None,accept=False):
    game=source or root
    frames=list(archived(ed))
    stock_bytes,groups=supply(frames,tables/"merchandise.txt")
    require(groups[10]=={29,62,70},"AA supply")
    params=rules(game,ed)
    with TemporaryDirectory(prefix="reht2-access-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(stock_bytes)

        def run(name,ticks=None,extra=(),invalid=False):
            slot,total,params=TRIALS[name]
            args=[tools(program)["trip"],"--data",root,"--tables",tables,"--supply",stock,"--vehicle",slot,
                  "--world","--lite","--quality",2,"--headless","--mute","--seed",38,"--solo",
                  "--career",*params.split(),"--ticks",ticks or total,*extra]
            p=subprocess.run(list(map(str,args)),capture_output=True,timeout=60)
            if invalid:
                require(p.returncode==2 and not p.stdout and b"journal" in p.stderr,"accepted foreign section")
                return None
            require(not p.returncode and not p.stderr,(ed,name,p.returncode,p.stderr[:200]))
            return json.loads(p.stdout)

        def journey(name):
            if not accept or name not in ("air","ground","transit"):
                return sample(name,run(name)),None
            cut={"air":1050,"ground":2490,"transit":330}[name]
            files=[folder/(name+"-"+s+".rhtk") for s in ("before","resumed","whole")]
            before=run(name,cut,["--run-save",files[0]])
            full=run(name,extra=["--run-save",files[2]])
            resumed=run(name,TRIALS[name][1]-cut,["--run-load",files[0],"--run-save",files[1]])
            same(resumed,full)
            require(files[1].read_bytes()==files[2].read_bytes() and resumed["career"]==full["career"],
                    (name,"journal diverged"))
            if name=="air":
                run("turn",1,["--run-load",files[0]],True)
            head=files[0].read_bytes()
            return sample(name,full),[head[:4].decode(),head[4],cut,before["road"]["access"]["panel"],full["ticks"]]

        with ThreadPoolExecutor(max_workers=3) as pool:
            jobs={n:pool.submit(journey,n) for n in TRIALS if accept or n in CORE}
            params.update(geometry(program,root,tables,stock))
            params.update(market(program,root,tables,stock,frames))
            result={"source":params}
            for key,job in jobs.items():
                result[key],record=job.result()
                if record:
                    result.setdefault("resume",{})[key]=record
    check(ed,result,accept)
    return result


def check(ed,d,accept):
    # Source fingerprints pin the two observed editions, including the outlier.
    expected={"steam":"dcd3a8162800cbc4573afb7f38ce395dd29b3a6e9b91d13835e434983d8cbdcc",
              "gog":"936dabbed16f343d36bcf40e7e093fffb9d3f73bbb623efb087fef6b40f82acd"}
    src=d.get("source")
    require(fingerprint(src)==expected[ed],(ed,"unrecognised access evidence"))
    require(src["traces"]==4096 and src["permissions"]==[32768,34,87,99] and
            src["samples"]==GRID**2 and len(src["heights"])==17 and src["max_mm"]<=10
            and {k:v for k,v in src["heights"].items() if abs(v)>1}=={"pos_hidden_0114":-146},
            "different gate, contract or elevation reference")
    selected=set(TRIALS) if accept else CORE
    require(set(d)==selected|({"source","resume"} if accept else {"source"}),"incomplete access checks")

    # The following values test reHT2 against its own gameplay invariants and
    # regression fixtures. They are not captures of the original flight.
    def case(name,rooms,markers=(0,0,0),flags=(0,0,0,0,0,0,0,13),events=(),air=(),
             bill=(),cash=40000000000,actions=()):
        if name not in selected:
            return
        rooms=rooms.split()
        terrain=[int(rooms[-1]=="da_190"),int(rooms[-1]=="aa_000")]
        expected=dict(rooms=rooms,terrain=terrain,markers=list(markers),entry=list(flags),
                      changes=list(events),air=list(air),bill=list(bill),cash=cash,actions=list(actions))
        require(d[name]==expected,(ed,name,d[name],"expected",expected))

    warned=[[867,"entry_warning"]]
    violated=warned+[[2305,"entry_violation"]]
    road="db_018 db_019"
    case("warn",road,[0,3,2],[0,1,0,0,0,0,87,31],warned)
    for name in ("air","ground"):
        case(name,road+" db_020",[3,2,1],[0,1,0,1,1,0,0,32],violated,
             ["intercept",34,2436,5,4,92307692,0])
    case("dead",road+" db_020 db_021",[3,2,1],[0,1,0,1,0,1,0,13],
         violated+[[4165,"entry_disabled"]],["ground",0,2436,49,43,992307689,1])
    case("turn","db_020 db_019 db_018",[1,2,3])
    case("forest","db_005 db_004",[0,0,2])
    case("cover","da_190")
    case("emerge","da_190 aa_000")
    case("transit","da_190 aa_000")
    case("reverse","db_000 aa_000")
    empty=[0,0,0,0,0,0,0,14]
    case("noentry","ar_046",flags=empty)
    case("tractor","aa_000",flags=empty,actions=["missing"])
    for name,room,cash in (("drop","ar_046",39310072468),("forfeit","aa_000",26201449351)):
        case(name,room,flags=empty,cash=cash,actions=["ok","forfeited","ok","missing"])
    for name,bill in (
            ("carry",["SUGAR","1000",6800,419585,12127248254,18190872381]),
            ("ore",["RDIAMOND","0300",6800,408936,14230880635,21346320953]),
            ("gems",["C_DIAMONDS","0000",680,426286,8113797024,12170695536]),
            ("stones",["C_DIAMONDS","0700",680,249196,6339375148,9509062722]),
            ("car",["C_MAIL","0600",680,307743,3829615964,5744423947]),
            ("mail",["C_MAIL","0900",680,201002,2773124331,4159686496])):
        permit=int(bill[1]=="1000")
        case(name,"ar_046" if permit else "aa_000",flags=[permit]+[0]*7,bill=bill,actions=["ok"])
    # Separate runs of the CLI and the loaded physical approach must agree
    # on the quote, the first prize and the permitted destination.
    for gate,behind,tick,paid,end,town,kg in src["reloads"]:
        bill=d["carry"]["bill"]
        require(paid==bill[4 if behind else 5] and 0<tick<end<bill[3] and kg==bill[2] and
                1001<=gate<=1004 and 0<=town<10,("yard settlement",gate,behind))
    if accept:
        require(d["resume"]=={"air":["RHTK",1,1050,31,2600],"ground":["RHTK",1,2490,32,2600],
                              "transit":["RHTK",1,330,13,1380]},"wrong checkpoint")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong access cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"access binaries")
    require(data["access"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        require(set(result)=={"access"},"unexpected scene")
        d=result["access"]
        require(d.get("source") and isinstance(d["source"],dict),"missing sources")
        check(ed,d,True)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/access-reht2.md"
                        and r["original"]=="evidence/access-original.md" for r in rows),"stale access cells")
