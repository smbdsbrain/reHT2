"""Detect positive speed without progress in a full independent traffic replay."""
import argparse
import json
from pathlib import Path

from compare_race import ARCHIVE, EDITIONS, PRIMARY, SOURCE, TARGETS, HZ, digest, ref, require
from compare_traffic import CONTROL, drive, validate as validate_drive

DRIVE=ref.EVIDENCE/"traffic-reht2.json"
REPORT=ref.EVIDENCE/"traffic-stalls-reht2.json"


class Observer:
    def __init__(self):
        self.by_id={}
        self.tick=0
        self.contacts=0
        self.rows=[]
        self.pairs=0
        self.waiting={}
        self.holds=[]

    def __call__(self,tick,stream):
        # A stall may straddle two one-second windows, even near payment.
        # Inspect intermediate command boundaries without changing any input.
        current={}
        for car in stream["active"]:
            if car[4]<1000:
                continue
            ident=car[0]
            prev=self.waiting.get(ident)
            if prev is None or car[3]-prev[2][3]>=10:
                prev=(tick,stream["contact_ticks"],car,False)
            elif not prev[3] and tick-prev[0]>=HZ//2:
                self.holds.append([prev[0],tick,stream["contact_ticks"]-prev[1],prev[2],car])
                prev=(*prev[:3],True)
            current[ident]=prev
        self.waiting=current
        if tick%HZ:
            return
        require(tick-self.tick==HZ,"missing second")
        live={}
        count=stream["contact_ticks"]
        require(count>=self.contacts,"contact count decreased")
        for car in stream["active"]:
            ident=car[0]
            prev=self.by_id.get(ident)
            if prev:
                self.pairs+=1
                # One metre per second at both ends, but under a centimetre
                # of odometer change. Record contacts in the whole population
                # separately. They do not prove which actor was involved.
                if min(prev[4],car[4])>=1000 and 0<=car[3]-prev[3]<10:
                    self.rows.append([tick,count-self.contacts,prev,car])
            live[ident]=car
        self.by_id=live
        self.tick=tick
        self.contacts=count

    def report(self):
        return dict(pairs=self.pairs,rows=self.rows,holds=self.holds,until=self.tick,contacts=self.contacts)


def run(program,tables,stage):
    known=ref.load(DRIVE)
    validate_drive(known)
    platform=ref.platform_of(program)
    require(digest(program)==known["programs"][platform],"wrong comparison program")
    original=ref.load(SOURCE)
    census=ref.load(CONTROL)
    result={}
    for ed in EDITIONS:
        base=[program,"--data",ARCHIVE/ed/stage/"game","--goods",tables/"merchandise.txt",
              "--offer","AUTO_MECCANO","21","--vehicles",tables/"evehicles.txt"]
        groups=result[ed]={}
        for name,group in known["results"][ed].items():
            observer=Observer()
            frames=census["runs"][ed][name]["frames"]
            current=drive(base,ed,original["runs"][ed][name],frames,census["classes"],observer)
            require(current==group["drive"],"different drive")
            groups[name]=observer.report()
    return dict(program=digest(program),platform=platform,reference=digest(DRIVE),results=result)


def validate(report):
    known=ref.load(DRIVE)
    require(report["reference"]==digest(DRIVE) and set(report["results"])==set(EDITIONS),"wrong comparison")
    if "programs" in report:
        require(report["programs"]==known["programs"],"different programs")
    else:
        require(report["program"]==known["programs"][report["platform"]],"wrong platform")
    for ed,runs in report["results"].items():
        require(set(runs)==set(known["results"][ed]),"wrong sample set")
        for key,row in runs.items():
            baseline=known["results"][ed][key]["drive"]
            require(0<row["pairs"]<=12*row["until"]//HZ and
                    0<=baseline["race"]["tick"]-row["until"]<=HZ and
                    0<=row["contacts"]<=baseline["final"]["contact_ticks"],"wrong replay range")
            for start,end,count,prev,car in row["holds"]:
                require(0<start<end<=baseline["race"]["tick"] and end-start>=HZ//2 and
                        len(prev)==len(car)==15 and prev[:3]==car[:3] and 0<=count<=baseline["final"]["contact_ticks"] and
                        min(prev[4],car[4])>=1000 and 0<=car[3]-prev[3]<10,"bad command hold")
            seen=set()
            for tick,count,prev,car in row["rows"]:
                require(0<tick<=row["until"] and not tick%HZ and (tick,car[0]) not in seen and
                        len(prev)==len(car)==15 and prev[:3]==car[:3] and 0<=count<=row["contacts"] and
                        min(prev[4],car[4])>=1000 and 0<=car[3]-prev[3]<10,"bad stall")
                seen.add((tick,car[0]))


def merge(paths):
    reports=[ref.load(p) for p in paths]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"different motion")
    return dict(programs={r["platform"]:r["program"] for r in reports},
                reference=digest(DRIVE),results=reports[0]["results"])


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    mode=cli.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",type=Path,nargs=3)
    mode.add_argument("--audit",type=Path)
    cli.add_argument("--tables",type=Path)
    cli.add_argument("--out",type=Path)
    cli.add_argument("--stage",default="lab13")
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
        for key,group in runs.items():
            print(edition,key,len(group["rows"]),"/",group["pairs"],"holds",len(group["holds"]),"last",group["until"],group["contacts"])
            failed |= edition==PRIMARY and bool(group["rows"] or group["holds"])
    if args.strict and failed:
        raise SystemExit(2)
