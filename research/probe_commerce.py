"""Inspect supplied tables, route a commercial order and check its complete cash ledger."""
from compare_orders import TARGETS,digest,ref,require
from probe_incidents import image
from coverage_inventory import chunks
from probe_firm import expected
from pathlib import Path
from tempfile import TemporaryDirectory
import hashlib
import json
import math
import re
import struct
import subprocess

RUN="commerce-20261225"
ATOMIC=137
CASES=("DEAL-04","DEAL-08","DEAL-13","DEAL-15","DEAL-17","DEAL-18","CB-14","HUD-22",
       "FLOW-06","DEAL-20","DEAL-21","DEAL-22","DEAL-23","DEAL-24","HUD-32","SAVE-29",
       "SAVE-30","HIRE-36","FLOW-13")
MODES={"sim":CASES}
U=1000000
PRICES=[8700,4500,4600,7800,1000,900,12500,90,500,2000,1500,500,3000,1200,11500,5400,4200,2500,550]


def verdict(case):
    return "internal"


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"commerce")


def rules(game,ed):
    sha,_,match,_,real,target=image(game,ed)
    m,v,far={"steam":(0,0,0),"gog":(224,80,-80)}[ed]
    def scalar(at,opcode="dc0d"):
        match(at,opcode)
        return real(at+2)
    match(0x33c75+m,"dd8088000000dc642478dd9888000000")
    match(0x33cab+m,"a1")
    match(0x33e50+m,"83482802")
    match(0x33e67+m,"095028")
    require(target(0x33d8e+m)==(0x21a20 if ed=="steam" else 0x21b10),"placement")
    return sha,dict(used=scalar(0x73631+v),stolen=scalar(0x73640+v,"dd05"),wear=scalar(0x736b9+v),
            legal=[scalar(q+m) for q in (0x333f6,0x3359e)],minimum=scalar(0x576ca+far,"dc1d"),
            slope=scalar(0x3389b+m),base=scalar(0x338a4+m,"dc05"),threshold=real(0x33cac+m),
            scale=scalar(0x33cd7+m),weight=[scalar(0x343bd+m),scalar(0x3470f+m,"dc05"),scalar(0x34715+m,"dc3d")])


def positions(root):
    # The numbering includes every RNOD, even where no car can be parked.
    out={}
    node=0
    for f in sorted((root/"ENV").iterdir(),key=lambda f:f.name.lower()):
        if f.suffix.lower()!=".way":
            continue
        tower=dict(chunks(f.read_bytes()))["WTWR"]
        for _,room in chunks(dict(chunks(tower))["GDAT"]):
            for r in (dict(chunks(v)) for k,v in chunks(room) if k=="RNOD"):
                name=r["NNAM"].rstrip(b"\0").decode().lower()
                if re.fullmatch(r"node_car_\d{4}|old_car_.*|hidden_car_.*|node_stolen_.*",name):
                    out[node]=(name,int.from_bytes(r["FLAG"],"little"),struct.unpack("<3d",r["POSN"]))
                node+=1
    return out


def catalogue(tech,ev,vd,rows):
    source=expected(tech,ev)
    labels=re.findall(rb'\(\s*vehicle\s+(\S+)\s+"[^"]+"\s+(\d+)',ev.read_bytes())
    order=re.findall(rb'\(\s*(\S+)\s+\.\s+"',vd.read_bytes())
    index={key:i for i,(key,_) in enumerate(labels)}
    eligible={}
    for key in order:
        i=index.get(key)
        if i in source:
            eligible.setdefault(source[i][0],[]).append(i)
    ids=[i for group in eligible.values() for i in group]
    require(len(order)==160 and len(index)==158 and len(eligible)==28 and len(ids)==len(source)==len(rows)==108,
            "incomplete fleet")
    for i,r in zip(ids,rows):
        price=source[i][2]
        require(r==[i,source[i][0],int(labels[i][1]),price,price*U,price*650000,price*450000,price*292500],
                ("title, colour or price",i))
    return ids,hashlib.sha256(json.dumps(rows).encode()).hexdigest()


