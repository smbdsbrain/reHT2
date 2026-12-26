"""Short account, payroll and competing firm checks on user-supplied editions."""
from collections import defaultdict
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_orders import ARCHIVE,SERIES,TARGETS,digest,manifests,ref,require,xai
from probe_depots import fingerprint,image,randoms
from probe_firm import expected,advance

RUN="economy-20261225"
ATOMIC=135
CASES=tuple(f"REF-{i}" for i in range(53,60))+(
    "FIRM-07","FIRM-08","FIRM-12","FIRM-13","FIRM-14","RIVAL-06","RIVAL-12","RIVAL-13","RIVAL-14",
    "RIVAL-15","HIRE-11","HIRE-12","HIRE-13","HIRE-19","HIRE-20","HIRE-25","HIRE-26",
    "SAVE-17","SAVE-18","SAVE-19","HUD-26")
MODES={"sim":CASES}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"economy")


def rules(root,edition):
    game,u,match,ptr,real,target=image(root/"king.exe",edition)
    d,p,body,pick,hire={
        "steam":(0,0,0x697868,0x5ef70,0x76bc0),
        "gog":(0xe0,0xf0,0x6967c8,0x5ef00,0x76c60)
    }[edition]
    # The task is scheduled only for a negative balance. The dispatcher
    # visits it strictly after the deadline and the callback rechecks cash.
    match(0x26f3d+d,"dd8688000000dc1d")
    match(0x26f49+d,"dfe0f6c401745a")
    require(target(0x26f75+d)==0x26fc0+d and target(0x26ffc+d)==target(0x2d9a5+d),"clock")
    match(0x26fdc+d,"0c01")
    match(0x27001+d,"dc05")
    match(0x2d9ae+d,"dc5910dfe0f6c441741c")
    require(u(ptr(0x27013+d))==0x427020+d,"debt callback")
    match(0x27030+d,"dd8188000000dc1d")
    match(0x27041+d,"dfe0f6c4018b416074040bc2")
    match(0x2706b+d,"84c074156a006a0c")
    require(real(0x26f45+d)==real(0x27038+d)==0,"cash threshold")
    # The same rate is charged on movement and requested at renewal.
    require(target(0x240e5+p)==target(0x24121+p),"different rate basis")
    match(0x240f7+p,"dcabb8000000dd93b8000000dc1d")
    match(0x24109+p,"dfe0f6c4010f84")
    match(0x2412c+p,"83c404dc9e88000000dfe0f6c44175")
    require(real(0x24105+p)==0 and real(0x24128+p)==real(0x241c4+p),"renewal threshold")
    match(0x241f4+p,"837b5402")
    match(0x2422a+p,"c1e004d980")
    match(0x24306+p,"dcab80000000dd9b80000000")
    # Period from the immediate actually assigned in each edition.
    match(0x3507e+d,"bf")
    match(0x35179+d,"5e18897e1cc74620")
    match(0x35185+d,"c74628")
    require(u(0x35188+d)==0x429930+d and target(0x2993b+d)==0x29380+d and
            target(0x29942+d)==0x29340+d,"recruitment entry")
    require(real(0x29360+d)==real(0x29373+d),"growth scale")
    match(0x29947+d,"3bf00f8d")
    match(0x2998e+d,"bf02000000be01010000")
    match(0x299a7+d,"8b91880000008b818c0000003bd074")
    match(0x299c8+d,"397954754139715c743c")
    match(0x29ba0+d,"83fe010f8f")
    require(target(0x29b05+d)==pick and target(0x29b4f+d)==hire,"wrong hiring call")
    return game,dict(delay=real(0x27003+d),flag=u(0x2703d+d),event=u(0x27072+d)&255,
                     metres=real(0x240f3+p),km=real(0x24128+p),tech=u(0x2422f+p)-body,
                     owned=real(0x24264+p),solo=real(0x24302+p),growth=real(0x29360+d),
                     interval=struct.unpack("<d",struct.pack("<II",0,u(0x3507f+d)))[0],
                     ceiling=u(ptr(0x2996f+d)))


