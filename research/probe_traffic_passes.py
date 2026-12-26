"""Repeat passing, withdrawal and shallow merges using ordinary player controls."""
import argparse
import json
import math
from pathlib import Path
import subprocess

from compare_north import sample_commands
from compare_race import ARCHIVE, EDITIONS, PRIMARY, SOURCE, TARGETS, HZ, digest, invoke, ref, require
from compare_radio import fingerprint, stable
from compare_traffic import CONTROL, destinations, validate_cars

# Fixed after exploratory runs. These are regressions of native behaviour,
# not predictions of lane changes in the original executable.
# Keep the historical start even when a different merge decision changes
# the population before the passing zone. Preserve adverse exploratory runs.
SCENES={"pass":("solo",113),"previous":("solo",25),"abort":("solo",13),"return":("race",31),
        "split":("race",3),"ramp":("race",9),"join":("race",38),
        "contact11":("race",11),"contact60":("race",60),
        "reduced":("solo",25),**{f"solo{i}":("solo",i) for i in (27,48,59,75,111,115)}}
DENSITY={"reduced":10}
DETAILED={"pass","abort","return"}
REPORT=ref.EVIDENCE/"traffic-passes-reht2.json"


def watch(args,pilot,classes):
    replay=list(args)
    for call in pilot["road_calls"]:
        replay+=["--rescue-at",str(call["tick"])]
    data="\n".join(sample_commands(pilot["commands"],set()))+"\n"
    reply=subprocess.run(replay+["--player"],input=data.encode(),capture_output=True,timeout=120)
    require(not reply.returncode and not reply.stderr,"replay failed")
    *frames,last=reply.stdout.splitlines()
    require(stable(json.loads(last))==stable(pilot),"different replay")
    goals=destinations()
    rows=[]
    previous=None
    for frame in frames:
        snap=json.loads(frame)
        t=snap["tick"]
        s=snap["race"]["traffic"]
        validate_cars(s,classes,goals)
        if not s["passes"] and not previous:
            continue
        require(len(s["passes"])<=1,"multiple concurrent passes in control")
        status=s["passes"][0] if s["passes"] else [*previous[:2],0,0,0,previous[5]]
        me,lead=status[:2]
        cars={r[0]:r[-3:] for r in s["active"]}
        require(me in cars and lead in cars,"lost control subject")
        if not previous or status[2]!=previous[2] or status[5]!=previous[5] or t%HZ==0:
            rows.append([t,*status,s["contact_ticks"],*cars[me],*cars[lead]])
        previous=status if s["passes"] else None
    return rows


def signed_gap(a,b,first):
    # The leader's measured motion supplies an independent longitudinal axis.
    # No odometer or progress values are shared between the two paths.
    dx,dy=b[11]-a[11],b[12]-a[12]
    length=math.hypot(dx,dy)
    require(length>10,"leader not moving")
    r=a if first else b
    return round(((r[11]-r[8])*dx+(r[12]-r[9])*dy)/length)


def analyse(rows,success):
    require(len(rows)>=5,"missing manoeuvre")
    phases=[]
    last=None
    for row in rows:
        t,me,lead,phase,signal,offset,abort,contacts,*xyz=row
        require(len(row)==14 and all(type(x)==int for x in row) and t>0 and
                0<=phase<=5 and signal==(0,1,1,0,-1,-1)[phase] and abort in (0,1) and
                0<=offset<=4000 and (phase not in (0,1) or not offset) and
                (phase!=3 or offset==4000) and me>0 and lead>0 and me!=lead and
                row[1:3]==rows[0][1:3] and contacts==rows[0][7],"invalid pass trace")
        if not phases or phases[-1]!=phase:
            phases.append(phase)
        if last:
            delta=t-last[0]
            require(0<delta<=HZ and abs(offset-last[5])<=2001*delta/HZ+2 and abort>=last[6] and
                    (offset>=last[5] if phase in (1,2,3,4) else offset<=last[5]),
                    f"jump during pass at {last[:7]} to {row[:7]}")
            for i in (8,11):
                require(math.dist(row[i:i+3],last[i:i+3])<=50000*delta/HZ+200,"jump in space")
        last=row
    require(phases in ([[1,2,3,4,5,0]] if success else [[1,2,4,5,0],[1,2,3,4,5,0]]) and
            bool(last[6])!=success,"wrong phase sequence")
    start=signed_gap(rows[0],rows[1],True)
    end=signed_gap(rows[-2],last,False)
    require(start>10000 and (end< -15000 if success else end>10000),"wrong order after return")
    return dict(phases=phases,start_mm=start,end_mm=end,from_tick=rows[0][0],to_tick=last[0],
                peak_mm=max(r[5] for r in rows))