def chain(program,root,goods,ev,vd,prices,ids,where):
    with TemporaryDirectory() as tmp:
        base=[program,"--data",root,"--goods",goods,"--vehicles",ev]
        def garage(before,after,*args):
            cmd=[program,"--garage",vd,*base[1:],"--shop-table",prices]
            if before: cmd+=["--company-load",Path(tmp)/before]
            if after: cmd+=["--company-save",Path(tmp)/after]
            p=subprocess.run([*cmd,*map(str,args)],capture_output=True,timeout=10)
            require(not p.returncode and not p.stderr,("garage",p.stderr[:160]))
            return json.loads(p.stdout)
        seed=garage(None,"start","--owned",63,"--opening-micro",200000*U,"--populate",42)
        points={i:p for i,(name,flag,p) in where.items() if name.startswith("node_car") and flag}
        require(len(where)==92 and len(points)==6 and len(seed["market"])==55,"WAY sites")
        for i,_,_,x,y,z,_ in seed["market"]:
            require(i not in points and where[i][2]==(x,y,z),"map identity")
        def call(row,channel):
            i,_,_,x,y,z,_=row
            command=["--near",x,y,z,"--call-"+channel]
            preview=garage("start",None,*command)
            quote=preview["dispatch"]
            d,j=min((math.dist(where[i][2],p),j) for j,p in points.items() if math.dist(where[i][2],p)>500)
            require(preview["node"]==i and j==quote["node"] and tuple(quote["position"])==points[j] and
                    quote["district"]==int(where[j][0][-4:-2]) and d>500,"wrong handover address")
            return command,quote
        command,legal=call(seed["market"][0],"dealer")
        normal=garage("start","retail",*command,"--order-car",legal["variants"][0])
        retail=garage("retail",None,"--near",*legal["position"],"--buy-here")
        require(normal["status"]=="reserved" and retail["status"]=="bought" and not retail["title"],"retail")
        seller=next(s for s in seed["market"] if where[s[0]][0].startswith(("hidden_car","node_stolen")))
        command,q=call(seller,"mafia")
        require(q["variants"]==ids and q["flags"]==2,"broker did not offer full selection")
        failed=garage("start","miss",*command,"--order-car",64)
        require(failed["status"]=="scammed" and not failed["reserved"] and "collection" not in failed and
                failed["market"]==seed["market"] and failed["dispatch"]==q,"broker failure")
        good=garage("miss","held",*command,"--order-car",64)
        require(good["status"]=="reserved" and good["reserved"]["id"]==64 and good["dispatch"]==q and
                good["collection"]==dict(node=q["node"],issued=0,flags=2) and good["market"][:-1]==seed["market"] and
                good["market"][-1]==[q["node"],64,"reserved",*q["position"],0],"reservation")
        denied=garage("held",None,"--collect")
        require(denied["status"]=="pending" and denied["balance_micro"]==good["balance_micro"],"remote exchange")
        bought=garage("held","car","--near",*q["position"],"--buy-here")
        require(bought["status"]=="bought" and not bought["reserved"] and bought["owned"]["id"]==64 and
                bought["title"]==2 and bought["market"]==seed["market"] and not bought["fee_micro"] and
                "collection" not in bought and bought["ask_micro"]==bought["value_micro"],"collection")
        sold=garage("car","clean","--trade",63)
        require(sold["status"]=="bought" and not sold["title"] and sold["owned"]["id"]==63,"resale")
        def drive(name):
            p=subprocess.run([*base,"--company-load",Path(tmp)/name,"--offer","AUTO_MECCANO","21",
                "--solo","--pilot","--traffic","--signals","--patrols","--event","cancel@3","--hud"],
                capture_output=True,timeout=12)
            require(p.returncode==3 and not p.stderr,("short road",p.stderr[:180]))
            d=json.loads(p.stdout)
            require(d["hud"]["tick"]==3 and d["hud"]["cash_micro"]==d["balance_micro"],"HUD clock")
            return [d["race"]["traffic"].get("street",{}).get("wanted",0),d["hud"]["vehicle_price"],d["opening_micro"]]
        # A re-save on another process must preserve even the exact generator state.
        stamps=[]
        for name,version,size in (("start",3,1460),("miss",3,1460),("retail",14,1512),
                                  ("held",14,1512),("car",14,1488),("clean",3,1460)):
            receipt=Path(tmp)/name
            raw=receipt.read_bytes()
            require(len(raw)==size and struct.unpack_from("<4sII",raw)==(b"RHTC",version,size),"save header")
            if version==14:
                garage(name,name+".roundtrip")
                require((Path(tmp)/(name+".roundtrip")).read_bytes()==raw,"noncanonical reservation or title")
            stamps.append(digest(receipt))
        return dict(saves=stamps,points=sorted(points),broker=seller[3:6],node=q["node"],fee=q["fee_micro"],
                retail=[legal["node"],legal["fee_micro"],len(legal["variants"]),retail["owned"]["id"],
                        normal["transaction_micro"],retail["transaction_micro"]],
                ledger=[z["balance_micro"] for z in (seed,failed,good,bought,sold)],
                prices=[bought["ask_micro"],bought["difference_micro"],sold["value_micro"]],
                before=drive("car"),after=drive("clean"))


