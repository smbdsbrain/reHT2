"""Independent station inventory and short headless transactions."""
import argparse
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_radio import fingerprint
from compare_race import ARCHIVE,TARGETS,digest,ref,require
from coverage_inventory import b3d,chunks
from probe_incidents import image

RUN="stations-20261225"
ATOMIC=122
MODES={"sim":("FUEL-01","FUEL-03","FUEL-04","FUEL-05","FUEL-06",
              "SERVICE-01","SERVICE-03","SERVICE-04","SERVICE-05","SERVICE-06","SERVICE-11"),
       "arcade":("FUEL-01","FUEL-02","FUEL-04","FUEL-05","FUEL-06","SERVICE-02","SERVICE-04")}
BUTTONS=("ADJUSTABLE_SUSPENSION","BRAKES","ENGINE_BRAKE","REINFORCED_CHASSIS","BULETPROOF_GLASS",
         "HEADLIGHT_PROTECTION","FORCED_ENGINE","OIL_ADDITIVE","AIR_FILTER_SNORKEL","TIRES","TIRES",
         "EXTRA_TANK","ABS","ANTI_RADAR","STEALTH_BODY_PAINT","CARGO_SCANNER","FIRE_PROTECTION",
         "NAVIGATOR","HORN")
MODES["sim"]+=tuple("OPT.PR_"+k for k in sorted(set(BUTTONS)|{"FUEL"}))
CASES=sorted({*MODES["sim"],*MODES["arcade"],"SERVICE-09","SERVICE-16"})


def rules(root,ed):
    known,u,match,ptr,real,_=image(root/"king.exe",ed)
    truck,panel,world,engine,menu=(0,0,0,0,0) if ed=="steam" else (-0x930,-0x820,224,-0x780,-0x30)
    checks=[
        (0x1702f2+truck,"dc1d",.5),(0x1703cc+truck,"d82d",1.),(0x1703da+truck,"dc1d",5.),
        (0x170415+truck,"dc1d",1.),(0x170668+truck,"dc1d",.01),(0x170696+truck,"dc0d",5000.),
        (0x170736+truck,"dc0d",.0002),(0x120d3a+panel,"dc0d",.01),(0x120d88+panel,"dc0d",.5),
        (0x120d8e+panel,"dc25",1.),(0x120b72+panel,"dc0d",10.),(0x121578+panel,"d81d",30.),
        (0x33312+world,"dc0d",.00025),(0x3331b+world,"dc05",1.),(0x33321+world,"dc0d",20.),
        (0x33342+world,"dc0d",.1)]
    for p,op,value in checks:
        match(p,op)
        require(real(p+2,"<f" if op.startswith("d8") else "<d")==value,f"unexpected service constant {p}")
    require(real(0xeccb6+engine)==1.4 and u(0x41f82+menu+19)==(0x68cbe8 if ed=="steam" else 0x68bb48),
            "different engine range or menu")
    return dict(binary=known,operands=len(checks)+2,
                offsets=[0x1703da+truck,0x120b72+panel,0x33312+world,0xeccb6+engine,0x41f82+menu+19])


def poses(root):
    for p in sorted((root/"ENV").glob("*.way")):
        member=dict(chunks(p.read_bytes()))["WTWR"]
        for _,room in chunks(dict(chunks(member))["GDAT"]):
            rn=dict(chunks(room))["RNAM"].rstrip(b"\0").decode()
            for k,v in chunks(room):
                if k!="RNOD":
                    continue
                row=dict(chunks(v))
                name=row["NNAM"].rstrip(b"\0").decode()
                if re.match(r"^(node_)?(sto|benzo)_",name,re.I):
                    yield name,struct.unpack("<3d",row["POSN"]),rn


