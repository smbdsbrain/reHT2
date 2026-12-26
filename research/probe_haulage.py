"""Freight continuing past player payment. All original inputs stay local."""
from collections import Counter,defaultdict
import hashlib
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from compare_orders import ARCHIVE,SERIES,SOURCE,TARGETS,digest,manifests,ref,require,way,xai
from probe_depots import listings,supply,randoms

RUN="haulage-20261225"
ATOMIC=150
CASES=tuple(f"REF-{i}" for i in range(60,66))+tuple(f"RIVAL-{i}" for i in range(16,28))+(
    "ORDER-31","ORDER-32","ORDER-33","SAVE-09","SAVE-20","SAVE-21","SAVE-22",
    "HIRE-27","HIRE-28","FIRM-15")
MODES={"sim":CASES}


def verdict(case):
    if case=="REF-65":
        return "different"
    return "match" if case.startswith("REF-") else "internal"



def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"haulage")


def identity(r):
    return tuple(r.get(key) for key in ("source","node","cargo","target"))


def originals(ed,root):
    archive=ref.load(SOURCE)["runs"][ed]
    nodes=[n for p in sorted((root/"ENV").iterdir(),key=lambda f:f.name.lower()) if p.suffix.lower()==".way"
           for _,_,names in way(p) for n in names]
    require(len(nodes)==762,"wrong graph")
    result={}
    samples=[]
    for series in SERIES:
        folder=ARCHIVE/"lab"/f"{ed}-{series}"
        files=[folder/"load.pl1",*sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:])),folder/"before.pl1"]
        frames=[]
        chain=hashlib.sha256()
        orders=[]
        pending={}
        for j,path in enumerate(files):
            raw=path.read_bytes()
            chain.update(hashlib.sha256(raw).digest())
            frames.append(listings(raw))
            current=[r for r in manifests(xai(raw),accounts=True,firms=True) if r["kind"] in (1,2)]
            require(len(current)==51 and identity(current[0])==(3,283,26,9),"unexpected career")
            if j:
                for i,(a,b) in enumerate(zip(previous[1:],current[1:]),2):
                    require(a["serial"]==b["serial"]==99999+i and a["vehicle"]==b["vehicle"],"actor changed")
                    if identity(a)==identity(b):
                        continue
                    if "cargo" in a:
                        pending[i]=(a["target"],j,a["cash"],a["rate"])
                    if "cargo" not in b or identity(b)==identity(current[0]):
                        continue
                    town,node,item,target=identity(b)
                    tag=nodes[node]
                    require(tag.startswith(f"node_store_{town:02d}") and len(tag)==15,"wrong store")
                    code=int(tag[-4:])
                    seen=0
                    for k in (j-1,j):
                        for col in (0,1):
                            if frames[k][1][code,col][:2]==(item,target):
                                seen|=1<<(k-j+1)
                    prior,at,opening,rate=pending.pop(i,(-1,j,0,0))
                    require(b["activity"]==4 and (prior<0 or prior==town),"dispatch after unload")
                    orders.append([j,i,b["vehicle"],code,target,item,seen,prior,j-at,
                                   round(b["quantity"]*1e6),round(b["rate"]*1e6),
                                   round(b["duration"]*1000),round(b["metres"]*1000),
                                   len(b["licences"]),round((b["cash"]-opening)*1e6) if prior>=0 else 0,
                                   round(rate*1e6)])
            previous=current
        require(chain.hexdigest()==archive[series]["chain"],"wrong F8 chain")
        result[series]=dict(chain=chain.hexdigest(),orders=orders)
        samples.append((series,frames))
    return result,samples


def request(rows):
    return "".join(f"{r[1]} {r[3]} {r[4]} {r[5]}\n" for r in rows).encode()

def observed_ticks(frames):
    return [round((s[1][0]-s[0][0])*120/10000) for _,s in frames]


def snapshot(result):
    f=result["firm"]
    r=f["haulers"]
    require(len(r)==1 and r[0]["driver"]==18 and f["rivals"][16][:2]==[18,72],"carrier identity")
    h=r[0]
    return [result["tick"],result["balance_micro"],f["rivals"][16][4],f["rivals"][16][5],h["town"],
            h["delivered"],h["expired"],h["ready"],h.get("code",0),h.get("target",-1),h.get("cargo",-1),
            h.get("ticket",0),h.get("quantity_micro",0),h.get("rate_micro",0),h.get("due",0),
            h.get("arrival_mm",0),h.get("progress",0),h.get("travel",0),
            h.get("entries",0),h.get("exits",0),int(h.get("local",False))]