def verdict(name,row):
    done,cancel,active=row["completed"],row["cancelled"],row["active"]
    require(row["started"]==done+cancel+active and min(done,cancel,active)>=0 and
            row["paid"] and 0<=row["contacts"]<=row["contact_ticks"] and
            0<=row["integrity"]<=10**9 and row["collisions"]>=0 and row["tick"]>0 and
            len(row["controls"])==64,"invalid trip")
    require(row["density"]==DENSITY.get(name,12) and (row["impact"] is None)==(row["collisions"]==0),
            "different density or missing contact")
    if row["impact"]:
        t,kind=row["impact"]
        require(0<t<=row["tick"] and kind in ("fence","rival","traffic"),"invalid impact")
    if name in DETAILED:
        success=name=="pass"
        require([done,cancel,active]==[int(success),int(not success),0] and
                row["analysis"]==analyse(row["trace"],success) and
                row["analysis"]["to_tick"]<=row["tick"],"different manoeuvre")
    else:
        require("trace" not in row and "analysis" not in row,"unexpected replay")
    return row["collisions"]==0 and row["integrity"]==10**9 and row["contact_ticks"]<HZ


def run(program,tables,stage):
    source=ref.load(SOURCE)
    original=ref.load(CONTROL)
    goods=tables/"merchandise.txt"
    vehicles=tables/"evehicles.txt"
    require(digest(goods)==source["goods"] and digest(vehicles)==original["vehicles"],"different input")
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        base=[program,"--data",root,"--goods",goods,"--vehicles",vehicles,"--offer","AUTO_MECCANO","21",
              "--traffic","--fuel","--radars"]
        groups=results[ed]={}
        for name,(mode,seed) in SCENES.items():
            density=DENSITY.get(name,12)
            args=base+["--"+mode,"--seed",str(seed),"--density",str(density)]
            pilot=invoke(args+["--auto-rescue"],ed)
            race=pilot["race"]
            s=race["traffic"]
            validate_cars(s,original["classes"])
            impact=race["contacts"][0] if race["contacts"] else None
            row=groups[name]=dict(mode=mode,seed=seed,density=density,
                                  impact=[impact["tick"],impact["kind"]] if impact else None,paid=pilot["delivered"],tick=pilot["tick"],
                                  integrity=pilot["integrity_ppb"],collisions=race["collisions"],
                                  contacts=s["contacts"],contact_ticks=s["contact_ticks"],
                                  started=s["pass_started"],completed=s["pass_completed"],
                                  cancelled=s["pass_cancelled"],active=len(s["passes"]),
                                  controls=fingerprint(pilot["commands"]))
            if name in DETAILED:
                row["trace"]=watch(args,pilot,original["classes"])
                row["analysis"]=analyse(row["trace"],name=="pass")
            row["passed"]=verdict(name,row)
    return dict(platform=ref.platform_of(program),program=digest(program),reference=digest(CONTROL),results=results)


def validate(report):
    require(report["reference"]==digest(CONTROL) and set(report["results"])==set(EDITIONS),"wrong archive")
    for groups in report["results"].values():
        require(set(groups)==set(SCENES),"missing controls")
        for name,row in groups.items():
            require((row["mode"],row["seed"])==SCENES[name] and row["passed"]==verdict(name,row),"wrong trial")
    if "programs" in report:
        require(set(report["programs"])==TARGETS and
                report["programs"]==ref.load(ref.EVIDENCE/"traffic-reht2.json")["programs"],"different builds")


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"different pass trace")
    return dict(programs={r["platform"]:r["program"] for r in reports},
                reference=digest(CONTROL),results=reports[0]["results"])


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    mode=cli.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",type=Path,nargs=3)
    mode.add_argument("--audit",type=Path)
    cli.add_argument("--tables",type=Path)
    cli.add_argument("--stage",default="lab13")
    cli.add_argument("--out",type=Path)
    cli.add_argument("--strict",action="store_true")
    args=cli.parse_args()
    require(args.stage.isalnum() and bool(args.audit)!=bool(args.out),"wrong output mode or stage")
    if args.program:
        require(args.tables,"missing tables")
        value=run(args.program.resolve(),args.tables,args.stage)
    else:
        value=ref.load(args.audit) if args.audit else merge(args.merge)
    validate(value)
    if args.out:
        args.out.write_bytes((json.dumps(value,separators=(",",":"),allow_nan=False)+"\n").encode())
    failed=False
    for edition,runs in value["results"].items():
        for key,row in runs.items():
            print(edition,key,row["completed"],row["cancelled"],row["contact_ticks"],row["collisions"],row["passed"])
            failed |= edition==PRIMARY and not row["passed"]
    if args.strict and failed:
        raise SystemExit(2)
