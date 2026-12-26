"""Resume the road world with the original input stream and an independent ledger."""
import argparse
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from compare_orders import TARGETS, digest, ref, require
from probe_depots import archived, expected, supply
from probe_firm import expected as vehicle_data, advance
from probe_journey import order_reference
from probe_shift import tools

RUN="continuity-20261226"
ATOMIC=204
CASES=("SAVE-36","SAVE-37","SAVE-38","SAVE-39","SAVE-40","SAVE-41","FLOW-25","FLOW-26","DEAL-28","HIRE-40","HIRE-41","FIRM-22","CLOCK-08","ORDER-42")
MODES={"sim":CASES}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"continuity")


def verdict(case):
    return "internal"


def compare(resumed,whole,path,reference):
    for key in ("ticks","slot","x","y","z","yaw","speed","peak_speed","crossings","impacts","contacts",
                "job","road","company","career","visual","weather","input_runs","input_events"):
        require(resumed.get(key)==whole.get(key),f"restart changed {key}")
    for key in ("room","rooms","terrain","dents","tunnel"):
        require(resumed["world"][key]==whole["world"][key],f"restart changed world.{key}")
    require(path.read_bytes()==reference.read_bytes(),"different career journals")


def command(binary,root,tables,stock,gate,seed):
    return [binary,"--headless","--lite","--world","--vehicle","21","--quality","2","--data",root,
            "--career",str(gate),"--seed",str(seed),"--goods",tables/"merchandise.txt",
            "--fleet",tables/"evehicles.txt","--supply",stock,"--dealers",tables/"vd.txt"]


