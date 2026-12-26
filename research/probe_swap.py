"""Employee control and in-flight waybill handover on external datasets."""
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from compare_orders import TARGETS,digest,ref,require
from probe_incidents import image

RUN="swap-20261225"
ATOMIC=137
CASES=("HIRE-17","HIRE-18","HIRE-29","HIRE-30","HIRE-31","HIRE-32","HIRE-33",
       "FIRM-16","FIRM-17","FIRM-18","MAP-10","MAP-11","HUD-27","HUD-28",
       "RIVAL-28","RIVAL-29","RIVAL-30","ORDER-34","ORDER-35","ORDER-36",
       "SAVE-23","SAVE-24","SAVE-25","SAVE-26")
MODES={"sim":CASES}


def verdict(case):
    return "internal"


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"swap")


def dispatch_rule(root,ed):
    # Different original executables. Validate the F4 call site, flag,
    # destination and conditional jump around price and forfeiture.
    game,_,match,_,_,target=image(root/"king.exe",ed)
    site,callee={"steam":(0x127474,0x738c0),"gog":(0x126c54,0x73910)}[ed]
    match(site-28,"6a 01 51 8d 44 24 18 8b cc 50 e8")
    match(site-12,"8d 54 24 20 8b cc 52 e8")
    require(target(site)==callee,"F4 destination")
    match(site+5,"83 c4 0c 85 c0 0f 85")
    match(callee+51,"57 bf 01 00 00 00 23 f7 0f 85 b1 00 00 00")
    return game,[site,callee,1,177]


def snapshot(result):
    f=result["firm"]
    owner,staff=f["map"]
    h,=f["haulers"]
    a,=f["staff"]
    cab=f["cab"]
    require(result["owned"]["id"]==owner["variant"] and a["variant"]==staff["variant"] and
            [owner["controlled"],staff["controlled"]]==[True,False] and
            [owner["driver"],owner["carrier"],staff["driver"],staff["carrier"]]==[1,1,2,18] and
            owner["logo"]==staff["logo"]==f["logo"]==1 and h["driver"]==18 and not h["ready"] and
            not h["expired"] and not h["delivered"] and f["rivals"][16][1]==staff["variant"] and
            h["cargo"]==staff["cargo"] and h["due"]==staff["due"],"wrong vehicle, position or contract")
    def truck(marker,bill):
        return [marker["variant"],*marker["xyz_mm"],marker["speed_mm_s"],marker["yaw_urad"],marker["wheel_urad"],
                marker["cargo"],marker["due"],bill["code"],bill["target"],bill["ticket"],
                bill["quantity_micro"],bill["rate_micro"],bill["progress"],bill["travel"]]
    return dict(player=truck(owner,cab),employee=truck(staff,h),clock=result["tick"],
                money=[result["balance_micro"],a["cash_micro"],a["advance_micro"],f["payroll"][0][2]],
                body=[cab["gear"],cab.get("odometer_mm",0),cab.get("fuel_ppb",10**9),cab["integrity_ppb"]],
                market=[f["total_g"],*f["leaders"][0]],payout=result["transaction_micro"])


def scenes(program,tables,root,ed,source=None,accept=True):
    from probe_depots import archived,supply
    game,rule=dispatch_rule(source or root,ed)
    ev,vd,goods=[tables/name for name in ("evehicles.txt","vd.txt","merchandise.txt")]
    with TemporaryDirectory() as temp:
        work=Path(temp)
        stock=work/"stock.rhto"
        stock.write_bytes(supply(archived(ed),goods)[0])
        def save(key):
            return work/(key+".rhtc")
        p=subprocess.run([fleet_program(program),"--fleet",root,goods,ev,save("hire")],
                         capture_output=True,timeout=10)
        require(not p.returncode and not p.stderr,(ed,p.stderr[:200]))
        fleet=[list(map(int,row.split())) for row in p.stdout.splitlines()]
        def play(name,prior,*options,fail=False):
            args=[program,"--garage",vd,"--data",root,"--goods",goods,"--vehicles",ev,"--firm",
                  "--company-load",save(prior),"--company-save",save(name),*map(str,options)]
            p=subprocess.run(args,capture_output=True,timeout=10)
            if fail:
                require(p.returncode and b"invalid_exchange" in p.stderr and not save(name).exists(),"stale employee")
                return
            require(not p.returncode and not p.stderr,(name,p.stderr[:200]))
            return snapshot(json.loads(p.stdout))
        play("bad","hire","--exchange",18,fail=True)
        a=play("pair","hire","--send",2,9,"--supply",stock,"--wait-ticks",241,"--collect-load",301)
        b=play("first","pair","--exchange",2)
        c=play("left","first","--drive",12,"D",1000,0,"L")
        d=play("second","left","--exchange",2)
        e=play("right","second","--drive",15,"D",1000,0,"R")
        f=play("third","right","--exchange",2)
        play("one","pair","--exchange",2,"--drive",5,"D",1000,0,"L")
        play("split","one","--drive",7,"D",1000,0,"L")
        play("cycle","first","--exchange",2)
        repeat=[digest(save(p))==digest(save(q)) for p,q in (("split","left"),("cycle","pair"))]
        require(all(repeat),"cab file drift")
        return dict(game=game,rule=rule,stock=digest(stock),ev=digest(ev),vd=digest(vd),
                    tech=digest(root/"vehicle.tech"),fleet=fleet,frames=[a,b,c,d,e,f],same=repeat)



