"""Reconstruct depot observations from local F8 saves, without starting either game."""
import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_radio import fingerprint
from compare_orders import ARCHIVE,SERIES,SOURCE,TARGETS,digest,ref,require
from reference.waybill import xai
from probe_incidents import image
from coverage_inventory import b3d,chunks as way_chunks

RUN="depots-20261225"
ATOMIC=100
SCENARIOS=("ORDER-01","ORDER-02","ORDER-03","ORDER-04")
PAIRS=tuple(f"PAIR.{i:02}.{j:02}" for i in range(11) for j in range(11) if i!=j)
INVENTORY=ref.load(ref.EVIDENCE.parent/"inventory.json")
PRODUCTS=INVENTORY["kb"]["cargo"]


def chunks(data,start,end,align=True):
    while start<end:
        require(start+8<=end,"short XAI header")
        tag,size=struct.unpack_from("<4sI",data,start)
        limit=start+8+size
        require(limit<=end,"short XAI record")
        yield tag,start+8,limit
        start=limit if not align or limit==end else (limit+3)&~3
    require(start==end,"bad XAI alignment")


def listings(raw):
    data=xai(raw)
    require(data[:4]==b"TOTL" and len(data)==8+struct.unpack_from("<I",data,4)[0],"XAI length")
    local,=struct.unpack_from("<d",data,24)
    clock,=struct.unpack_from("<d",data,64)
    require(0<=local<=clock+.01 and clock<1e8,"clock")
    towns=[r for r in chunks(data,8,len(data)) if r[0]==b"TWNS"]
    require(len(towns)==1,"missing towns")
    offers={}
    names=[]
    for i,(tag,p,z) in enumerate(chunks(data,*towns[0][1:])):
        require(tag==b"TOWN" and p+4<=z,"town")
        n,=struct.unpack_from("<I",data,p)
        require(2<=n<=64 and p+4+n<=z and data[p+3+n]==0,"town name")
        name=data[p+4:p+3+n].decode("ascii")
        names.append(name)
        seen=Counter()
        for tag,at,limit in chunks(data,p+4+n,z,False):
            require(tag==b"TNDE" and limit-at==44,"TNDE layout")
            bay,item,risk,to,due,seconds,advertised=struct.unpack_from("<4i2d8xi",data,at)
            column=seen[bay]
            seen[bay]+=1
            require(i<15 and 0<bay<=(4 if i<11 else 1) and column<2 and 0<=item<len(PRODUCTS)
                    and risk==advertised==-1 and 0<seconds<1e5 and -60<due-local<501,"unsupported posting")
            flags=PRODUCTS[item][1]
            if i<11:
                require(0<=to<11 and to!=i and ("trucks" if column==0 else "cars") in flags
                        and "illegal" not in flags and "fuel" not in flags,"warehouse column")
            else:
                require(15<=to<29 and "fuel" in flags,"oil terminal")
            # GLBL local time restarts after restore, the campaign clock does not.
            offers[i*100+bay,column]=(item,to,round((clock+due-local)*10000),round(seconds*1000))
    require(len(names)==len(set(names))==29 and len(offers)==96,"incomplete town list")
    return round(clock*10000),offers,names


def archived(ed):
    original=ref.load(SOURCE)["runs"][ed]
    for series in SERIES:
        folder=ARCHIVE/"lab"/f"{ed}-{series}"
        files=[folder/"load.pl1",*sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:])),folder/"before.pl1"]
        chain=hashlib.sha256()
        frames=[]
        for path in files:
            raw=path.read_bytes()
            chain.update(hashlib.sha256(raw).digest())
            frames.append(listings(raw))
        require(chain.hexdigest()==original[series]["chain"],"changed F8 series")
        yield series,frames


