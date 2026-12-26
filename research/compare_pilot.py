"""Run headless player and timed pedal regressions against reduced original observations."""
import argparse
import json
from pathlib import Path
import tempfile
import subprocess

import ref_compare as ref
from check_delivery import EDITIONS
from compare_freight import money, approach
from ref_inputs import digest, require
from tolerances import stopping_errors

TARGETS = {"win32", "win64", "linux64"}


def replay(program, root, key, kg, edges, directory, profile='keys-v2'):
    path = directory/"stop.drive"
    lines = ["REHT2-DRIVE 1", f"profile {profile} 1 120", f"vehicle tech2416-way1 {key} 21",
             f"speed_mm_s 0 payload_kg {kg}"]
    for a,b,name in zip([0]+edges,edges,("Up","Release","Down","Release")):
        require(a<b or (a==b and name=="Release"), "unordered keys")
        if b>a:
            lines.append(f"{b-a} {name}")
    path.write_text("\n".join(lines)+"\n", encoding="ascii")
    cmd = [program, "--drive", path, "--data", root, "--trace"]
    raw = ref.run_command(cmd)
    require(raw==ref.run_command(cmd+["--frames","irregular"]), "frame dependence")
    rows = ref.read_rows(raw, edges[-1])
    require(rows[-1]["speed_m_s"]==0 and rows[edges[1]-1]["speed_m_s"]>0
            and min(x["speed_m_s"] for x in rows)>=0, "missing stop or reversed")
    return [round(rows[i-1]["position_m"],6) for i in (edges[1],edges[-1])]


def statistics(data, predicted):
    require(len(predicted)==len(data), "missing trial")
    summary = {}
    for group in ("fit","check","blind"):
        if group=="blind" and not any(r["group"]==group for r in data):
            continue
        errors = []
        for r,(down,rest) in zip(data,predicted):
            if r["group"]==group:
                coast = down-r["down_m"]
                stop = rest-r["rest_m"]
                errors.append((abs(coast),abs(stop-coast),abs(stop)))
        require(len(errors)>=12,"incomplete series")
        fields = ["down_mae","brake_mae","rest_mae"]
        summary[group] = dict(zip(fields,[round(sum(v)/len(v),6) for v in zip(*errors)]),
                              count=len(errors), max_brake=round(max(e[1] for e in errors),6),
                              max_rest=round(max(e[2] for e in errors),6))
    return summary


def rolling(program, root, key, kg, data, directory, profile='keys-v2'):
    path = directory/"coast.drive"
    predicted = []
    for r in data:
        ticks, speed = r["ticks"], r["speed_mm_s"]
        lines = ["REHT2-DRIVE 1",f"profile {profile} 1 120",f"vehicle tech2416-way1 {key} 21",
                 f"speed_mm_s {speed} payload_kg {kg}",f"{ticks} Down","60 Release"]
        path.write_text("\n".join(lines)+"\n", encoding="ascii")
        cmd = [program, "--drive", path, "--data", root, "--trace"]
        raw = ref.run_command(cmd)
        require(raw==ref.run_command(cmd+["--frames","irregular"]), "coast frame dependence")
        rows = ref.read_rows(raw, ticks+60, initial_speed=speed/1000)
        require(rows[-1]["speed_m_s"]==0 and rows[-1]["position_m"]>0, "missing coast stop")
        predicted.append(round(rows[-1]["position_m"],6))
    errors = [abs(r["brake_m"]-p) for r,p in zip(data,predicted)]
    return dict(predicted=predicted, count=len(errors), brake_mae=round(sum(errors)/len(errors),6),
                max_brake=round(max(errors),6))


def replay_catalog(root, directory):
    # A rolling trial needs TECH and the WAY index only. Reopening hundreds
    # of unrelated files across a mounted filesystem dominates short runs.
    catalog = directory/"data"
    (catalog/"ENV").mkdir(parents=True)
    tech = (root/"vehicle.tech").read_bytes()
    (catalog/"vehicle.tech").write_bytes(tech)
    for way in (root/"ENV").iterdir():
        if way.suffix.lower()==".way":
            (catalog/"ENV"/way.name).write_bytes(way.read_bytes())
    return catalog, ref.tech_key(tech)


def stopping(program, root, data, profile='keys-v2'):
    trials = data["trials"]
    predicted, cache = [], {}
    with tempfile.TemporaryDirectory() as work:
        catalog,key = replay_catalog(root,Path(work))
        for r in trials:
            edges = r["edges"]
            if tuple(edges) not in cache:
                cache[tuple(edges)] = replay(program,catalog,key,data["kg"],edges,Path(work),profile)
            predicted.append(cache[tuple(edges)])
        result = dict(predicted=predicted, **statistics(trials,predicted))
        for group in ("coast","rolling"):
            if group in data:
                result[group] = rolling(program,catalog,key,data["kg"],data[group],Path(work),profile)
    return result


def feedback(program,root):
    """Short non-batch CLI check, including the feedback consumed by a driver."""
    cmd=[program,"--data",root,"--from","0302","--to","0900","--waybill",
         "AUTO_MECCANO","21","285440625","1000000000","40000000000","1","--player"]
    commands=["Num+","120 Ctrl+Up Right","60 Up Centre","95 Up Left","Num-"]
    run=subprocess.run(cmd,input="\n".join(commands)+"\n",text=True,capture_output=True,timeout=15)
    require(run.returncode==3 and not run.stderr,"missing player feedback")
    *frames,final=map(json.loads,run.stdout.splitlines())
    require([r["tick"] for r in frames]==[0,1,121,181,276] and final["tick"]==277
            and final["events"][-1][1]=="forfeited" and final["on_board_kg"]==0
            and [r["on_board_kg"] for r in frames]==[0]+[1713]*4,"wrong feedback ticks or load")
    a,b,c=frames[-3:]
    require(a["wheel"]<b["wheel"]<0<c["wheel"] and
            a["yaw_rate"]<b["yaw_rate"]<0<c["yaw_rate"] and
            b["yaw"]<a["yaw"]<0 and b["yaw"]<c["yaw"] and a["offset_m"]<0,"steering feedback")
    return dict(commands=commands,frames=frames)