def scenes(program,tables,root,ed,source=None,accept=True):
    original=source or root
    result=dict(game=digest(original/"king.exe"),tech=digest(original/"vehicle.tech"))
    order_reference(ed,result)
    binary=tools(program)["trip"]
    blob,pools=supply(list(archived(ed)),tables/"merchandise.txt")
    with TemporaryDirectory(prefix="reht2-continuity-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(blob)
        result["supply"]=digest(stock)
        start=folder/"start.rhtk"
        resumed=folder/"restored.rhtk"
        baseline=folder/"full.rhtk"
        ledger=folder/"owner.rhtc"

        def run(*options,gate=104,seed=274,code=0,failure=None):
            cmd=command(binary,root,tables,stock,gate,seed)+list(map(str,options))
            p=subprocess.run(cmd,capture_output=True,timeout=140)
            if failure:
                require(p.returncode and failure in p.stderr and not p.stdout,(options,p.stderr[:200]))
                return None
            require(p.returncode==code and not p.stderr,(ed,options,p.returncode,p.stderr[:220]))
            data=json.loads(p.stdout)
            a=data["career"]
            require(data["ticks"]+a["initial"]==a["board"]==data["company"]["clock"] and
                    data["company"]["slot"]==data["slot"] and data["world"]["peak_rooms"]<=24,
                    "company or clock disconnected")
            if a["empty"]:
                require(data["job"]["fee_cents"]==data["job"]["credit_micro"]==0,"income without a bill")
            return data

        wet="--rival 21 --traffic 7 --patrols --gang --radars --stations manual --weather --climate 1 --clock-second 73000 --fair 0 --sky wiper@90 --sky low@100".split()
        keys="--park 85 221 --business 231 drop --business 260 load --at 15 cb-toggle --at 16 cb-call --at 17 cb-truce --at 18 cb-confirm".split()
        partial=run(*wet,*keys,"--ticks",330,"--run-save",start)
        # The second invocation receives no old key or business commands.
        after=run(*wet,"--ticks",370,"--run-load",start,"--run-save",resumed)
        all_at_once=run(*wet,*keys,"--ticks",700,"--run-save",baseline)
        compare(after,all_at_once,resumed,baseline)
        j=after["career"]
        require(partial["ticks"]==after["resumed"]==330 and after["ticks"]==700 and
                j["log"][-1]["retained"]==j["log"][-1]["live"] and j["log"][-1]["live"]>=7 and
                after["weather"]["wet_ppm"]==1000000 and after["weather"]["wiping"] and
                after["weather"]["lights"]==1 and after["job"]["tick"]==441,"reloaded contract")
        result["storm"]=dict(at=after["resumed"],end=after["ticks"],road=j["road_tick"],
                             events=after["input_events"],kept=j["log"][-1]["live"],ticket=j["ticket"],
                             cash=after["company"]["cash"],wear=after["road"]["odometer_mm"])
        if not accept:
            check_result(ed,result,False)
            return result
        before=baseline.read_bytes()
        bad=folder/"broken.rhtk"
        bad.write_bytes(before[:-1])
        run(*wet,"--ticks",1,"--run-load",bad,"--run-save",baseline,failure=b"invalid career journal")
        run(*wet,"--ticks",1,"--run-load",start,"--run-save",baseline,seed=275,failure=b"incompatible career journal")
        require(baseline.read_bytes()==before,"failed load replaced last usable career")
        result["guard"]=dict(truncated=True,changed_seed=True,preserved=True)

        decline="--solo --business 4 drop --business 6 load --business 9 drop".split()
        left=run(*decline,"--cash",2000,"--ticks",969,"--run-save",start)
        right=run("--solo","--ticks",6,"--run-load",start,"--run-save",resumed,code=3)
        lost=run(*decline,"--cash",2000,"--ticks",975,"--run-save",baseline,code=3)
        compare(right,lost,resumed,baseline)
        require(not left["career"]["bankrupt"] and right["career"]["bankrupt"],"lost grace period")
        result["debt"]=dict(resumed=right["resumed"],end=right["ticks"],cash=right["company"]["cash"])

        visit="--free --solo --visit 550 inspect".split()
        part=run(*visit,"--ticks",811,"--run-save",start,gate=802)
        end=run(*visit,"--ticks",2489,"--run-load",start,"--run-save",resumed,gate=802)
        direct=run(*visit,"--ticks",3300,"--run-save",baseline,gate=802)
        compare(end,direct,resumed,baseline)
        c=end["career"]
        require(part["career"]["approaching"]==550 and part["speed"]>0 and end["speed"]==0 and
                c["stand"]==c["visited"]==550 and c["visit_ok"] and not end["impacts"] and
                c["detour"]>1 and all(e["action"]!="load" for e in c["log"]),"wall or missing parking offer")
        result["detour"]=dict(resumed=end["resumed"],arrival=c["log"][-1]["tick"],marks=c["detour"],
                              stand=c["stand"],hits=end["impacts"])
        refused=run("--free","--solo","--visit",550,"hire","--ticks",3300,gate=802,code=3)
        require(refused["career"]["log"][-1]["result"]=="no_licence" and
                refused["company"]["cash"]==40000000000 and not refused["career"]["employees"],"free employee")

        reserve="--free --stand 233".split()
        part=run(*reserve,"--business",1,"order",71,"--ticks",19,"--run-save",start)
        end=run(*reserve,"--business",20,"order",72,"--ticks",1,"--run-load",start)
        require(part["career"]["collection"]==end["career"]["collection"] and
                end["career"]["log"][-1]["result"]=="pending","lost reservation")
        result["reserved"]=dict(node=end["career"]["collection"],cash=end["company"]["cash"])

        pair="--rival 21 --traffic 1 --pickup 0302".split()
        part=run(*pair,"--ticks",41900,"--run-save",start)
        end=run(*pair,"--ticks",2200,"--run-load",start,"--run-save",resumed)
        direct=run(*pair,"--ticks",44100,"--run-save",baseline)
        compare(end,direct,resumed,baseline)
        require(part["career"]["empty"] and part["speed"]!=0 and end["career"]["loads"] and
                end["career"]["log"][-1]["live"]==end["career"]["log"][-1]["retained"]==1,
                "empty transfer not continuous")
        result["pickup"]=dict(resumed=end["resumed"],loaded=end["career"]["log"][-1]["tick"],
                              ticket=end["career"]["ticket"],paid=end["company"]["cash"],
                              local=end["job"]["tick"])

        travel="--rival 21 --traffic 1 --visit 291".split()
        part=run(*travel,"hire","--ticks",43500,"--run-save",start,"--company-save",ledger,seed=38)
        end=run(*travel,"hire","--ticks",6000,"--run-load",start,"--run-save",resumed,seed=38)
        direct=run(*travel,"hire","--ticks",49500,"--run-save",baseline,seed=38)
        compare(end,direct,resumed,baseline)
        separately=run("--free","--ticks",6000,"--company-load",ledger,seed=38)
        c=end["career"]
        hold=part["career"]["workers"][0]
        worker=c["workers"][0]
        log=c["log"]
        require([e["action"] for e in log]==["load","close","drive","approach","inspect","drive","hire"]
                and log[1]["result"]=="paid" and all(log[1][k]==log[2][k] for k in ("x","y","mm","speed","tick"))
                and log[4]["result"]=="parked" and log[4]["mm"]>log[2]["mm"] and abs(log[4]["speed"])<50
                and c["visit_ok"] and log[6]["result"]=="hired" and not end["impacts"] and
                not end["company"]["licences"] and c["employees"]==1 and c["moving_peak"]>=1,
                "discontinuous drive or failed contract")
        require(hold["pickup"]==302 and hold["pickup_mm"]>0 and not hold["ticket"] and
                hold["employee_cash"]==-log[-1]["delta"] and worker["employee_mm"]>hold["employee_mm"] and
                worker["ticket"] and worker["distance"] and worker["pickup"]==-1 and not worker["paid"]
                and separately["career"]["workers"][0]["ticket"]==worker["ticket"] and
                separately["career"]["workers"][0]["employee_cash"]==hold["employee_cash"],
                "premature billing or missing transfer")
        ticket=next(expected(pools,[hold["ready"]],38))["posts"][26]
        fleet=vehicle_data(original/"vehicle.tech",tables/"evehicles.txt")
        price=fleet[worker["variant"]][2]
        weight=fleet[63][1]  # the employer's vehicle contributes to the rate
        require(ticket[0]==hold["pickup"] and ticket[6]==worker["ticket"] and ticket[3]==worker["target"]
                and hold["employee_cash"]==price*1000000+advance(price,weight,574640000),
                "price or live order not supported by source data")
        result["hire"]=dict(paid=log[1]["tick"],parked=log[4]["tick"],metres=(log[4]["mm"]-log[1]["mm"])//1000,
                            account=worker["account"],driver=worker["driver"],vehicle=worker["variant"],
                            price=hold["employee_cash"],resumed=end["resumed"],departed=hold["pickup_mm"],
                            gate=hold["pickup"],loaded=hold["ready"],ticket=worker["ticket"],town=worker["target"],
                            travel=worker["distance"],licences=end["company"]["licences"])

        bought=run(*travel,"buy","--ticks",43100,"--run-save",start,seed=134)
        continued=run(*travel,"buy","--ticks",400,"--run-load",start,seed=134)
        log=continued["career"]["log"]
        require(log[-1]["result"]=="bought" and log[-1]["delta"]<0 and
                log==bought["career"]["log"] and bought["slot"]==continued["slot"] and
                bought["company"]["cash"]==continued["company"]["cash"] and not continued["impacts"] and
                all(x[0]!=291 for x in continued["career"]["market"]),"duplicate sale or stale truck")
        result["trade"]=dict(slot=continued["slot"],variant=continued["company"]["variant"],
                             paid=log[-1]["tick"],price=-log[-1]["delta"],cash=log[-1]["cash"])
    check_result(ed,result)
    return result


def check_result(ed,d,accept=True):
    order_reference(ed,d)
    require(d["supply"]==ref.load(ref.EVIDENCE/"depots-reht2.json")["results"][ed]["depots"]["stock"],"wrong assortment")
    require(d["storm"]==dict(at=330,end=700,road=700,events=7,kept=19,ticket=15,
                             cash=38672233845,wear=23588),("storm",d["storm"]))
    if not accept:
        return
    require(d["guard"]==dict(truncated=True,changed_seed=True,preserved=True),"unprotected file")
    require(d["debt"]==dict(resumed=969,end=970,cash=-655532310),"debt")
    require(d["detour"]==dict(resumed=811,arrival=2629,marks=26,stand=550,hits=0),"parking path")
    require(d["reserved"]==dict(node=262,cash=38200000000),"broker")
    require(d["pickup"]==dict(resumed=41900,loaded=42360,ticket=5222427,paid=42653720938,local=1740),"loading gate")
    require(d["hire"]==dict(paid=41299,parked=42969,metres=60,account=2,driver=19,vehicle=74,
                            price=32329902200,resumed=43500,departed=9153,gate=302,loaded=45111,ticket=27,
                            town=0,travel=391424,licences=0),("hire",d["hire"]))
    require(d["trade"]==dict(slot=19,variant=73,paid=42969,price=12053286965,cash=30334866782),"exchange")

def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"journal_continue","event_ticket_large","damage_command_order","damage_company_size",
             "parking_bypass","route_updated","dispatch_bytes","dispatch_resume","dispatch_retry",
             "dispatch_exchange","dispatch_snapshot","dispatch_alternate","dispatch_trailer"}<=set(data["cases"]),"continuity cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"continuity binaries")
    require(data["continuity"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        check_result(ed,result["continuity"])
    if matrix:
        check_exchange(data,ref.load(ref.EVIDENCE/"continuity-exchange.json"))
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/continuity-reht2.md"
                        and r["original"]=="evidence/continuity-original.md" for r in rows),"stale continuity cells")