def archives(ed):
    """Select by state and starting range only. Never infer distance from money."""
    frozen=ref.load(ref.EVIDENCE/"firm-reht2.json")["results"][ed]["firm"]
    result={}
    # Evaluate a zero movement for each independent chassis once, then
    # reuse it for every corresponding parked interval.
    request=[(i,0.) for i in range(2,52)]
    for series in SERIES:
        folder=ARCHIVE/"lab"/f"{ed}-{series}"
        files=[folder/"load.pl1",*sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:])),folder/"before.pl1"]
        chain=hashlib.sha256()
        parked=0
        remote=[]
        local=[]
        for i,path in enumerate(files):
            raw=path.read_bytes()
            chain.update(hashlib.sha256(raw).digest())
            data=xai(raw)
            clock=struct.unpack_from("<d",data,64)[0]
            current=[r for r in manifests(data,positions=True,accounts=True,firms=True) if r["kind"] in (1,2)]
            require(len(current)==51,"bad saved economy")
            if i:
                for driver,(a,b) in enumerate(zip(previous[1:],current[1:]),2):
                    require(a["serial"]==b["serial"]==99999+driver and a["vehicle"]==b["vehicle"],"identity")
                    if a["activity"]==b["activity"]==257:
                        require(a["xyz"]==b["xyz"] and a["cash"]==b["cash"],"parked account changed")
                        parked+=1
                    if i==1 and a["activity"]==0:
                        metres=(clock-prior)*50/3.6
                        request.append((driver,metres))
                        delta=round((a["cash"]-b["cash"])*1e6)
                        rows=remote if math.dist(a["xyz"],previous[0]["xyz"])>400 else local
                        rows.append([driver,a["vehicle"],delta,len(request)-1])
            previous,prior=current,clock
        require(frozen["records"][series]["chain"]==chain.hexdigest(),"F8 source drift")
        result[series]=dict(chain=chain.hexdigest(),parked=parked,far=remote,near=local)
    return result,request


def run_cli(program,root,tables,work):
    def firm(name,*options):
        p=subprocess.run([program,"--garage",tables/"vd.txt","--data",root,"--goods",tables/"merchandise.txt",
                          "--vehicles",tables/"evehicles.txt","--firm","--company-load",work/(name+".rhtc"),
                          *options],capture_output=True,timeout=10)
        require(not p.returncode and not p.stderr,p.stderr[:180])
        return json.loads(p.stdout)

    def wait(name,ticks,after):
        return firm(name,"--wait-ticks",str(ticks),"--company-save",work/(after+".rhtc"))

    paid,worked=firm("paid"),firm("worked")
    race=firm("race")
    before=wait("race",race["firm"]["next_hire"]-race["tick"],"due")
    after=wait("due",1,"hired")
    require(after["status"]=="waited" and after["firm"]==firm("group")["firm"] and
            digest(work/"hired.rhtc")==digest(work/"group.rhtc"),"split decision changed")
    ai=[]
    for row in (race,before,after):
        f=row["firm"]
        ai.append([row["tick"],len(f["leaders"]),*f["rivals"][16],*f["rivals"][4]])
    start=firm("debt")
    edge=wait("debt",960,"edge")
    saved=firm("edge","--dismiss","2","--company-save",work/"refund.rhtc")
    solvent=wait("refund",1,"clear")
    failed=wait("edge",1,"failure")
    restored=firm("failure")
    debt=[[x["tick"],x["status"],x["balance_micro"],int(x["firm"]["bankrupt"]),x["firm"]["event"],
           x["firm"]["debt_due"]] for x in (start,edge,saved,solvent,failed,restored)]
    return dict(ai=ai,debt=debt,payroll=[x["firm"]["payroll"][0] for x in (paid,worked)],
                saves={p.stem:digest(p) for p in work.glob("*.rhtc")})