def supply(samples,path):
    # A stock profile contains only eligible merchandise IDs. No observed price,
    # destination, initial board, clock or replacement decision is imported.
    groups=[set() for _ in range(11)]
    for _,frames in samples:
        for _,rows,_ in frames:
            for (gate,_),(item,*_) in rows.items():
                if gate<1100:
                    groups[gate//100].add(item)
    key=14695981039346656037
    for byte in path.read_bytes():
        key=((key^byte)*1099511628211)&0xffffffffffffffff
    out=struct.pack("<4sIIQ",b"RHTO",1,len(PRODUCTS),key)
    for ids in groups:
        out+=struct.pack(f"<I{len(ids)}I",len(ids),*sorted(ids))
    return out,groups

NODES={f"NODE.{key}.{i:03}.{j:03}":int(n[-4:])
       for key,rooms in INVENTORY["way"].items() if key.startswith("ENV.")
       for i,(_,_,nodes) in enumerate(rooms) for j,n in enumerate(nodes)
       if re.fullmatch(r"node_store_\d{4}",n)}
GOODS=tuple("GOOD."+key for key,flags in PRODUCTS if "fuel" not in flags)
CASES=(*SCENARIOS,"ORDER-10","REF-41",*NODES,*PAIRS,*GOODS)
# Both rows have open discrepancies on full-length runs. Keep those visible.
MODES={"sim":tuple(k for k in CASES if k not in ("PAIR.03.09","GOOD.AUTO_MECCANO"))}


def constants(root,ed):
    known,u,match,_,real,_=image(root/"king.exe",ed)
    delta=0 if ed=="steam" else 0xd0
    shift=0 if ed=="steam" else 0x40
    match(0x1b562+delta,"b92c010000f7f1")
    match(0x1b570+delta,"81c7c8000000")
    match(0x1b60f+delta,"b905000000f7f183fa02")
    require(real(0x1b730+delta)==20 and real(0x56ac9-(0 if ed=="steam" else 0x50))==.25
            and real(0x542ee-shift)==.001 and real(0x54434-shift)==1e-6
            and u(0x34cda+(0 if ed=="steam" else 0xe0))==0x41b720+delta,"market coefficients")
    return known


def sites(root):
    points={}
    events=Counter()
    for path in sorted((root/"ENV").iterdir()):
        if path.suffix.lower()==".b3d":
            raw=path.read_bytes()
            for _,_,kind,offset in b3d(path)[0]:
                if kind==13:
                    key=struct.unpack_from("<2I",raw,offset+56)
                    if key[0] in (17,19):
                        events[key]+=1
        if path.suffix.lower()!=".way":
            continue
        tower=dict(way_chunks(path.read_bytes()))["WTWR"]
        for i,(_,room) in enumerate(way_chunks(dict(way_chunks(tower))["GDAT"])):
            nodes=(dict(way_chunks(v)) for k,v in way_chunks(room) if k=="RNOD")
            for j,row in enumerate(nodes):
                name=row["NNAM"].rstrip(b"\0").decode()
                if re.fullmatch(r"node_store_\d{4}",name):
                    k=f"NODE.ENV.{path.stem.upper()}.{i:03}.{j:03}"
                    code=int(name[-4:])
                    require(NODES[k]==code and code not in points,"wrong store binding")
                    points[code]=[round(x*1000) for x in struct.unpack("<3d",row["POSN"])]
    require(len(points)==len(NODES)==58 and sorted(points)==sorted(NODES.values()),"WAY addresses")
    require([sum(n for (a,_),n in events.items() if a==key) for key in (17,19)]==[60,15],"B3D templates")
    return points,events


def history(samples,legs):
    # Compare each F8 to the preceding F8 in the same series, never across runs.
    hits=Counter()
    drifts=Counter()
    counts=Counter()
    maximum=0
    errors=[]
    for _,frames in samples:
        old={}
        counts["saves"]+=len(frames)
        for now,rows,_ in frames:
            for k,(item,to,due,ms) in rows.items():
                if k in old:
                    if old[k][:2]==(item,to) and abs(old[k][2]-due)<=1:
                        counts["stable"]+=1
                        if now>due:
                            counts["late"]+=1
                            maximum=max(maximum,now-due)
                    else:
                        counts["changed"]+=1
                        if old[k][2]-now>10:
                            counts["early"]+=1
                gate=k[0]
                if gate>=1100:
                    continue
                pair=f"PAIR.{gate//100:02}.{to:02}"
                hits[pair]+=1
                error=abs(legs[gate,to][1]-ms*10)
                if error>10:
                    drifts[pair]+=1
                    errors.append(error)
            old=rows
    require(set(hits)==set(PAIRS),"no independent record for one or more directions")
    return dict(counts=dict(counts),late_max=maximum,hits=dict(sorted(hits.items())),
                errors=dict(sorted(drifts.items())),range_mm=[min(errors),max(errors)] if errors else [])


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"depots")