def exchange(binary,root,tables,stock,directory,create=False):
    """Continue the same physical files on other machines. No generated game assets."""
    if create:
        directory.mkdir(parents=True,exist_ok=False)
    require(directory.is_dir(),"missing input folder")
    result={}
    with TemporaryDirectory(prefix="reht2-exchange-") as tmp:
        for name,cut,seed,gate,args in [
                ("hire",43500,38,104,"--rival 21 --traffic 1 --visit 291 hire"),
                ("road",811,274,802,"--free --solo --visit 550 inspect"),
                ("race",503,274,104,"--rival 21 --traffic 3")]:
            src=directory/(name+".rhtk")
            refpath=directory/(name+"-end.rhtk")
            dst=refpath if create else Path(tmp)/(name+".rhtk")
            cmd=command(binary,root,tables,stock,gate,seed)+args.split()
            if create:
                subprocess.run([*cmd,"--ticks",str(cut),"--run-save",src],capture_output=True,check=True,timeout=140)
            p=subprocess.run([*cmd,"--ticks","110","--run-load",src,"--run-save",dst],capture_output=True,timeout=140)
            require(not p.returncode and not p.stderr,(name,p.stderr[:150]))
            d=json.loads(p.stdout)
            require(d["resumed"]==cut and d["ticks"]==cut+110 and dst.read_bytes()==refpath.read_bytes(),
                    "cross-platform divergence at "+name)
            result[name]=[cut,digest(src),digest(dst)]
    return result