def cli(program,root,tables,work,stock,race):
    def play(name,source,amount,*extra):
        args=[program,"--garage",tables/"vd.txt","--data",root,"--goods",tables/"merchandise.txt",
              "--vehicles",tables/"evehicles.txt","--firm","--company-save",work/(name+".rhtc")]
        if source:
            args.extend(["--company-load",work/(source+".rhtc")])
        else:
            args.extend(["--owned","64","--opening-micro","100000000000","--economy","42","--dispatch","18","9"])
        args.extend(["--wait-ticks",str(amount),"--supply",stock,*map(str,extra)])
        p=subprocess.run(args,capture_output=True,timeout=12)
        require(not p.returncode and not p.stderr,(name,p.stderr[:150]))
        return json.loads(p.stdout)
    ticks=(race[1]*1080+124999)//125000
    edge=play("edge","handoff",ticks-1)
    paid=play("paid","edge",1)
    next_job=play("next","paid",1)
    direct=play("direct","handoff",ticks+1)
    require(digest(work/"direct.rhtc")==digest(work/"next.rhtc") and direct==next_job,"split changed handoff")
    start=play("start",None,1)
    position=start["firm"]["haulers"][0]["position"]
    moving=play("moving","start",240,"--observe",*position)
    resume=play("resume","moving",120,"--observe",*position)
    local=play("local","start",360,"--observe",*position)
    require(digest(work/"local.rhtc")==digest(work/"resume.rhtc") and local==resume,"local split changed driving")
    leave=play("leave","resume",181,"--observe",0,0,10000)
    journey=(start["firm"]["haulers"][0]["arrival_mm"]*1080+124999)//125000
    first=play("first","start",journey)
    second=play("second","first",1)
    return dict(career=[snapshot(s) for s in (edge,paid,next_job,start,moving,resume,leave,first,second)],
                same=[digest(work/(a+".rhtc"))==digest(work/(b+".rhtc")) for a,b in (("direct","next"),("resume","local"))])


def scenes(program,tables,root,ed,source=None,accept=True):
    history,samples=originals(ed,root)
    rows=[row for series in SERIES for row in history[series]["orders"]]
    clocks=observed_ticks(samples)
    vehicle=tables/"evehicles.txt"
    goods=tables/"merchandise.txt"
    with TemporaryDirectory() as folder:
        work=Path(folder)
        stock=work/"supply.rhto"
        stock.write_bytes(supply(samples,goods)[0])
        p=subprocess.run([fleet_program(program),"--fleet",root,goods,vehicle,work],
                         input=(" ".join(map(str,clocks))+"\n").encode()+request(rows),
                         capture_output=True,timeout=35)
        require(not p.returncode and not p.stderr,p.stderr[:200])
        values=defaultdict(list)
        for line in p.stdout.decode().splitlines():
            k,*line=line.split()
            values[k].append([int(i) for i in line])
        require(set(values)==set("bprlm") and len(values["b"])==len(rows)
                and len(values["r"])==1 and len(values["m"])==100,"missing simulation")
        for a,b in zip(rows,values["b"]):
            require(a[1:6]==b[:5],"truck or order mismatch")
            a.extend(b[5:])
        for j,series in enumerate(SERIES):
            history[series]["charges"]=[v[1:] for v in values["m"] if v[0]==j]
        route=values["p"]
        race=values["r"][0]
        record=cli(program,root,tables,work,stock,race)
        return dict(stock=digest(stock),ev=digest(vehicle),tech=digest(root/"vehicle.tech"),
                    vd=digest(tables/"vd.txt"),sources=history,local=values["l"],routes=route,race=race,**record)


