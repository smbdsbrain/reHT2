"""Read the same populated company and career tape on three builds."""
import argparse
import json
import re
import shutil
import subprocess as sp
from pathlib import Path
from tempfile import TemporaryDirectory

from atomic_build import stage_trip_files, probe_program
from probe_depots import ARCHIVE, TARGETS, archived, digest, fingerprint, ref, require, supply
from probe_population import RUN
from probe_relay import RUN as RELAY
import probe_tail as tail

REPORT=ref.EVIDENCE/"population-transfer.json"


def report(summary):
    if summary.get("run")==tail.RUN:
        return REPORT.with_name("tail-transfer.json")
    return REPORT.with_name("relay-transfer.json") if summary.get("run")==RELAY else REPORT


def bundle(summary):
    return ARCHIVE.parent/report(summary).stem/summary["signature"]


def capture(summary,exe,tables,create):
    platform=ref.platform_of(exe)
    require(digest(exe)==summary["visual_programs"][platform]["trip"],"different executable")
    folder=bundle(summary)
    if create:
        require(platform=="win64","producer must be win64")
        folder.mkdir(parents=True,exist_ok=True)
    records={}
    for ed in ("steam","gog"):
        with TemporaryDirectory(prefix="reht2-fleet-") as tmp:
            work=Path(tmp)
            root=ARCHIVE/ed/"lab13/game"
            if exe.suffix!=".exe":
                dst=work/"data"
                dst.mkdir()
                stage_trip_files(root,dst)
                for name in ("vehicle.tech","merchandise.sch","WEATHER.INI","TRUCK.INI"):
                    shutil.copyfile(root/name,dst/name)
                root=dst
            stock=work/"stock.rhto"
            stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
            first=folder/f"{ed}.rhtc"
            journal=folder/f"{ed}.rhtk"
            expected=folder/f"{ed}-whole.rhtk"

            def run(ticks,*options,slot=21):
                args=[exe,"--tables",tables,"--data",root,"--supply",stock,"--career","0104","--seed",38,
                      "--vehicle",slot,"--quality",2,"--visual-report","--headless","--lite","--world","--mute",
                      "--free","--ticks",ticks,*options]
                p=sp.run(list(map(str,args)),capture_output=True,timeout=60)
                require(not p.returncode and not p.stderr,(ed,platform,options,p.stderr[:200]))
                d=json.loads(p.stdout)
                require(d["career"]["board"]==d["company"]["clock"]==d["roadside"]["clock"],"clocks")
                return d

            def state(d):
                # Compare world-space millimetres, amounts, colours, active
                # deadlines and ticket identities, not hardware counters.
                return fingerprint([d["population"],d["career"]["workers"],d["career"]["market"],
                                    d["company"],d["visual"]["slots"]])

            if summary["run"]==tail.RUN:
                def road(ticks,*options):
                    return tail.trip(exe,root,tables,stock,"0803",ticks,*options)

                if create:
                    start=("--population","--keys-at",1,"UP")
                    hit=road(158,*start,"--company-save",first,"--run-save",journal)
                    tail.check_run(hit,"0803",False)
                    road(tail.END,*start,"--run-save",expected)
                require(first.read_bytes()[:8]==b"RHTC\x11\0\0\0" and journal.read_bytes()[:4]==b"RHTK",
                        "expected saved contact")
                current=work/"continued.rhtk"
                a=road(1,"--company-load",first,"--keys-at",1,"UP")
                b=road(tail.END-158,"--run-load",journal,"--run-save",current)
                require(a["career"]["log"][0]["action"]=="resume" and not a["impacts"] and
                        a["rig_contacts"]["pairs"]==1 and a["rig_contacts"]["last"][:5]==[158,1,43,0,1] and
                        a["company"]["clock"]==159,"contact duplicated after restoring RHTC")
                after=tail.check_run(b,"0803",True)
                require(b["resumed"]==158 and after==summary["results"][ed]["tail"]["visits"]["0803"][0]
                        and current.read_bytes()==expected.read_bytes(),"cross-platform RHTK drift")
                records[ed]=[digest(first),digest(journal),digest(current),fingerprint(tail.state(a)),fingerprint(after)]
                continue

            if summary["run"]==RELAY:
                open_cab=("--stand",234)
                take="--business 1 hire --business 3 exchange 2".split()
                rest="--business 9 exchange 2 --business 15 exchange 2".split()
                if create:
                    base=work/"licensed.rhtc"
                    fixture=probe_program(exe,"relay")
                    require(digest(fixture)==summary["fleet_programs"][platform],"wrong preparation tool")
                    sp.run([fixture,"--prepare",root,tables/"merchandise.txt",tables/"evehicles.txt",base,"38"],
                           check=True,capture_output=True,timeout=60)
                    run(6,*open_cab,"--company-load",base,*take,"--company-save",first,"--run-save",journal)
                    run(22,*open_cab,"--company-load",base,*take,*rest,"--run-save",expected)
                require(first.read_bytes()[:8]==b"RHTC\x10\0\0\0" and journal.read_bytes()[:4]==b"RHTK",
                        "expected active combination")
                current=work/"continued.rhtk"
                a=run(16,"--company-load",first,slot=32)
                b=run(16,*open_cab,"--run-load",journal,*rest,"--run-save",current)
                require(current.read_bytes()==expected.read_bytes() and b["resumed"]==6 and b["ticks"]==22,
                        "cross-build journal divergence")
                for d in (a,b):
                    require(d["company"]["clock"]==2673 and d["career"]["ticket"]==89 and
                            d["career"]["due"]==158311 and d["roadside"]["rig"]["slot"]==41 and
                            d["roadside"]["rig"]["attached"] and d["job"]["cargo"]==10200,
                            "lost active bill")
                require(a["career"]["log"][0]["action"]=="resume","missing cargo at startup")
                records[ed]=[digest(first),digest(journal),digest(current),state(a),state(b)]
                continue

            if create:
                run(7,"--population","--variant",64,"--company-save",first,"--run-save",journal)
                full=run(13,"--population","--variant",64,"--run-save",expected)
            require(first.read_bytes()[:8]==b"RHTC\x0f\0\0\0" and journal.read_bytes()[:4]==b"RHTK",
                    "unexpected save formats")
            current=work/"continued.rhtk"
            a=run(6,"--company-load",first)
            b=run(6,"--run-load",journal,"--run-save",current)
            require(a["career"]["initial"]==b["resumed"]==7 and a["company"]["clock"]==b["ticks"]==13,
                    "transfer restarted world")
            require(current.read_bytes()==expected.read_bytes(),"different RHTK")
            require(state(a)==state(b) and (not create or state(full)==state(b)),"different active population")
            records[ed]=[digest(first),digest(journal),digest(current),state(a)]
    row=dict(program=digest(exe),source=summary["signature"],records=records)
    (folder/f"{platform}.json").write_bytes((json.dumps(row,indent=1)+"\n").encode())
    print(platform,"two RHTC and two RHTK continuations passed")