def stock(root,ed,anchors):
    folder=ARCHIVE/"lab"/("steam-station01" if ed=="steam" else "gog-station02")
    trial=ref.load(folder/"profile.json")
    data=ref.load(folder/"stations.json")
    key=(root/"merchandise.sch").read_bytes()
    require(trial["complete"] and trial["modified"]==[] and trial["mode"]=="sim" and trial["edition"]==ed
            and trial["binaries"]["merchandise.sch"]==digest(root/"merchandise.sch")
            and trial["binaries"]["king.exe"]==data["image"]==digest(root/"king.exe"),"different observation")
    edition=14695981039346656037
    for v in b"merchandise.sch\0"+key:
        edition=((edition^v)*1099511628211)&((1<<64)-1)
    offers={}
    for s in data["shops"]:
        name,=[n for n,p,_ in anchors if [round(x*1000) for x in p]==s["position"]]
        items=s["offered"]
        require(name not in offers and len(items)==19 and (items[14]==1)==("benzo" in name.lower())
                and all(0<=x<=(3 if i==9 else 1) for i,x in enumerate(items)),"unrecognized shop")
        # Translate the resource order into selection buttons. A tyre offer
        # can expose either, both or neither compound.
        mask=0
        for i,k in enumerate((6,7,12,0,1,2,3,4,17,9,15,18,16,11,None,13,14,5,8)):
            if k is not None:
                mask|=items[i]<<k
        offers[name]=(s["id"],mask)
    require(len(offers)==len(anchors)==37 and sum(v[1]==0 for v in offers.values())==14,"station coverage")
    lines=[f"({n} {shop} {bits})" for n,(shop,bits) in sorted(offers.items())]
    profile=f"(RHTS1 {edition}\n"+"\n".join(lines)+"\n)\n"
    return offers,profile,fingerprint(data["shops"])


def prices(file):
    rows={}
    for line in file.read_text(encoding="ascii").splitlines():
        if m:=re.search(r"PR_([A-Z_]+)",line):
            rows[m[1]]=[int(s) for s in re.findall(r'"[^"]*"\s*(\d+)',line)]
    require(len(rows)==19,"shop price table")
    return [rows[n][2 if j==10 else 1] for j,n in enumerate(BUTTONS)]


def layout(root,anchors,offers):
    result=[]
    files={}
    for p in sorted((root/"ENV").glob("*.b3d")):
        b=p.read_bytes()
        files[p.name]=digest(p)
        spaces={}
        graph=b3d(p)[0]
        planes=[]
        for depth,label,kind,start in graph:
            if not depth:
                service=label=="STOS"
            if service and kind==9:
                planes.append(struct.unpack_from("<4f",b,start+56))
        if planes:
            require(len(planes)==4 and sorted(v[3] for v in planes) in ([5,5,6,6],[5,5,8,8]),
                    "unrecognized workshop planes")
        for d,n,k,o in graph:
            if not d:
                room=n
            if k==24:
                spaces[n]=struct.unpack_from("<12f",b,o+40)
            if k!=18:
                continue
            sp,ob=(b[o+i:o+i+32].split(b"\0")[0].decode("cp1251","replace") for i in (56,88))
            if ob not in ("AnmObj0004","STOS"):
                continue
            pump=ob=="AnmObj0004"
            m=spaces[sp]
            distance,name=min((math.dist(q,m[9:]),n) for n,q,r in anchors
                              if r==room and ("benzo" in n.lower())==pump)
            require(distance<30,"no station anchor")
            origin=[m[9+i]+m[3+i]*(5 if pump else 0) for i in range(3)]
            norm=math.hypot(*m[:2])
            dx,dy=(10,7) if pump else (int(max(v[3] for v in planes)),5)
            result.append((name,room,origin,m[0]/norm,m[1]/norm,dx,dy,pump,*offers[name]))
    require(len(result)==38 and {s[0] for s in result}==set(offers) and sum(s[7] for s in result)==15,"references")
    return result,fingerprint(files)


def sources(root):
    totals={14:0,15:0,21:0}
    files=sorted(p for p in root.rglob("*") if p.suffix.lower()==".b3d")
    for p in files:
        b=p.read_bytes()
        for d,n,k,o in b3d(p)[0]:
            if k==13:
                action=struct.unpack_from("<I",b,o+56)[0]
                if action in totals:
                    totals[action]+=1
    return [len(files),*totals.values()]


def money_rate(p):
    xyz=struct.unpack("<3f",struct.pack("<3f",*p))
    return math.floor(20*(1+.00025*min(math.dist(xyz,a) for a in ((-1720,3950,3),(-3000,-4715,20)))))


