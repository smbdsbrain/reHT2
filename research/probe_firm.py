"""Independent company census from external F8 archives and short native career checks."""
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_orders import ARCHIVE,SERIES,TARGETS,digest,manifests,ref,require,xai
from compare_race import SOURCE as RACE
from probe_depots import fingerprint,image,randoms

RUN="firm-20261225"
ATOMIC=93
CASES=("REF-48","REF-49","REF-50","REF-51","REF-52","RIVAL-10","RIVAL-11","HIRE-04",
       "HIRE-05","HIRE-14","HIRE-15","HIRE-23","HIRE-24","HUD-14","HUD-20","HUD-21",
       "FIRM-01","FIRM-02","FIRM-03","FIRM-04","FIRM-05","FIRM-06","FIRM-10","FIRM-11","SAVE-16")
MODES={"sim":CASES}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"firm")


def rules(root,ed):
    game,u,match,_,real,target=image(root/"king.exe",ed)
    delta,rate,choice,release,manual,renew,body={
        "steam":(0,0x77350,0x265ba,0x76f70,0x127360,0x24121,0x697868),
        "gog":(0xf0,0x773f0,0x2669a,0x77010,0x126b40,0x24211,0x6967c8)
    }[ed]
    # The denominator and both contributions (leader and employee) call
    # the same measurement for player classes 1 and 2.
    unit=0x1fca0+delta
    require(all(target(p+delta)==unit for p in (0x1fdb2,0x1fe46,0x1fe87)),"different weight calls")
    match(unit+16,"83f801740583f8027525")
    costs=target(unit+51)
    match(costs+43,"8b8704020000")
    add=target(costs+66)
    match(add+24,"83fe045e741d")
    match(add+45,"d981")
    match(0x1fe1d+delta,"8b88a8000000")
    match(0x1fecf+delta,"dc74241cdd98f8020000")
    match(0x1feec+delta,"dc1d")
    match(0x1fef7+delta,"f6c4017570")
    match(0x1ff39+delta,"cdcccccc536a0c51")
    match(0x1ff47+delta,"ccccf03f")
    require(real(0x1feee+delta)==real(0x1ffa6+delta),"human threshold")
    # Price, current human share, rate and an advance for 10 km.
    match(rate+46,"dd8000030000dc0d")
    match(rate+103,"dc4830dc0d")
    require(target(renew)==rate,"renewal rate")
    match(renew+5,"dc0d")
    # Two passes, only the first one checks the employer. Both skip
    # busy, selling, recruiting, racing and physically active actors.
    first,second=[target(target(choice+offset)+48) for offset in (0,65)]
    match(first+118,"39bea80000007455")
    for p,skip in ((first,8),(second,0)):
        match(p+118+skip,"8b464c83f8ff7412")
        match(p+144+skip,"845e587536")
        require(target(p+106)==0x25bb0+delta,"different readiness call")
    match(0x25bc1+delta,"8a90e801000084d2753483785402752e8b405c3d0001000074243d01010000741d83f8057418")
    # UI release and unsuccessful renewal call the same settlement.
    require(target(manual)==target(renew+73)==target(renew+428)==release,"release target")
    match(manual-25,"6a00")
    match(renew+27,"6a00")
    match(release+0x157,"f644243401")
    match(release+0x17c,"dd07d8e1")
    match(release+0x1bd,"dc01dd9e880000008919895904")
    return game,dict(payload=u(add+47)-body,threshold=real(0x1feee+delta),event=u(0x1ff3f+delta)&255,
                     multiplier=real(rate+54),base=real(rate+60),factor=real(rate+108),
                     km=real(renew+7),employer=u(first+120),release_flag=u(release+0x15b)&255)