def check_exchange(summary,data):
    from quick_coverage import signature
    require(data["signature"]==signature(data) and data["run"]==summary["run"]==RUN and
            data["targets"]==summary["visual_programs"] and data["producer"]=="win64" and
            data["ticks"]==110 and set(data["editions"])=={"steam","gog"},"wrong exchange group")
    for ed,files in data["editions"].items():
        scene=summary["results"][ed]["continuity"]
        require(set(files)=={"hire","road","race"} and files["hire"][0]==scene["hire"]["resumed"]
                and files["road"][0]==scene["detour"]["resumed"] and files["race"][0]==503,
                "wrong transfer checkpoint")
        hashes=[v for record in files.values() for v in record[1:]]
        require(len(hashes)==len(set(hashes))==6 and all(len(f)==3 for f in files.values()) and
                all(re.fullmatch("[0-9a-f]{64}",v) for v in hashes),"wrong transfer files")


def merge_exchange(summary,rows):
    from quick_coverage import signature
    editions={}
    seen=set()
    for row in rows:
        names=[t for t,v in summary["visual_programs"].items() if v["trip"]==row["program"]]
        games=[ed for ed,v in summary["results"].items() if v["continuity"]["game"]==row["game"]]
        require(len(names)==len(games)==1,"unknown executable in exchange")
        target,ed=names[0],games[0]
        require((ed,target) not in seen and row["create"]==(target=="win64") and
                row["supply"]==summary["results"][ed]["continuity"]["supply"] and
                editions.setdefault(ed,row["files"])==row["files"],"divergent or duplicate exchange")
        seen.add((ed,target))
    require(seen=={(ed,t) for ed in ("steam","gog") for t in TARGETS},"incomplete exchange")
    result=dict(run=RUN,producer="win64",targets=summary["visual_programs"],ticks=110,editions=editions)
    result["signature"]=signature(result)
    check_exchange(summary,result)
    return result


if __name__=="__main__":
    parser=argparse.ArgumentParser(description="Export or replay three saved careers on an independent target")
    parser.add_argument("--merge",type=Path,nargs=6)
    parser.add_argument("--out",type=Path)
    for option in ("trip","data","tables","supply","directory"):
        parser.add_argument("--"+option,type=Path)
    parser.add_argument("--create",action="store_true")
    args=parser.parse_args()
    if args.merge:
        from quick_coverage import audit
        summary=ref.load(ref.EVIDENCE/"continuity-reht2.json")
        audit(summary)
        report=merge_exchange(summary,[json.loads(p.read_bytes()) for p in args.merge])
    else:
        if not all((args.trip,args.data,args.tables,args.supply,args.directory)):
            parser.error("supply --trip, --data, --tables, --supply and --directory")
        report=dict(program=digest(args.trip),game=digest(args.data/"king.exe"),supply=digest(args.supply),
                    create=args.create,files=exchange(args.trip,args.data,args.tables,args.supply,args.directory,args.create))
    if args.out:
        args.out.write_bytes((json.dumps(report,indent=1)+"\n").encode())
    else:
        print(json.dumps(report))
