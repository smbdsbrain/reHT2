"""Short live-cab transitions on the installed Steam and GOG data."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

from atomic_build import delivery_program,probe_program,stage_trip_files
from probe_continuity import command,compare
from probe_depots import TARGETS,ARCHIVE,digest,fingerprint,ref,require,archived,supply
from probe_swap import dispatch_rule

RUN="handover-20261226"
ATOMIC=147
PANEL="d5b944f425dc333d02852ac9ddb15573b73e236707c8f4c475d538099a58dccc"
JOURNAL={"steam":"e82e3f7ab88c8346c549e0eda8d0a4ed07f6e201082326ee3244c855fedea96f",
         "gog":"dd57eee995cb9b6491eb25968e64c99bc6de390f27bb7a54354dd06e964eca8b"}
CASES=("HIRE-42","HIRE-43","HIRE-44","FIRM-23","CLOCK-09","ORDER-43","HUD-36",
       "FLOW-27","FLOW-28","SAVE-42","SAVE-43")


def verdict(case):
    return "internal"


def scenes(trip,tables,ed,local_copy,extra=None):
    root=ARCHIVE/ed/"lab13/game"
    game,dispatch=dispatch_rule(root,ed)
    source=ref.load(ref.EVIDENCE/"continuity-reht2.json")["results"][ed]["continuity"]
    require(game==source["game"] and digest(root/"vehicle.tech")==source["tech"],"different installation")
    blob,_=supply(list(archived(ed)),tables/"merchandise.txt")
    with TemporaryDirectory(prefix="reht2-cabs-") as tmp:
        folder=Path(tmp)
        if local_copy:
            dest=folder/"game"
            dest.mkdir()
            stage_trip_files(root,dest)
            for name in ("vehicle.tech","merchandise.sch","WEATHER.INI","TRUCK.INI"):
                shutil.copyfile(root/name,dest/name)
            root=dest
        stock=folder/"stock.rhto"
        stock.write_bytes(blob)
        require(digest(stock)==source["supply"],"wrong assortment")
        start=folder/"crew.rhtc"
        cut=folder/"cut.rhtk"
        baseline=folder/"direct.rhtk"
        resumed=folder/"resume.rhtk"
        args=command(trip,root,tables,stock,104,38)+["--traffic","1","--rival","21"]

        def run(ticks,keys="",*,save=None,load=None,hire=False,code=0,auto=False):
            cmd=(args[:-2] if auto else args)+["--ticks",str(ticks),*keys.split()]
            if hire:
                cmd+=["--visit","291","hire","--company-save",start]
            elif load:
                cmd+=["--run-load",load]
            else:
                cmd+=["--company-load",start]
            if save:
                cmd+=["--run-save",save]
            p=subprocess.run(cmd,capture_output=True,timeout=140)
            require(p.returncode==code and not p.stderr,(ed,keys,p.returncode,p.stderr[:150]))
            d=json.loads(p.stdout)
            a=d["career"]
            require(a["initial"]+d["ticks"]==d["company"]["clock"]==a["board"] and
                    d["slot"]==d["company"]["slot"] and not d["impacts"] and
                    len(a["workers"])==a["employees"]==1 and not d["company"]["licences"],"world or staff changed")
            return d

        # Create one RHTC with a paid driver per edition. All later cases
        # branch here, including both sides of the RHTK replay comparison.
        hired=run(49500,"--business 43500 exchange 2",hire=True)
        a=hired["career"]
        staff=a["workers"][0]
        prior=source["hire"]
        require(a["log"][-2]["result"]=="hired" and a["log"][-1]["result"]=="inactive_or_busy" and
                a["log"][-1]["tick"]+1==prior["resumed"] and not a["log"][-1]["delta"] and
                staff["ticket"]==prior["ticket"] and staff["variant"]==prior["vehicle"] and
                staff["distance"]==prior["travel"] and staff["employee_cash"]==prior["price"] and
                staff["odometer_mm"]>staff["distance"] and staff["tyres_ppb"]<10**9,"failed preparation")
        switch="--business 17 exchange 2"
        again="--business 160 exchange 2"
        partial=run(90,switch,save=cut)
        after=run(260,again,save=resumed,load=cut)
        whole=run(350,switch+" "+again,save=baseline)
        compare(after,whole,resumed,baseline)
        require(after["resumed"]==90 and after["crew_page"]==whole["crew_page"] and
                after["warehouse_page"]==whole["warehouse_page"],"page or resume point")
        c=whole["career"]
        opening,leave,take,depart,back=c["log"]
        require([e["action"] for e in c["log"]]==["load","leave","exchange","leave","exchange"] and
                c["log"][:3]==partial["career"]["log"],"command order")
        for one,two in ((leave,take),(depart,back)):
            require(two["result"]=="switched" and one["road"]==two["road"]==one["tick"]==two["tick"] and
                    one["cash"]==two["cash"] and not one["delta"] and not two["delta"] and
                    one["live"]==two["retained"] and one["slot"]!=two["slot"] and
                    abs(one["x"]-two["x"])>1000000 and two["gear"]>=2,"spurious cost, step, or teleport")
        first=partial["career"]["workers"][0]
        last=c["workers"][0]
        for key in ("ticket","due","rate","integrity"):
            require(opening[key]==leave[key]==first[key]==back[key] and
                    staff[key]==take[key]==depart[key]==last[key],"order moved to wrong truck: "+key)
        require(first["account"]==last["account"]==2 and first["driver"]==last["driver"]==19 and
                first["variant"]==whole["company"]["variant"]==63 and
                last["variant"]==partial["company"]["variant"]==74 and
                c["ticket"]==back["ticket"] and c["due"]==back["due"] and
                partial["career"]["due"]==take["due"] and first["speed_mm_s"]<back["speed"]<3000 and
                first["odometer_mm"]==leave["mm"]+first["distance"] and
                last["odometer_mm"]==depart["mm"]+last["distance"] and
                last["employee_mm"]>first["employee_mm"]>staff["employee_mm"] and
                last["employee_cash"]==staff["employee_cash"] and not whole["company"]["receipts"],
                "driver or truck accounting")
        panel=partial["crew_page"]
        bill=partial["warehouse_page"]
        require(panel[2].split()[:3]==[">","2","63"] and "0104 > 0800" in panel[3] and
                panel[-1]=="exchange / switched" and bill[1].startswith("0302 > 0000") and
                bill[-1]=="ESTIMATE  $4279.63" and "BASE RATE" in bill[-2] and
                "LEFT 13:19" in bill[5],"stale control pages")

        denial="--business 1 exchange 2 --business 3 exchange 19 --business 4 exchange 1 --business 7 exchange 77"
        both=run(105," ".join((denial,switch,switch)))
        log=both["career"]["log"]
        require([e["result"] for e in log[1:5]]==["pending"]+["inactive_or_busy"]*3 and
                all(e["slot"]==21 and not e["delta"] for e in log[:5]) and len(log)==9 and
                {e["tick"] for e in log[-4:]}=={16} and log[-4]["x"]==log[-1]["x"] and
                log[-4]["speed"]==log[-1]["speed"] and log[-4]["cash"]==log[-1]["cash"] and
                both["career"]["ticket"]==opening["ticket"],"denials or two exchanges between physics steps")

        free="--free "+switch+" --business 60 exchange 2"
        away=run(105,free)
        assigned=run(1050,free)
        tow=away["career"]["workers"][0]
        load=assigned["career"]["workers"][0]
        require(away["career"]["log"][-1]["result"]=="inactive_or_busy" and
                tow["pickup"]==103 and tow["pickup_mm"]>0 and not tow["ticket"] and not tow["rate"] and
                away["career"]["board"]<tow["ready"]<assigned["career"]["board"] and
                load["ticket"] and load["pickup"]==-1 and load["distance"] and
                load["employee_mm"]>tow["employee_mm"] and assigned["career"]["ticket"]==staff["ticket"],
                "empty employee failed to reach his own gate")

        lost=run(120,switch+" --business 65 drop",code=3)
        receipt,=lost["company"]["receipts"]
        require(receipt["result"]=="forfeited" and receipt["freight"]<0 and
                receipt["from"]=="0302" and receipt["balance"]==lost["company"]["cash"] and
                lost["career"]["workers"][0]["ticket"]==opening["ticket"] and
                not lost["career"]["loads"],"wrong cargo written off")

        report=dict(game=game,dispatch=dispatch,staff=[staff["driver"],staff["variant"],staff["ticket"],staff["due"]],
                    bills=[[e[k] for k in ("slot","ticket","due","rate","speed","gear","mm")] for e in (leave,take,back)],
                    crew=[first["distance"],first["odometer_mm"],first["tyres_ppb"],last["distance"],last["odometer_mm"]],
                    road=[take["tick"],back["tick"],c["road_tick"],whole["company"]["cash"]],
                    free=[tow["pickup"],tow["ready"],load["ticket"],load["distance"]],
                    receipt=[receipt["freight"],receipt["balance"]],
                    panels=fingerprint([panel,bill]),denied=len(log[1:5])+2,simultaneous=len(log[-4:]),
                    resumed=after["resumed"],bytes_equal=resumed.read_bytes()==baseline.read_bytes(),
                    journal=digest(resumed))
        if extra:
            report["field"]=extra(run,folder,partial,whole,lost)
        return report


def record(build,tables,local_copy=False,group="handover",count=ATOMIC,extra=None):
    cli=delivery_program(build,"Release")
    trip=cli.with_name("reht2_trip"+cli.suffix)
    test=probe_program(cli,group)
    target=ref.platform_of(trip)
    require(target==ref.platform_of(test),"mixed toolchain")
    names=[line.split("\t")[2] for line in (build/"quick-Release.tsv").read_text("utf8").splitlines()
           if line.startswith(group+"\t")]
    require(len(names)==len(set(names))==count,group+" list")
    subprocess.run([test,"--batch",*names],capture_output=True,check=True,timeout=15)
    return dict(target=target,binaries=dict(trip=digest(trip),test=digest(test)),
                cases=names,results={ed:scenes(trip,tables,ed,local_copy,extra) for ed in ("steam","gog")})


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==TARGETS and set(data["results"])=={"steam","gog"}
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"board_renewed","end_penalty","empty_wait","back_clock","back_accel","reject_gear",
             "tape_same_tick","take_untouched","join_damage","gear_rpm"}<=set(data["cases"]),"missing cases")
    binaries=set()
    for programs in data["programs"].values():
        require(set(programs)=={"trip","test"},"missing program")
        binaries.update(programs.values())
    require(len(binaries)==6 and all(re.fullmatch(r"[a-f0-9]{64}",v) for v in binaries),"mixed programs")
    sources=ref.load(ref.EVIDENCE/"swap-reht2.json")["results"]
    for ed,d in data["results"].items():
        old=sources[ed]["swap"]
        require(d["game"]==old["game"] and d["dispatch"]==old["rule"],"different original")
        require(d["staff"]==[19,74,27,145580] and d["bills"]==[
            [21,3379215,226480,5225041020,551,2,4206441],
            [19,27,145580,4279636331,13889,7,452750],
            [21,3379215,226480,5225041020,2338,2,4208170]],"moved or repriced waybill")
        require(d["crew"]==[629,4207070,859764340,22109,491452] and
                d["road"]==[16,159,350,10058169742] and d["free"]==[103,50446,4761613,12037] and
                d["receipt"]==[-6399573849,3658600049],"journey or settlement changed")
        # The archived run predates live race retention. Accept only the
        # corresponding pair of F4 and RHTK fingerprints from either run.
        legacy={"steam":"c172deb862c52d354073ac26db8887cfa3628d76415c9976dd16fea678a575ba",
                "gog":"d8cb87e25fc7b6fe5d08a3e9d48359fb8af1a25f24c6633ef708efbd97cdc574"}
        previous="780e3d732255332f22f2aba385811a9d9310d442707e5fb4d97e7a2eda2a0784"
        require(d["denied"]==6 and d["simultaneous"]==4 and d["resumed"]==90 and d["bytes_equal"] is True and
                (d["panels"],d["journal"]) in ((previous,legacy[ed]),(PANEL,JOURNAL[ed])),"replay diverged")
    require(data["results"]["steam"]["panels"]==data["results"]["gog"]["panels"],"mixed versions")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,"sim",platform) for case in CASES for ed in ("steam","gog") for platform in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/handover-reht2.md"
                        and r["original"]=="evidence/handover-original.md" for r in rows),"stale handover results")


def merge(rows,run=RUN,check=audit):
    require(len(rows)==3 and {row["target"] for row in rows}==TARGETS,"missing platform")
    first=rows[0]
    require(all(r["cases"]==first["cases"] and r["results"]==first["results"] for r in rows),
            "different outcomes for "+run)
    result=dict(run=run,programs={r["target"]:r["binaries"] for r in rows},cases=first["cases"],results=first["results"])
    check(result)
    result["signature"]=fingerprint(result)
    return result


def main(description,collect,combine):
    parser=argparse.ArgumentParser(description=description)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--build",type=Path)
    mode.add_argument("--merge",type=Path,nargs=3)
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--local-copy",action="store_true",help="stage data once on a fast local filesystem")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    if args.build and not args.tables:
        parser.error("--build needs --tables")
    report=combine([ref.load(p) for p in args.merge]) if args.merge else collect(args.build,args.tables,args.local_copy)
    if args.out.exists():
        prior=ref.load(args.out)
        require(prior.get("run")==report.get("run") and prior.get("target")==report.get("target") and
                prior.get("cases")==report["cases"] and "results" in prior,"output belongs to a different study")
    args.out.write_bytes((json.dumps(report,indent=1)+"\n").encode())
    print(report.get("target","merged"),len(report["cases"]),"checks passed")


if __name__=="__main__":
    main(__doc__,record,merge)