def reference(ed):
    """The human's variant is part of the initial configuration. AI variants,
    share, serial order and number of waiters are all independent outputs."""
    sets=ref.load(RACE)["runs"][ed]
    result={}
    roster=None
    for series in SERIES:
        folder=ARCHIVE/"lab"/f"{ed}-{series}"
        files=[folder/"load.pl1",*sorted(folder.glob("checkpoint*.pl1"),key=lambda f:int(f.stem[10:])),folder/"before.pl1"]
        chain=hashlib.sha256()
        counts=[]
        for path in files:
            raw=path.read_bytes()
            chain.update(hashlib.sha256(raw).digest())
            saved=list(manifests(xai(raw),firms=True))
            actors=[r for r in saved if r["kind"] in (1,2)]
            require(all(r["share"]==0 for r in saved if r["kind"] not in (1,2)),"other market participant")
            require([r["serial"] for r in actors]==list(range(100000,100051)) and
                    [r["kind"] for r in actors]==[1]+50*[2],"active driver list")
            rows=[[i+1,r["vehicle"],round(r["share"]*10**12)] for i,r in enumerate(actors)]
            if roster is None:
                roster=rows
            require(rows==roster and abs(sum(r["share"] for r in actors)-1)<1e-12,"changed standing")
            waiting=[r for r in actors if r["activity"]==257]
            counts.append([len(waiting),sum("trailer" in r for r in waiting),sum("trailer" in r for r in actors)])
        require(chain.hexdigest()==sets[series]["chain"],"wrong F8 chain")
        result[series]=dict(chain=chain.hexdigest(),counts=counts)
    return result,roster


def expected(table,vehicles):
    """Read payload directly from fixed records. No values from reHT2."""
    data=table.read_bytes()
    slots={data[57+i*2416+2342:57+i*2416+2372].split(b"\0")[0].lower():i for i in range(43)}
    items=re.findall(rb'\(\s*vehicle\s+\S+\s+"([^"]+)"\s+\d+\s+(\w+)\s+(\([^)]*\)|\w+)\s+(\d+)',vehicles.read_bytes())
    require(len(items)==158,"incomplete fleet")
    out={}
    for i,(name,kind,ai,price) in enumerate(items):
        if b"trucker" in ai:
            k=slots[name.lower()]
            out[i]=[k,round(struct.unpack_from("<f",data,57+k*2416+272)[0]*1000),int(price),kind]
    return out


def advance(price,weight,total):
    # Round only the final amount. Python uses arbitrary precision integers.
    return (price*10_000_000*(total+4*weight)+512*total)//(1024*total)


def sweep(rows,catalog):
    people=[i for parity in (0,1) for i in catalog if i%2==parity][:50]
    require(len(people)==50 and len(rows)==128,"missing population")
    for seed,row in enumerate(rows,1):
        waiting=row[1:21]
        require(len(row)==31 and row[0]==seed and len(set(waiting))==20 and set(waiting)<=set(people),
                "duplicate driver or wrong role")
        available=[(j+2,i) for j,i in enumerate(people) if i not in waiting and catalog[i][3]==b"lorry"]
        draws=randoms(seed)
        selected=[]
        for _ in range(5):
            selected.extend(available.pop(next(draws)%len(available)))
        require(selected==row[21:],"changed field")
    return fingerprint(rows)


def verify_career(rows,people):
    require(len(rows)==36 and len(people)==51,"partial campaign")
    mass=people[0][3]
    cash=10_000_000_000_000
    ticks=wins=tickets=champion=0
    for i,row in enumerate(rows,1):
        if not tickets:
            wins+=1
            ticks+=2651
            tickets+=1 if wins<3 else 2 if wins<8 else 3
            cash+=1422673725
        tickets-=1
        price=people[i][-1]
        fee=advance(price,mass,574640000)
        cash-=price*1000000+fee
        mass+=people[i][3]
        event=int(not champion and mass*100>=51*574640000)
        champion|=event
        require(row==[i,mass,574640000,fee,cash,ticks,wins,event,champion],("contract",i))
    require(sum(r[7] for r in rows)==1 and rows[31][7]==1 and wins==15,"missing event")