def boundaries(summary):
    return {RUN:[7,13],RELAY:[6,22],tail.RUN:[158,tail.END]}[summary["run"]]


def verify(data,summary):
    extended=summary.get("run") in (RELAY,tail.RUN)
    require(summary["run"] in (RUN,RELAY,tail.RUN) and data["run"]==summary["run"] and data["source"]==summary["signature"] and data["producer"]=="win64" and
            data["programs"]==summary["visual_programs"] and set(data["programs"])==TARGETS and
            data["ticks"]==boundaries(summary) and set(data["records"])=={"steam","gog"},"population transfer metadata")
    require(data["signature"]==fingerprint({k:v for k,v in data.items() if k!="signature"}),"transfer signature")
    for ed,row in data["records"].items():
        require(len(row)==(5 if extended else 4) and len(set(row))==len(row) and all(re.fullmatch(r"[a-f0-9]{64}",v) for v in row),
                "transfer inputs or outputs")
        if summary["run"]==tail.RUN:
            require(row[-1]==fingerprint(summary["results"][ed]["tail"]["visits"]["0803"][0]),
                    "wrong post-collision state")


def merge(summary):
    rows={t:ref.load(bundle(summary)/f"{t}.json") for t in TARGETS}
    inputs=rows["win64"]["records"]
    for target,r in rows.items():
        require(r["source"]==summary["signature"] and r["program"]==summary["visual_programs"][target]["trip"]
                and r["records"]==inputs,("population mismatch",target))
    data=dict(run=summary["run"],source=summary["signature"],producer="win64",programs=summary["visual_programs"],
              ticks=boundaries(summary),records=inputs)
    data["signature"]=fingerprint(data)
    verify(data,summary)
    report(summary).write_bytes((json.dumps(data,indent=1)+"\n").encode())


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group()
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",action="store_true")
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--create",action="store_true")
    study=parser.add_mutually_exclusive_group()
    study.add_argument("--relay",action="store_true",help="test active bills and cab changes")
    study.add_argument("--tail",action="store_true",help="test an articulated collision on the impact tick")
    args=parser.parse_args()
    name="tail" if args.tail else "relay" if args.relay else "population"
    summary=ref.load(ref.EVIDENCE/f"{name}-reht2.json")
    if args.program:
        if not args.tables:
            parser.error("--tables is required with --program")
        capture(summary,args.program,args.tables,args.create)
    elif args.merge:
        merge(summary)
    else:
        verify(ref.load(report(summary)),summary)
        print("12 continuations from common files passed")


if __name__=="__main__":
    main()