def check_trace(result):
    require(result["same"]==[True,True],"RHTC diverged across restarts")
    frames=result["frames"]
    require(len(frames)==6 and [r["clock"] for r in frames]==[2892,2892,2904,2904,2919,2919],"unexpected clock")
    a,b,c,d,e,f=frames
    require(all(r["market"]==[574640000,1,1,2,18600000,32368091] and
                r["body"][3]==10**9 and r["money"][1:3]==[32329902200,329902200] for r in frames),
            "ownership, contract or cargo damage changed")
    require(a["player"]==[64,-3007500,-4615000,20000,0,-350,0,27,211499,301,9,25,
                          415186363,6554647723,0,0] and
            a["employee"]==[72,2435278,-550000,210000,13889,0,0,18,234497,902,0,75,
                            25027778,6916334458,240*125000,240*125000],"initial route or quantity")
    require(a["money"][0]==1969092766767 and a["money"][3]==3289217473953308 and a["payout"]==-4758,
            "initial payroll")
    for start,end in ((a,b),(c,d),(e,f)):
        require(end["player"]==start["employee"] and end["employee"]==start["player"] and
                end["money"]==start["money"] and end["payout"]==0,"exchange changed a truck or account")
    for start,end,sign in ((b,c,1),(d,e,-1)):
        require(end["money"][0]-start["money"][0]==end["payout"]<0 and
                end["money"][3]<start["money"][3],"travel cost or advance")
        for role in ("player","employee"):
            x,y=start[role],end[role]
            require(len(y)==16 and y[0]==x[0] and y[1]>x[1] and y[3]==x[3] and
                    y[7:14]==x[7:14] and y[14]>x[14] and y[15]>x[15],"wrong waybill or progress")
        x,y=start["player"],end["player"]
        require(y[4]>x[4] and sign*(y[2]-x[2])>0 and sign*(y[5]-x[5])>0 and sign*y[6]>0,
                "pedals or steering on the wrong vehicle")
        gear,mm,fuel,_=end["body"]
        require(gear>=2 and 0<fuel<10**9 and mm>0 and abs(mm-(y[15]-x[15])/1080)<10,
                "wrong gearbox, odometer or fuel")
    require(a["body"]==b["body"]==d["body"]==[1,0,10**9,10**9] and f["body"]==c["body"] and
            c["employee"][14:]==[12*125000]*2,"cab or local mileage did not return")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"pick_stale","pick_failed","pick_same","pair_employee","pair_duplicate","pair_cycle","pair_three",
             "move_local","move_split","move_reverse","move_hand","end_deadline","end_expire","end_double",
             "save_exchange","save_slot","save_checksum","save_world","save_gear"}<=set(data["cases"]),
            "incomplete swap checks")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    require(len(set(hashes))==6 and all(re.fullmatch("[0-9a-f]{64}",v) for v in hashes),"binaries")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    boards=ref.load(ref.EVIDENCE/"depots-reht2.json")
    require(data["swap"]==prior["firm"],"merchandise catalogue changed")
    for ed,result in data["results"].items():
        s=result["swap"]
        baseline=prior["results"][ed]["firm"]
        require(s["stock"]==boards["results"][ed]["depots"]["stock"] and
                all(s[k]==baseline[k] for k in ("ev","tech","vd","game")),"wrong edition")
        require(s["rule"]=={"steam":[0x127474,0x738c0,1,177],"gog":[0x126c54,0x73910,1,177]}[ed],
                "unknown exchange path")
        people=baseline["people"]
        total=sum(p[3] for p in people)
        require(len(people)==51 and s["fleet"]==[p[:3]+[total,p[5]] for p in people[1:]],"incorrect driver binding")
        check_trace(s)
    a,b=[data["results"][ed]["swap"] for ed in ("steam","gog")]
    require(a["frames"]==b["frames"] and a["fleet"]==b["fleet"],"edition drift")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/swap-reht2.md"
                        and r["original"]=="evidence/swap-original.md" for r in rows),"stale swap cells")