def fleet(program,root,goods):
    # Cross-check the engine against TECH records and the separately indexed KB.
    path=goods.parent.parent/"cargo.json"
    require(digest(path)==ref.load(SOURCE)["inputs"]["cargo"],"cargo index changed")
    catalogue=ref.load(path)
    protection=re.findall(rb'\)\s+([\d.]+)\s+\d+\s+"',goods.read_bytes())
    require(len(catalogue)==len(protection)==107,"unknown catalogue")
    tech=(root/"vehicle.tech").read_bytes()
    cars,trucks=struct.unpack_from("<2I",tech,33)
    test=subprocess.run([fleet_program(program),"--cargo",root,goods],capture_output=True,timeout=30)
    require(not test.returncode and not test.stderr,("cargo test",test.stderr[-256:]))
    rows=[list(map(int,r.split())) for r in test.stdout.splitlines()]
    require(len(rows)==107,"cargo rows")
    allowed=transit=damaged=0
    for i,(p,r) in enumerate(zip(catalogue,rows)):
        item,mask,*rest=r
        key,types=PRODUCTS[i]
        require(p["id"]==key and item==i,"wrong cargo id")
        truck="trucks" in types
        expected=0
        for slot in range(43):
            trailer,=struct.unpack_from("<I",tech,57+slot*2416+2376)
            if not trailer and "fuel" not in types and slot<trucks and truck==(slot>=cars):
                expected|=1<<slot
                allowed+=1
        require(mask==expected,"body selection")
        if not expected:
            require("fuel" in types and not rest,"unexpected rejection")
            continue
        slot,*amounts=rest
        require(slot==(21 if truck else 0),"wrong test rig")
        kg,_,h,w=struct.unpack_from("<4f",tech,57+slot*2416+272)
        q=.85*min(kg/p["count"],h*w/p["unit_weight_t"])
        value=10*math.sqrt(float(str(p["max_qty"]).replace("#",""))*q)
        rate=3*((11.5 if truck else 4)+(1.2-p["sell_factor"])*value/10)
        loss=.4*(1-float(protection[i]))
        integrity=1-loss if loss>=.01 else 1
        target=[q*1e6,q*p["count"]*1000,q*p["unit_weight_t"]*1000,rate*100,
                integrity*1e6,(1.5*rate-(1-integrity)*value)*1e6,q*p["count"]]
        require(len(amounts)==len(target) and all(abs(x-y)<=.5001 for x,y in zip(amounts,target)),
                ("cargo, impact or payout",key))
        transit+=1
        damaged+=integrity<1
    return dict(combinations=len(rows)*43,accepted=allowed,lane=transit,damaged=damaged,output=fingerprint(rows))


def randoms(seed):
    # Independent stream for evaluating weighted draws and one-option skips.
    state=[0]*55
    state[-1]=seed
    a,b=seed,1
    for j in range(54):
        state[21*j%55]=b
        a,b=b,(a-b)&0xffffffff
    for _ in range(4):
        for j in range(55):
            state[j]=(state[j]-state[(j+31)%55])&0xffffffff
    j=0
    while True:
        j=(j+1)%55
        state[j]=(state[j]-state[(j+31)%55])&0xffffffff
        yield state[j]