def samples(sites,volumes,price):
    keys=[]
    checks=[]
    def add(key,**expected):
        keys.append(key)
        checks.append(expected)

    def start(slot=21,level=500000000,installed=0,cash=10**12,mode="manual",wear=False):
        cap=volumes[slot]*(2 if installed&2048 else 1)
        add(f"Start {slot} {level} {installed} {cash} {mode}"+(" 0 0 0 100000000 0 0 200000000" if wear else ""),
            fuel=level,capacity=round(cap*1000),installed=installed,spent=0,cash=cash,receipts=0)

    def at(p,speed=0,**fields):
        add("At "+" ".join(map(str,(*p,speed))),**fields)

    first=next(i for i,s in enumerate(sites) if s[7])
    nozzle=sites[first][2]
    # Pricing origins are not automatically dispensers.
    for mode in ("manual","arcade"):
        start(mode=mode)
        for pos in ((-1720,3950,3),(-3000,-4715,20)):
            at(pos,site=-1,phase=0,receipts=0,fuel=500000000)
            add("Open",result=1,receipts=0)
    for i,(_,_,p,c,s,w,h,pump,_,mask) in enumerate(sites):
        start()
        for x,y in ((w,0),(-w,0),(0,h),(0,-h)):
            for offset in (-.01,.01):
                k=1+offset/(w if x else h)
                q=[p[0]+k*(x*c-y*s),p[1]+k*(x*s+y*c),p[2]]
                at(q,site=i if offset<0 else -1,phase=1 if offset<0 else 0)
        at(p,.5,site=i)
        add("Open",result=2,phase=1)
        at(p,-.499,site=i)
        add("Open",phase=2,result=0)
        if pump:
            rate=money_rate(p)
            amount=volumes[21]/2
            cost=round(amount*rate*100000)
            duration=math.ceil(12*amount-1e-8)
            add("Full",quote=cost,rate=rate)
            add("Pay",remaining=duration)
            add(f"Wait {duration-1}",phase=3,remaining=1,receipts=0)
            add("Wait 1",phase=4,receipts=1,fuel=10**9,spent=cost,cash=10**12-cost)
            add("Pay",result=1,receipts=1)
            start(mode="arcade")
            fee=int(2*amount)*10**6
            at(p,8,site=i,rate=20,spent=fee,receipts=1,fuel=10**9)
            at(p,8,site=i,spent=fee,receipts=1)
            at((0,0,-500),phase=0)
            at(p,8,site=i,spent=fee,receipts=1)
            start()
            at(p,site=i)
            add("Open",phase=2)
            add("Full",quote=cost)
            add("Pay",phase=3)
            add(f"Wait {duration-1}",remaining=1)
            at((0,0,-500),phase=0,spent=0,receipts=0,fuel=500000000)
            at(p,site=i)
            add("Open",phase=2,requested=0)
        else:
            for j,amount in enumerate(price):
                bit=1<<j
                if mask&bit:
                    add(f"Option {j}",options=bit,quote=amount*10**6,installed=0,result=0)
                    add(f"Option {j}",options=0,quote=0,installed=0,result=0)
                else:
                    add(f"Option {j}",options=0,quote=0,installed=0,result=1)
            add("AllRepairs",repairs=0)
            add("Cancel",spent=0)
            for j,amount in enumerate(price):
                bit=1<<j
                if not mask&bit:
                    continue
                # Isolate each purchase, then visit the same workshop
                # with the part fitted. Verify the signed replacement quote.
                cost=amount*10**6
                start(cash=cost)
                at(p,site=i)
                add("Open",phase=2)
                add(f"Option {j}",options=bit,quote=cost)
                add("Pay",installed=bit,spent=cost,cash=0,receipts=1)
                add("Pay",result=1,receipts=1)
                at((0,0,-500),phase=0,installed=bit)
                at(p,site=i)
                add("Open",phase=2,options=bit,installed=bit)
                add(f"Option {j}",options=0,quote=-cost)
                add("Pay",installed=0,spent=0,cash=cost,receipts=2,fuel=500000000)
            start(0,wear=True)
            at(p,site=i)
            add("Open",phase=2)
            add("AllRepairs",quote=1500*10**6,repairs=72)
            add("Pay",tyres=10**9,brakes=10**9,spent=1500*10**6,receipts=1)
            start(0,mode="arcade",wear=True,cash=750*10**6)
            at(p,10,site=i,tyres=900000000,brakes=950000000,spent=750*10**6,cash=0,receipts=1)
    # Unpowered trailers including oil tanks are never eligible as the cab.
    for slot,v in volumes.items():
        for extra in (0,2048):
            start(slot,0,extra)
            at(nozzle,site=first)
            add("Open",phase=2)
            add("Full",requested=round(v*(2 if extra else 1)*1000))
            add("Pay",phase=3)
            add("Wait 24000",phase=4,fuel=10**9,receipts=1)
            start(slot,0,extra,mode="arcade",cash=10100000)
            at(nozzle,5,spent=10000000,cash=100000,dispensed=5050,receipts=1)
    return keys,checks