def session(program,root,tables,paid,trained,after):
    common=["--data",root,"--goods",tables/"merchandise.txt","--vehicles",tables/"evehicles.txt"]

    def garage(path,*args):
        p=subprocess.run([program,"--garage",tables/"vd.txt",*common,"--company-load",path,
                          "--firm",*args],capture_output=True,timeout=12)
        require(not p.returncode and not p.stderr,p.stderr[:120])
        return json.loads(p.stdout)

    begin=garage(paid)
    stalls=begin["market"]
    active=[r for r in stalls if r[2]=="hire"]
    require(len(stalls)==len({r[0] for r in stalls})==55 and len({r[1] for r in active})==len(active)==20,
            "market population")
    pick=next(r for r in active if r[1]==72)
    hire=garage(paid,"--near",*map(str,pick[3:6]),"--hire-here","auto","--company-save",trained)
    require(hire["status"]=="hired" and hire["selected"]["id"]==72 and hire["selected"]["slot"]==19
            and hire["selected"]["capacity_kg"]==10600 and hire["selected"]["hp"]==269 and
            hire["market"]==[s for s in stalls if s!=pick],"changed stand after hire")
    repeat=garage(trained)
    require(repeat["firm"]==hire["firm"] and repeat["market"]==hire["market"],"contract lost")
    p=subprocess.run([program,*common,"--company-load",trained,"--offer","AUTO_MECCANO","21",
                      "--seed","42","--race","--parking","--traffic","--hud","--player"],
                      input=b"Num+\n120 Up Centre\nNum-\n",capture_output=True,timeout=12)
    require(p.returncode==3 and not p.stderr,p.stderr[:120])
    race=json.loads(p.stdout.splitlines()[-1])["race"]
    grid=[[r["carrier"],r["variant"],r["start"]] for r in race["rivals"]]
    require([[r[0],r[1]] for r in race["traffic"]["parking"]]==[[r[0],r[1]] for r in active if r!=pick]
            and not set(r[1] for r in active).intersection(r[1] for r in grid),"parked rival or duplicate work")
    fire=garage(trained,"--dismiss","2","--company-save",after)
    decline=garage(after,"--dismiss","2")
    require(fire["status"]=="dismissed" and decline["status"]=="not_employee" and
            decline["firm"]==fire["firm"] and fire["market"]==hire["market"],"repeated dismissal")
    def record(row):
        f=row["firm"]
        return [row["balance_micro"],f["logo"],f["licences"],len(f["leaders"]),*f["leaders"][0]]
    return dict(stand=pick[0],quote=hire["advance_micro"],grid=grid,
                money=[record(r) for r in (begin,hire,fire)],staff=hire["firm"]["staff"],
                moves=[hire["transaction_micro"],fire["transaction_micro"],decline["transaction_micro"]],
                snapshots=[digest(s) for s in (paid,trained,after)])


def scenes(program,tables,root,ed,source=None,accept=True):
    game,limits=rules(source or root,ed)
    tech=root/"vehicle.tech"
    goods,ev=tables/"merchandise.txt",tables/"evehicles.txt"
    catalog=expected(tech,ev)
    with TemporaryDirectory() as work:
        paid,trained,after=[Path(work)/(x+".rhtc") for x in ("paid","trained","after")]
        p=subprocess.run([fleet_program(program),"--fleet",root,goods,ev,paid],capture_output=True,timeout=25)
        require(not p.returncode and not p.stderr,p.stderr[:200])
        data=defaultdict(list)
        for line in p.stdout.decode().splitlines():
            tag,*words=line.split()
            data[tag].append([int(k) for k in words])
        require(set(data)==set("rpbw") and data["b"]==[[2651,2001422673725,1]],"invalid start")
        records,original=reference(ed)
        people=data["r"]
        require([[row[0],row[1],row[4]] for row in people]==original,"incorrect roster or saved share")
        for _,variant,slot,grams,_,quote in people:
            k,weight,price,_=catalog[variant]
            require(k==slot and grams==weight and quote==advance(price,8000000,574640000),
                    "wrong chassis, payload or advance")
        people=[[*row,catalog[row[1]][2]] for row in people]
        verify_career(data["w"],people)
        selection=sweep(data["p"],catalog)
        run=session(program,root,tables,paid,trained,after)
    return dict(game=game,limits=limits,ev=digest(ev),tech=digest(tech),vd=digest(tables/"vd.txt"),
                records=records,people=people,career=data["w"],selection=selection,session=run)