def check_history(ed,s,baseline):
    from compare_radio import fingerprint
    samples=s["sources"]
    require(set(samples)==set(SERIES),"missing F8 data")
    require(fingerprint({k:[r[:16] for r in v["orders"]] for k,v in samples.items()})=={
        "steam":"790e62b534401add6c8749860393456f0cafd79e18b7166f32c3417b48a23461",
        "gog":"cbd4f007cb68a3b2249e216e05c65a7e721101178b071b0f7d450341d0652792"}[ed],"altered F8 readings")
    factors={row[0]:row[2]*1.e-9 for row in baseline["rates"]}
    for index,name in enumerate(SERIES):
        row=samples[name]
        ref_series=baseline["archives"][name]
        require(row["chain"]==ref_series["chain"],"wrong F8 chain")
        for a in row["orders"]:
            require(a[6] in (1,2,3) and (a[7]==-1 or a[7]==a[3]//100) and
                    a[9:13]==a[16:],"different autonomous quote")
        charges=row["charges"]
        elapsed={"steam":[4536,4479],"gog":[4585,4177]}[ed][index]
        require(len(charges)==50,"wrong cohort")
        for driver,(actor,ticks,distance,debit) in enumerate(charges,2):
            require(actor==driver and ticks==elapsed and distance==ticks*125000 and
                    abs(distance/1080*2*factors[driver]-debit)<1,"distant advancement")
        for actor,_,cost,_ in ref_series["far"]:
            require(abs(cost-charges[actor-2][3])<=20000,"cost out of tolerance")
        actor,_,cost,_=ref_series["near"][0]
        require(actor==43 and cost-charges[actor-2][3]>1000000,"REF-59 status needs review")
    return factors[18]


def check_career(s,factor):
    require(s["same"]==[True,True],"resuming changed a snapshot")
    begin,length,cash,fee,qty,deadline,f=s["race"]
    require([begin,length,cash,fee,qty,deadline]==[2651,96613,39998528121,1168155916,351562500,30000] and
            abs(f*1.e-9-factor)<1.e-8,"handoff state")
    edge,paid,nxt,start,active,resumed,away,finish,another=s["career"]
    require(all(len(r)==21 and not r[6] for r in s["career"]),"invalid job history")
    require(len({r[1] for r in (edge,paid,nxt)})==1 and
            all(r[1]==100000000000 for r in s["career"][3:]),"rival charged the player")
    duration=(length*1080+124999)//125000
    travel=(duration-1)*125000
    require(edge[0]==begin+duration-1 and edge[3:]==[0,1,0,0,0,101,2,26,0,qty,fee,deadline,length,travel,travel,0,0,0]
            and abs(cash-edge[2]-travel/1080*factor*2)<1,"receipt before crossing")
    require(paid[0]==edge[0]+1 and paid[3:]==[0,2,1,0,paid[0]+1,0,-1,-1]+[0]*10 and
            abs(cash+fee-paid[2]-length*factor*2)<1,"unpaid or duplicated arrival")
    require(nxt[0]==paid[0]+1 and nxt[2]==paid[2] and nxt[3:9]==[0,2,1,0,0,204] and
            nxt[11]==23 and nxt[16:]==[0]*5,"first subsequent posting")
    require(start[0]==1 and start[2:9]==[40000000000,0,9,0,0,0,901+((next(randoms(42))*4)>>32)] and
            start[16:]==[0]*5,"independent choice")
    for r,ticks,mode in ((active,240,[1,0,1]),(resumed,360,[1,0,1]),(away,541,[1,1,0])):
        require(r[0]==1+ticks and r[3:16]==start[3:16] and r[18:]==mode and
                0<r[16]<r[15]*1080 and 0<r[17]<ticks*125000 and
                abs(start[2]-r[2]-r[17]/1080*factor*2)<1,"physical movement or bill")
    require(active[17]<resumed[17]<away[17],"non-monotone odometer")
    require(finish[0]==1+(start[15]*1080+124999)//125000 and
            finish[3:8]==[1,start[9],1,0,finish[0]+1] and finish[8:]==[0,-1,-1]+[0]*10 and
            abs(start[2]+start[13]-finish[2]-start[15]*factor*2)<1,"autonomous settlement")
    require(another[0]==finish[0]+1 and another[2:7]==finish[2:7] and
            another[8]//100==finish[4] and another[9]!=finish[4] and another[11]!=start[11] and
            another[16:]==[0]*5,"next city or ticket")
    for r in (nxt,start,another):
        require(r[9] in range(11) and r[10] in range(107) and r[11]>0 and min(r[12:14])>0 and
                r[14]>r[0] and r[15]>100000,"missing live assignment")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"road_grade","road_wake","road_first","pick_spread","race_live","life_multi","life_expense",
             "race_early","race_again","race_late","race_staff_paid","file_receiver","file_progress",
             "life_timeout","file_crc","life_bankrupt","race_overlap"}<=set(data["cases"]),"haulage suite")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    require(len(set(hashes))==6 and all(re.fullmatch("[0-9a-f]{64}",v) for v in hashes),"binaries")
    prior=ref.load(ref.EVIDENCE/"economy-reht2.json")
    boards=ref.load(ref.EVIDENCE/"depots-reht2.json")
    require(data["haulage"]==prior["economy"],"goods changed")
    for ed,result in data["results"].items():
        s=result["haulage"]
        baseline=prior["results"][ed]["economy"]
        require(s["stock"]==boards["results"][ed]["depots"]["stock"] and
                all(s[k]==baseline[k] for k in ("ev","tech","vd")),"foreign dataset")
        factor=check_history(ed,s,baseline)
        check_career(s,factor)
        require(len(s["routes"])==440 and {(a,b) for a,b,*_ in s["routes"]}==
                {(100*a+k,b) for a in range(11) for k in range(1,5) for b in range(11) if a!=b},"gate coverage")
        for code,to,before,after,mm,ticks,limit,pay in s["routes"]:
            require(2<=after<=min(before,16384) and 100000<mm<=100000000 and
                    (ticks-1)*125000<mm*1080<=ticks*125000 and ticks<limit and pay>0,"incorrect crossing")
        require(len(s["local"])==11,"missing local exit")
        for expected,(town,entered,left,ticks,progress,distance) in enumerate(s["local"]):
            require(town==expected and entered==left==1 and 0<ticks<10800 and
                    min(progress,distance)>900000*1080 and abs(progress-distance)<10000*1080,"turn or exit")
    steam,gog=(data["results"][ed]["haulage"] for ed in ("steam","gog"))
    require(all(steam[k]==gog[k] for k in ("career","race","local","routes")),"edition behaviour changed")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/haulage-reht2.md"
                        and r["original"]=="evidence/haulage-original.md" for r in rows),"stale haulage cells")