def scenes(program,tables,root,ed,source=None,accept=False):
    origin=source or root
    evidence=rules(origin,ed)
    anchors=list(poses(root))
    offers,profile,observed=stock(origin,ed,anchors)
    price=prices(tables/"restable.txt")
    tech=(root/"vehicle.tech").read_bytes()
    volumes={}
    for i in range(80):
        o=57+2416*i
        if tech[o+2272] and not struct.unpack_from("<I",tech,o+2376)[0]:
            volumes[i]=struct.unpack_from("<f",tech,o+108)[0]
    require(len(volumes)==39,"powered slots")
    sites,world=layout(root,anchors,offers)
    keys,checks=samples(sites,volumes,price)
    with TemporaryDirectory(prefix="reht2-station-") as folder:
        stock_file=Path(folder)/"stock.txt"
        stock_file.write_bytes(profile.encode())
        cmd=[program,"--station-scan","--data",root,"--tables",tables,"--stock",stock_file]
        batch=subprocess.run(cmd,input=("\n".join(keys)+"\n").encode(),capture_output=True,timeout=20)
        require(not batch.returncode and not batch.stderr,(ed,"station-scan",batch.stderr[:300]))
        out=json.loads(batch.stdout)
        if accept:
            stock_file.write_bytes(re.sub(r"RHTS1 \d+","RHTS1 0",profile).encode())
            fail=subprocess.run(cmd,input=b"",capture_output=True,timeout=20)
            require(fail.returncode and b"wrong_edition" in fail.stderr and not fail.stdout,"stock binding")
    require(out["profile"]=="station-scan-v1" and out["prices"]==price and len(out["sites"])==len(sites),
            "different catalogue")
    for row,(name,room,p,c,s,w,h,pump,shop,mask) in zip(out["sites"],sites):
        require(row[:2]==[name,room] and row[7:]==[w*1000,h*1000,int(pump),shop,mask]
                and all(abs(x-y)<=.501 for x,y in zip(row[2:7],[q*1000 for q in p]+[c*1e6,s*1e6])),
                ("station pose",row,name,room))
    fields="result site phase rate quote requested dispensed remaining repairs options installed fuel tyres brakes spent cash receipts capacity target".split()
    require(len(out["samples"])==len(keys),"lost steps")
    for k,(row,check) in enumerate(zip(out["samples"],checks)):
        for field,value in check.items():
            actual=row[fields.index(field)]
            require(actual==value,(ed,k,keys[k],field,actual,value))
    return dict(source=evidence,offers=observed,stock=fingerprint(profile),layout=world,
                common=digest(root/"COMMON"/"COMMON.B3D"),tech=digest(root/"vehicle.tech"),
                actions=sources(origin) if accept else None,
                sites=len(sites),pumps=sum(s[7] for s in sites),records=len(offers),slots=len(volumes),
                switches=23*19,available=sum(bin(mask).count("1") for _,mask in offers.values()),
                rows=len(keys),checks=sum(map(len,checks)),output=fingerprint(out),
                rates=sorted({money_rate(s[2]) for s in sites if s[7]}))


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==TARGETS and len(set(data["programs"].values()))==3
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC,"station builds")
    hashes=[*data["programs"].values(),data["stations"]]
    for ed,result in data["results"].items():
        s=result["stations"]
        hashes.extend(s[k] for k in ("offers","stock","layout","common","tech","output"))
        require(s["source"]["binary"]==ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"]
                and s["source"]["operands"]==18,"wrong original")
        require([s[k] for k in ("sites","pumps","records","slots","switches")]==[38,15,37,39,437]
                and s["actions"]==[45,1,17,0] and s["available"]==262 and s["rows"]>5000 and s["checks"]>12500,
                "incomplete station sample")
    require(all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),"fingerprint")
    a,b=(data["results"][ed]["stations"] for ed in ("steam","gog"))
    require({k for k in a if a[k]!=b[k]}=={"source","stock"},"unexpected edition drift")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        expected={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
                  for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(expected) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==expected and
                all(r["verdict"]=="internal" and r["actual"]=="evidence/stations-reht2.md"
                    and r["original"]=="evidence/stations-original.md" for r in rows),"stale station cells")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description="Export a local offer list from a paired isolated observation.")
    parser.add_argument("--edition",choices=("steam","gog"),default="steam")
    parser.add_argument("--out",type=Path,required=True)
    opt=parser.parse_args()
    root=ARCHIVE/opt.edition/"lab13"/"game"
    _,text,_=stock(root,opt.edition,list(poses(root)))
    opt.out.write_bytes(text.encode())