def expected(groups,times,seed=42):
    draws=randoms(seed)
    def pick(items,counts,penalty):
        if len(items)==1:
            return items[0]
        weights=[penalty**counts[k] for k in items]
        roll=(next(draws)%1000000)*sum(weights)/1000000
        for item,weight in zip(items,weights):
            roll-=weight
            if roll<=0:
                return item
        raise AssertionError("weighted draw")
    rows={}
    revisions=0
    for tick in range(0,max(times)+1,1200):
        rows={j:r for j,r in rows.items() if r[5]>tick}
        for town in range(15):
            fuel=town>=11
            targets=list(range(15,29)) if fuel else [k for k in range(11) if k!=town]
            present=[r for r in rows.values() if r[0]//100==town]
            used=Counter(r[2] for r in present)
            sent=Counter(r[3] for r in present)
            for bay in range(1,2 if fuel else 5):
                for column,kind in enumerate(("trucks","cars")):
                    i=2*((44+town-11) if fuel else (4*town+bay-1))+column
                    if i in rows:
                        continue
                    pool=[35] if fuel else [k for k in sorted(groups[town]) if kind in PRODUCTS[k][1]]
                    item=pick(pool,used,.25)
                    to=pick(targets,sent,.001)
                    used[item]+=1
                    sent[to]+=1
                    due=tick+120*(200+next(draws)%300)
                    rows[i]=[100*town+bay,column,item,to,tick,due,128*tick+i+1]
                    revisions+=1
        for now in times:
            if tick<=now<tick+1200:
                yield dict(revisions=revisions,posts=[rows[j]+[max(0,rows[j][5]-now)] for j in range(96)])

def validate_routes(program,root,legs):
    test=subprocess.run([fleet_program(program),"--routes",root],capture_output=True,timeout=60)
    require(not test.returncode and not test.stderr,("route test",test.stderr[-256:]))
    rows=[list(map(int,r.split())) for r in test.stdout.splitlines()]
    require(len(rows)==440 and {(s,t):(a,b) for s,t,a,b,_ in rows}==legs,"bulk and individual pricing")
    for s,t,_,_,extra in rows:
        count=int(s//100 in (4,10))+int(t in (4,10))
        require(6000*count<=extra<=8000*count,"unexpected yard connection")
    return dict(count=len(rows),extended=sum(r[-1]>0 for r in rows),output=fingerprint(rows))


def validate_positions(query,points,events,layout,posts):
    sites=layout["sites"]
    require(len(sites)==82 and set((s[0],s[1]) for s in sites)==set(events),"action codes")
    require(sorted(c for a,c,w,*_ in sites if w)==sorted(points) and
            sorted(c for a,c,w,*_ in sites if not w and a==17)==[1201,3100],"missing store anchors")
    require(sum(s[0]==17 and not s[-1] for s in sites)==55 and sum(s[0]==19 for s in sites)==22,
            "wrong site types")
    expected={(p[0],p[1]):p for p in posts}
    commands=[]
    for a,c,w,x,y,z,cos,sin,hx,hy,r in sites:
        require(abs(cos*cos+sin*sin-10**12)<2000000 and hx>0 and hy>0,"transform")
        # Exit vertically and revisit to detect false positives and stale cards.
        commands.append(f"Visit 0 21 {x} {y} {z}")
        commands.append(f"Visit 0 21 {x} {y} {z+(r or 2000)+100}")
        commands.append(f"Visit 0 21 {x} {y} {z}")
    answers=query(commands)
    for site,hit,miss,again in zip(sites,answers[::3],answers[1::3],answers[2::3]):
        a,c=site[:2]
        require(hit and hit==again and not miss and (hit["action"],hit["code"])==(a,c),"site visit")
        info=hit["info"]
        if a==19:
            require(4<=len(info)<=8 and len({p[0] for p in info})==len(info)
                    and all(p==expected[p[0],0] for p in info)
                    and [p[0] for p in info[:4]]==[100*c+i for i in range(1,5)],"information booth")
        elif (c,0) in expected:
            require(info["post"]==expected[c,0] and bool(info["terms"])==(c<1100),"wrong card")
        else:
            require(info is None,"receiver issued a load")
    visits=query([f"Visit 0 21 {x} {y} {z}" for x,y,z in points.values()])
    missing=[]
    for k,v in zip(points,visits):
        if not v:
            missing.append(k)
        else:
            require(v["action"]==17 and v["code"]==k,"crossed another gate")
    return dict(way=len(points),actions=sum(events.values()),sites=len(sites),outside=sorted(missing),
                positions=fingerprint(sorted(sites)),samples=len(answers)+len(visits))


def quotes(query,ed,legs,groups):
    keys=sorted(legs)
    commands=[]
    for gate,to in keys:
        for slot,kind in ((21,"trucks"),(0,"cars")):
            item=next(i for i in sorted(groups[gate//100]) if kind in PRODUCTS[i][1])
            commands.append(f"Quote 0 {slot} {gate} {to} {item}")
    terms=query(commands)
    for k,a,b in zip(keys,terms[::2],terms[1::2]):
        require(a and b and min(*a[1:4],*b[1:4],a[5],b[5])>0 and a[0]==b[0]
                and abs(a[0]*10-legs[k][1])<=5,"loaded tariff or duration")
    # Independent PVEH orders. Rivals get a different quantity and a shared rate.
    orders=[r for item in ref.load(SOURCE)["runs"][ed].values() for r in item["rows"] if r["role"]!="rival"]
    check=query([f"Quote 0 {r['slot']} {r['depot']} {r['target']} {r['cargo']}" for r in orders])
    for r,q in zip(orders,check):
        expected=[1000*r["duration"],1e6*r["quantity"],1000*r["derived_kg"],1000*r["derived_m3"],100*r["rate"]]
        require(q and all(abs(x-y)<=1 for x,y in zip(expected,[*q[:4],q[5]])),("PVEH",r["key"]))
    return dict(priced=len(terms),pveh=len(check),output=fingerprint(terms))


def transactions(query,layout,posts):
    locations={s[1]:" ".join(map(str,s[3:6])) for s in layout["sites"] if s[0]==17}
    commands=[]
    expected=[]
    for code,col,item,to,_,_,ticket,_ in posts:
        slot=0 if col else 21
        commands.extend((f"Card 0 {slot} {code}",f"Load 0 {slot} {locations[code]} {code} {ticket}"))
        if code<1100:
            commands.append(f"Unload 0 {locations[100*to]}")
        expected.append((code,ticket))
    checks=iter(query(commands))
    for code,ticket in expected:
        card,load=next(checks),next(checks)
        require(card["post"][6]==ticket,"ticket lookup")
        if code>=1100:
            require(load["result"]==("wrong_gate" if code==1201 else "requires_tanker"),"tanker gate")
            continue
        require(load==dict(result="loaded",lots=1,terms=card["terms"]) and
                next(checks)==dict(unloaded=1,remaining=0),"loading or selective unloading")
    return len(commands)


def check_risk(query):
    args=("--progress-ppm","250001")
    commands=["All 0"]
    for tick in (120,240):
        for town in range(11):
            for gate in range(1,5):
                commands.extend(f"Scanner {tick} {slot} {town*100+gate}" for slot in (21,0))
    board,*cards=query(commands,args)
    risks=0
    for p,a,b in zip(board["posts"][:88],cards[:88],cards[88:]):
        require(b["post"][2]==p[2] and a["terms"] and a["terms"]==b["terms"],"scanner changes price")
        if a["post"][2]!=p[2]:
            risks+=1
            require("illegal" in PRODUCTS[a["post"][2]][1] and "illegal" not in PRODUCTS[p[2]][1],
                    "wrong payload in scanner")
    return risks


def dispatch(program,root,goods,stock):
    def play(*opts,rc=0):
        p=subprocess.run([program,"--data",root,"--goods",goods,"--depot",stock,"21",
                          "--from","0302","--ticket","27",*opts],capture_output=True,timeout=25)
        require(p.returncode==rc,("dispatch",p.stderr[:120]))
        if rc==2:
            require(p.stderr.strip()==b"stale" and not p.stdout,"stale order")
            return
        return json.loads(p.stdout)
    a=play("--plan")
    b=play("--race","--pilot","--event","cancel@25",rc=3)
    play("--world-tick","37200","--plan",rc=2)
    require(a["status"]=="planned" and a["posting"]==b["posting"]==dict(ticket=27,issued=0,due=36840)
            and a["to"]==b["to"]=="0000" and a["cargo_id"]==b["cargo_id"]==4 and a["kg"]==6800
            and b["events"]==[[0,"offered"],[1,"accepted"],[1,"loaded"],[25,"forfeited"]]
            and b["race"]["field"]==4,"delivery state")
    return dict(issue=a["posting"],field=b["race"]["field"],cancel=b["tick"])


def scenes(program,tables,root,ed,source=None,accept=True):
    goods=tables/"merchandise.txt"
    require(digest(goods)==ref.load(SOURCE)["inputs"]["goods"],"unsupported table")
    binary=constants(source or root,ed)
    samples=list(archived(ed))
    blob,groups=supply(samples,goods)
    with TemporaryDirectory() as folder:
        profile=Path(folder)/"supply.rhto"
        profile.write_bytes(blob)
        def query(commands,opts=()):
            p=subprocess.run([program,"--depot-scan","--data",root,"--goods",goods,"--supply",profile,*opts],
                             input=("\n".join(commands)+"\n").encode(),capture_output=True,timeout=30)
            require(not p.returncode and not p.stderr,("market",p.stderr[:160]))
            rows=[json.loads(line) for line in p.stdout.splitlines()]
            require(len(rows)==len(commands),"missing response")
            return rows
        times=[0,23999,24000,36840,37199,37200,120000]
        layout,*boards=query(["Sites 0",*(f"All {t}" for t in times)])
        require(boards==list(expected(groups,times)),"board weights or clock")
        posts=boards[0]["posts"]
        legs={(s,t):(a,b) for s,t,a,b in layout["legs"]}
        require(len(legs)==len(layout["legs"])==440,"missing gates")
        result=dict(binary=binary,stock=digest(profile),groups=list(map(len,groups)),
                    catalogue=len(set.union(*groups)),time=history(samples,legs),
                    revisions=[b["revisions"] for b in boards],board=fingerprint(boards),
                    terms=quotes(query,ed,legs,groups),transactions=transactions(query,layout,posts),
                    masked=check_risk(query),dispatch=dispatch(program,root,goods,profile))
        if accept:
            result.update(geometry=validate_positions(query,*sites(root),layout,posts),
                          freight=fleet(program,root,goods),routes=validate_routes(program,root,legs))
        return result

def verdict(case,ed):
    if case=="REF-41":
        return "match" if ed=="steam" else "different"
    return "internal"


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS
            and len(set(data["programs"].values()))==len(set(data["fleet_programs"].values()))==3
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC,"depot builds")
    require({"partial_drop","wrong_floor","list_remote","quiet_exact","wrong_column","turn",
             "before_turn","after_turn","scanner","item_weight","stock_truncate"}<=set(data["cases"]),
            "missing atomic cases")
    require(data["depots"]==ref.load(SOURCE)["inputs"]["goods"],"wrong table")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    for ed,result in data["results"].items():
        s=result["depots"]
        steam=ed=="steam"
        require(s["binary"]==ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"],"wrong edition")
        require(s["groups"]==[11,12,10,12,8,10,11,10,16,8,3] and s["catalogue"]==93
                and s["revisions"]==[96,96,96,126,126,130,317] and s["transactions"]==280 and s["masked"]==21,
                "generation or transactions")
        obs=s["time"]
        counts=(dict(saves=65,stable=5486,late=76,changed=562) if steam else
                dict(saves=68,stable=5690,late=68,changed=646,early=58))
        errors={} if steam else {"PAIR.00.02":9,"PAIR.02.00":4,"PAIR.02.05":2,"PAIR.02.06":7,"PAIR.05.02":3}
        require(obs["counts"]==counts and obs["late_max"]==(92680 if steam else 82095)
                and set(obs["hits"])==set(PAIRS) and min(obs["hits"].values())>0
                and sum(obs["hits"].values())==counts["saves"]*88 and obs["errors"]==errors
                and obs["range_mm"]==([] if steam else [460614,8623640]),"independent F8 series")
        g=s["geometry"]
        require([g[k] for k in ("way","actions","sites","samples")]==[58,75,82,304] and
                g["outside"]==[400,401,402,403,404,1000,1001,1002,1003,1004,1101,1301,1401],"geometry")
        f=s["freight"]
        require([f[k] for k in ("combinations","accepted","lane","damaged")]==[4601,1314,106,97],
                "body, cancellation, impacts or receipts")
        require(s["terms"]["priced"]==880 and s["terms"]["pveh"]==(16 if steam else 23)
                and s["routes"]["count"]==440 and s["routes"]["extended"]==152,"journeys")
        require(s["dispatch"]==dict(issue=dict(ticket=27,issued=0,due=36840),field=4,cancel=25),"race start")
        hashes.extend([s["board"],s["stock"],g["positions"],f["output"],s["routes"]["output"],s["terms"]["output"]])
    require(all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),"fingerprint")
    a,b=(data["results"][ed]["depots"] for ed in ("steam","gog"))
    require({k for k in a if a[k]!=b[k]}=={"binary","time","terms"} and
            a["terms"]["output"]==b["terms"]["output"],"edition drift")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"],r["edition"]) and r["actual"]=="evidence/depots-reht2.md"
                        and r["original"]=="evidence/depots-original.md" for r in rows),"stale depot cells")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description="Export observed town assortments into an external RHTO profile")
    parser.add_argument("--edition",choices=["steam","gog"],default="steam")
    parser.add_argument("--goods",type=Path,required=True)
    parser.add_argument("--save",type=Path,action="append",help="one or more complete F8 snapshots, ordinary campaign")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    require(digest(args.goods)==ref.load(SOURCE)["inputs"]["goods"],"unexpected merchandise list")
    require(args.out.suffix.lower()==".rhto","use a separate .rhto file")
    samples=([("own",[listings(p.read_bytes()) for p in args.save])] if args.save else list(archived(args.edition)))
    profile,groups=supply(samples,args.goods)
    args.out.parent.mkdir(parents=True,exist_ok=True)
    args.out.write_bytes(profile)
    print(args.edition,len(set.union(*groups)),"distinct goods",sum(map(len,groups)),"town bindings",digest(args.out))