def verify_population(draws,drivers,factors):
    require(len(draws)==128 and len(drivers)==len(factors)==52,"incomplete sweep")
    capital=41_000_000_000-round(factors[18]*200_000)
    for seed,row in enumerate(draws,1):
        chosen=next(randoms(seed))%50+2
        price=drivers[chosen]*1_000_000
        cost=price+advance(drivers[chosen],8000000,574640000)
        bought=chosen!=18 and cost<capital
        require(row==[seed,chosen if bought else 0,capital-cost if bought else capital,
                     int(not bought),int(bought)],("hire",seed))


def scenes(program,tables,root,ed,source=None,accept=True):
    game,limits=rules(source or root,ed)
    tech=root/"vehicle.tech"
    vehicle=tables/"evehicles.txt"
    data=tech.read_bytes()
    catalog=expected(tech,vehicle)
    refs,requests=archives(ed)
    with TemporaryDirectory() as folder:
        work=Path(folder)
        p=subprocess.run([fleet_program(program),"--fleet",root,tables/"merchandise.txt",vehicle,work],
                         input="".join(f"{n} {d:.15f}\n" for n,d in requests).encode(),
                         capture_output=True,timeout=20)
        require(not p.returncode and not p.stderr,p.stderr[:200])
        values=defaultdict(list)
        for line in p.stdout.decode().splitlines():
            k,*row=line.split()
            values[k].append([int(i) for i in row])
        require(set(values)==set("cpwrh") and len(values["p"])==len(requests)
                and len(values["r"])==len(values["w"])==1,"missing output")
        require(values["p"][:50]==[[i,0] for i in range(2,52)],"charge while parked")
        costs=[0]*52
        prices=[0]*52
        for i,row in enumerate(values["c"],2):
            actor,v,rate,solo,staff=row
            slot,_,price,_=catalog[v]
            factor=struct.unpack_from("<f",data,57+slot*2416+156)[0]
            require(i==actor and rate==round(factor*1e9) and solo==round(factor*20000000) and
                    staff==round(factor*200000),"operating rate")
            costs[i]=factor
            prices[i]=price
        verify_population(values["h"],prices,costs)
        for series,s in refs.items():
            for sample in s["far"]+s["near"]:
                actor,amount=values["p"][sample[3]]
                require(actor==sample[0],"driver changed")
                sample[3]=amount
        cli=run_cli(program,root,tables,work)
    return dict(game=game,limits=limits,ev=digest(vehicle),tech=digest(tech),vd=digest(tables/"vd.txt"),
                archives=refs,rates=values["c"],draws=values["h"],ride=values["r"][0],work=values["w"][0],cli=cli)