def verdict(case):
    return "match" if case.startswith("REF-") else "internal"


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC,"firm report")
    require({"rank_exact","rank_low","rank_high","rank_tractor","pay_both","pay_pair","pay_return",
             "pool_twin","pool_block","pool_last","pool_fill","save_growth","save_rival","save_last",
             "save_market","save_recursive","pay_underflow"}<=set(data["cases"]),"missing branches")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    previous=ref.load(ref.EVIDENCE/"streak-reht2.json")
    require(data["firm"]==previous["streak"],"changed merchandise")
    market=ref.load(ref.EVIDENCE/"market-reht2.json")
    old=ref.load(RACE)["runs"]
    for ed,result in data["results"].items():
        s=result["firm"]
        require(all(s[k]==previous["results"][ed]["streak"][k] for k in ("ev","tech","game")) and
                s["vd"]==market["inputs"]["vd"] and
                s["limits"]==dict(payload=272,threshold=.51,event=12,multiplier=4.,base=1.,factor=1/1024,
                                  km=10.,employer=168,release_flag=1),"different edition or rules")
        require(set(s["records"])==set(SERIES),"missing F8 series")
        for key,sample in s["records"].items():
            counts=[[20,8,22] for _ in range({"steam":{"wave14route":32,"ai02":33},
                                               "gog":{"wave14route":33,"ai02":35}}[ed][key])]
            if ed=="gog" and key=="wave14route":
                counts[-1]=[17,8,22]
            require(sample["chain"]==old[ed][key]["chain"] and sample["counts"]==counts,"wrong saved population")
        rows=s["people"]
        require(fingerprint([[r[0],r[1],r[4]] for r in rows])==
                "0ff125c7a2f3048f48b1d522e81e5664c2d84a52235ddda23e46018c743bbb10" and
                sum(r[3] for r in rows)==574640000,"changed standings")
        for _,_,slot,grams,pct,quote,price in rows:
            require(0<=slot<39 and abs(grams/574640000*10**12-pct)<.501 and
                    quote==advance(price,8000000,574640000),"measured share or rate")
        verify_career(s["career"],rows)
        require(s["selection"]=="29e3aed52cfd99609ca7ac52e0a188995bef28fd9be73f2521ffe5da21d88d37" and fingerprint(rows)=="545a81be94895cf7aac3e9b1ecab6e097f5a89d35a2981515959cd593b5e8bc3","roster drift")
        run=s["session"]
        require(run["money"]==[[2001422673725,0,1,51,1,0,1,8000000,13921760],
                               [1969092771525,1,0,50,1,1,2,18600000,32368091],
                               [2001092771525,0,0,51,1,0,1,8000000,13921760]] and
                run["quote"]==329902200 and run["moves"]==[-32329902200,32000000000,0] and
                run["staff"]==[dict(driver=2,variant=72,slot=19,advance_micro=329902200,
                                    remaining_mm=10000000,asset_micro=32000000000,cash_micro=32329902200)] and
                run["stand"]==63 and run["grid"]==[[19,74,1],[12,60,1],[21,78,1],[15,66,0],[14,64,0]],
                "incorrect employment, balance or rival")
        hashes.extend(run["snapshots"])
    require(len(hashes)==len(set(hashes))==12 and all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),
            "binary or account snapshots")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/firm-reht2.md"
                        and r["original"]=="evidence/firm-original.md" for r in rows),"stale firm cells")