def scenes(program,tables,root,ed,source=None,accept=True):
    ev,vd,goods,prices=[tables/name for name in ("evehicles.txt","vd.txt","merchandise.txt","restable.txt")]
    game,constants=rules((source or root)/"king.exe",ed)
    p=subprocess.run([fleet_program(program),"--fleet",root,goods,ev,vd,prices],capture_output=True,timeout=20)
    require(not p.returncode and not p.stderr,(ed,p.stderr[:250]))
    counts,parts,*rows,stop=[list(map(int,line.split())) for line in p.stdout.splitlines()]
    tech=root/"vehicle.tech"
    ids,stock=catalogue(tech,ev,vd,rows)
    result=dict(game=game,tech=digest(tech),ev=digest(ev),vd=digest(vd),prices=digest(prices),
                constants=constants,counts=counts,parts=parts,stock=stock,stop=stop,
                flow=chain(program,root,goods,ev,vd,prices,ids,positions(root)))
    check_trace(result)
    return result


def check_trace(result):
    c=result["constants"]
    require(c==dict(used=.65,stolen=.45,wear=5000,legal=[300,300],minimum=500,slope=.66,base=6600,
                    threshold=.7,scale=U,weight=[4545.454545454546,1000,1]),"original terms")
    require(result["counts"]==[158,160,28,92,35,6] and result["parts"]==PRICES,"catalogue")
    require(result["stock"]=="d5a41884a32ce82d1e36ebf6d5c31c1d5ded1421ed5942e1fdba6e600d593d3f","price grid")
    f=result["flow"]
    require(len(f["saves"])==len(set(f["saves"]))==6 and
            all(re.fullmatch("[0-9a-f]{64}",v) for v in f["saves"]),"missing company snapshot")
    require(f["points"]==[50,189,262,293,339,423] and f["node"]==262 and f["broker"]==[-1625,-2800,50],
            "wrong location")
    metres=min(math.dist(f["broker"],base) for base in [(-1720,3950,3),(-3000,-4715,20)])
    fee=round((c["base"]+c["slope"]*metres)*U)
    listed=22000*U
    used=listed*45//100
    gain=listed-used
    start=200000*U
    left=start-2*fee
    require(f["fee"]==fee and f["ledger"]==[start,start-fee,left,left+gain,left] and
            f["prices"]==[used,-gain,listed],"failed and successful fees, exchange and resale")
    require(f["before"]==[22000,9900,left+gain] and f["after"]==[0,22000,left],"automatic patrol flag")
    require(f["retail"]==[50,1200*U,16,71,-1200*U,-10000*U],"legal alternative")
    fine,at_stop,worn,fixed,bill,tick,balance,equipment,loss,trade,end=result["stop"]
    require(fine==listed*8//10 and at_stop==2000000*U-2*fee+gain-fine,"patrol debit")
    require([worn,fixed,bill,equipment]==[8650,12400,3750*U,PRICES[17]*U],"repair and equipment")
    require(tick==2045 and balance==at_stop-bill+1940173725 and loss==66259285 and
            trade==used+equipment-loss and end==balance+trade-listed,"end-to-end receipt")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"value.both","value.change","stock.tie","stock.taken","radio.leave","order.scarce",
             "order.retry","mafia.reject","mafia.delivery","save.mismatch","save.nesting","save.node",
             "career.debt","career.back","career.save","counter.workshop","counter.leave"}<=set(data["cases"]),"missing commerce cases")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    require(len(set(hashes))==6 and all(re.fullmatch("[0-9a-f]{64}",v) for v in hashes),"binaries")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    require(data["commerce"]==prior["firm"],"merchandise catalogue changed")
    for ed,result in data["results"].items():
        s=result["commerce"]
        baseline=prior["results"][ed]["firm"]
        require(all(s[k]==baseline[k] for k in ("ev","tech","vd","game")),"wrong edition")
        require(s["prices"]==ref.load(ref.EVIDENCE/"stations-reht2.json")["stations"],"wrong shop prices")
        check_trace(s)
    a,b=[data["results"][ed]["commerce"] for ed in ("steam","gog")]
    require(all(a[k]==b[k] for k in ("constants","counts","parts","stock","stop")) and
            {k:v for k,v in a["flow"].items() if k!="saves"}=={k:v for k,v in b["flow"].items() if k!="saves"},
            "edition drift")
    require(set(a["flow"]["saves"]).isdisjoint(b["flow"]["saves"]),"edition identity missing")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/commerce-reht2.md"
                        and r["original"]=="evidence/commerce-original.md" for r in rows),"stale commerce cells")