def verdict(case):
    if case=="REF-59":
        return "different"
    return "match" if case.startswith("REF-") else "internal"


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC,"economy header")
    require({"debt_deadline","debt_equal","debt_load","debt_second","debt_short","wage_split","wage_huge",
             "wage_full","wage_lacking","run_chase","run_refund","run_cost","ai_shortage","ai_parked",
             "ai_growth","ai_pay","ai_choice","rhc_owner","rhc_debt","rhc_prepaid"}<=set(data["cases"]),
            "economy branches missing")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    require(data["economy"]==prior["firm"],"merchandise changed")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    for ed,result in data["results"].items():
        s=result["economy"]
        baseline=prior["results"][ed]["firm"]
        require(all(s[k]==baseline[k] for k in ("ev","tech","game","vd")),"edition or tables changed")
        require(s["limits"]==dict(delay=8.,flag=65536,event=12,metres=.001,km=10.,tech=156,owned=.00002,
                                  solo=.002,growth=42000.,interval=30.,ceiling=7),"changed rules")
        require(set(s["archives"])==set(SERIES),"missing F8 controls")
        for series,a in s["archives"].items():
            archive=baseline["records"][series]
            require(a["chain"]==archive["chain"] and a["parked"]==sum(r[0] for r in archive["counts"][1:]),
                    "parked sample drift")
            require(len(a["far"])==26 and all(abs(r[3]-r[2])<=20000 for r in a["far"]) and
                    len(a["near"])==1 and a["near"][0][:2]==[43,122] and
                    a["near"][0][2]-a["near"][0][3]>1000000,"unexpected control range")
        require(fingerprint(s["archives"])=={
            "steam":"b23bc2d037bbad525820efd96c3ab87ee8828297b27bb906b5d65890cc26b179",
            "gog":"e5f1997cdea097634b524eb5ea90e33d692a5611bca4a3ba6a6d7a72b1f09912"}[ed],"altered F8 readings")
        require(len(s["rates"])==50 and fingerprint(s["rates"])==
                "7829f8651ccf055b601065a11e084b9c51c74e8be934d7719fcb61868bf50abd","changed cost factors")
        rates=[0.]*52
        prices=[0]*52
        for line in s["rates"]:
            i,v,rate,solo,staff=line
            who=baseline["people"][i-1]
            require(who[:2]==[i,v],"different roster")
            rates[i]=rate/1e9
            prices[i]=who[-1]
            require(abs(solo-rate/50)<=.52 and abs(staff-rate/5000)<=.51,"travel amount")
        verify_population(s["draws"],prices,rates)
        require(sum(bool(r[1]) for r in s["draws"])==36,"different recruitment")
        ride=s["ride"]
        start,finish,win,travel,earned,balance,tickets,decision,human=ride
        require(ride[:3]==[172800,175451,645] and travel==45728157678 and earned==1752233874 and
                balance==40_000_000_000+earned-round(travel/1e9*rates[18]*2000) and tickets==1 and
                decision==start+30*120 and human==2000948449150,"rival receipt or expenses")
        cli=s["cli"]
        cost=prices[6]*1000000+advance(prices[6],8000000,574640000)
        expected_ai=[[tick,51,18,72,0,0,balance,1,1,6,44,0,0,40_000_000_000,0,0] for tick in (finish,decision)]
        expected_ai.append([decision+1,50,18,72,0,1,balance-cost,0,1,6,44,18,0,40_000_000_000+cost,0,0])
        require(cli["ai"]==expected_ai,"rival hire or licence")
        opening,old,new,mm,expense,gross,closing,credit=s["work"]
        require(opening==baseline["session"]["money"][1][0] and old==baseline["session"]["quote"] and
                new==advance(prices[18],18600000,574640000) and mm==192512 and gross==1443657360 and
                abs(expense-mm*.02*rates[18])<1 and closing==opening+gross-expense and
                credit==old*10_000_000-mm*new,"payroll")
        require(cli["payroll"]==[[2,new,m,m//new] for m in (old*10_000_000,credit)],"remaining distance")
        require(cli["debt"]==[[5270,"firm",-32000000000,0,0,[6230]],
                              [6230,"waited",-32000000000,0,0,[6230]],
                              [6230,"dismissed",0,0,0,[6230]],[6231,"waited",0,0,0,[]],
                              [6231,"bankrupt",-32000000000,1,12,[]],
                              [6231,"bankrupt",-32000000000,1,0,[]]],"debt boundary or repeated loss")
        saves=cli["saves"]
        require(set(saves)==set("clear debt due edge failure group hired paid race refund worked".split()) and
                saves["hired"]==saves["group"],"save after split wait")
        hashes.extend(v for k,v in saves.items() if k!="hired")
    require(len(hashes)==len(set(hashes))==26 and all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),
            "program or save fingerprints")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/economy-reht2.md"
                        and r["original"]=="evidence/economy-original.md" for r in rows),"stale economy cells")