def compare(program, replay_exe, root, path, ed):
    record = ref.load(path)
    require(record["source"]=="king.exe/wine-sim-pilot" and record["edition"]==ed
            and record["route"]["poses"]>0, "wrong source")
    ref.identify({k:digest(root/k) for k in ref.DATA},record["inputs"])
    result = money(program,root,record,pilot=True)
    result["feedback"]=feedback(program,root)
    require(result["way"]["kg"]==record["braking"]["kg"],"test mass")
    old = ref.EVIDENCE/f"freight-{ed}.json"
    freight = ref.load(old)
    ref.identify(record["inputs"],freight["inputs"])
    prior = money(program,root,freight,pilot=True)
    result["previous"] = dict(reference=digest(old), paid=prior["way"]["paid_cents"],
                              balance=prior["way"]["balance_cents"], delta=prior["way"]["delta_cents"])
    tech = ref.tech_key((root/"vehicle.tech").read_bytes())
    result["gates"] = [approach(replay_exe, root, tech, source["gate"], result["way"]["kg"],"keys-v2")
                       for source in (freight, freight["replay"], record)]
    result["braking"] = stopping(replay_exe,root,record["braking"])
    result["tolerances"] = stopping_errors(record["braking"],result["braking"])
    ref.identify({k:digest(root/k) for k in ref.DATA},record["inputs"])
    result["reference"] = digest(path)
    return result


def merge(paths, evidence):
    builds = {}
    common = None
    for p in paths:
        report = ref.load(p)
        target = report["platform"]
        require(target not in builds and set(report["results"])==set(EDITIONS),"duplicate or incomplete")
        for ed,r in report["results"].items():
            require(r["reference"]==digest(evidence/f"pilot-{ed}.json") and
                    r["previous"]["reference"]==digest(ref.EVIDENCE/f"freight-{ed}.json"), "stale run")
        if common is None:
            common = report["results"]
        require(report["results"]==common, f"divergence on {target}")
        builds[target] = {k:report[k] for k in ("program","replay")}
    require(set(builds)==TARGETS,"missing platform")
    return dict(source="waybill-v1/keys-v2/steering-v1", binaries=builds, results=common)


def prior_report(program,stage,evidence):
    report = dict(source="keys-v1/before-load-calibration",replay=digest(program),
                  platform=ref.platform_of(program),results={})
    for ed in EDITIONS:
        root = ref.ROOT/".local/ref0"/ed/stage/"game"
        path = evidence/f"pilot-{ed}.json"
        data = ref.load(path)
        require(data["edition"]==ed,"wrong edition")
        ref.identify({k:digest(root/k) for k in ref.DATA},data["inputs"])
        report["results"][ed] = dict(reference=digest(path),
                                      braking=stopping(program,root,data["braking"],"keys-v1"))
    return report


def regression(evidence, report):
    # Only a replay of the exact archived observations can use this baseline.
    path = evidence/"pilot-prior.json"
    if not path.exists():
        return
    baseline = ref.load(path)
    for ed,r in report["results"].items():
        old = baseline["results"][ed]
        require(old["reference"]==r["reference"],"baseline belongs to different trials")
        for group in ("check","blind","coast","rolling"):
            if group not in old["braking"]:
                continue
            for field in ("brake_mae","rest_mae"):
                if field in old["braking"][group]:
                    require(r["braking"][group][field]<old["braking"][group][field],
                            f"{ed} {group} {field} no better than before calibration")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--program", type=Path, help="reht2_delivery, with adjacent reht2_replay")
    source.add_argument("--prior-replay", type=Path, help="measure an archived uncalibrated reht2_replay")
    source.add_argument("--merge", type=Path, nargs=3)
    parser.add_argument("--stage", default="xl")
    parser.add_argument("--evidence",type=Path,default=ref.EVIDENCE)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--strict",action="store_true",help="also fail on any remaining stopping error")
    args = parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.prior_replay:
        report = prior_report(args.prior_replay.resolve(),args.stage,args.evidence)
    elif args.merge:
        report = merge(args.merge,args.evidence)
    else:
        program = args.program.resolve()
        replay_exe = program.with_name("reht2_replay"+program.suffix)
        platform = ref.platform_of(program)
        require(platform==ref.platform_of(replay_exe),"mixed binaries")
        report = dict(platform=platform,program=digest(program),replay=digest(replay_exe),results={})
        for ed in EDITIONS:
            root = ref.ROOT/".local/ref0"/ed/args.stage/"game"
            p = args.evidence/f"pilot-{ed}.json"
            result = compare(program,replay_exe,root,p,ed)
            report["results"][ed] = result
            print(platform, ed, result["way"]["paid_cents"], "cents",result["braking"]["check"])
    args.out.write_bytes((json.dumps(report,indent=1)+"\n").encode())
    if not args.prior_replay:
        regression(args.evidence,report)
        if any(not score["accepted"] for r in report["results"].values()
               for score in r["tolerances"].values()):
            print("Stopping tolerance exceeded. Inspect the saved report.")
            return 2
    if args.strict and any(m["max_brake"] or m.get("max_rest",0) for r in report["results"].values()
                           for k,m in r["braking"].items() if k != "predicted"):
        return 2
    return 0


if __name__=="__main__":
    raise SystemExit(main())
