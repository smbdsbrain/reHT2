"""Replay only observed speed through two native selectors. Keep gear and RPM blind."""
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess

from compare_radio import fingerprint
from compare_rescue import (ARCHIVE, EDITIONS, OBSERVED as CONTROLS, PRIMARY, SERIES,
                            TARGETS, digest, ref, require)

OBSERVED=ref.EVIDENCE/"transmission-original.json"
LIMITS=dict(min_kmh=18,tolerance_rpm100=2,min_percent=90)


def read_samples(lines):
    pairs=[]
    for row in map(json.loads,lines):
        if row[1]!="hud":
            continue
        kmh,rpm=row[2]["kmh"],row[2]["rpm100"]
        require(type(kmh) is int and 0<=kmh<360 and type(rpm) is int and 0<=rpm<200,"bad panel")
        pairs.append([kmh,rpm])
    require(pairs,"no dashboard")
    return pairs


def extract():
    controls=ref.load(CONTROLS)["runs"]
    results={}
    for ed in EDITIONS:
        results[ed]={}
        for name in SERIES:
            log=ARCHIVE/"lab"/f"{ed}-{name}"/"control"
            require(digest(log)==controls[ed][name]["control"],"wrong log")
            results[ed][name]=read_samples(log.read_bytes().splitlines())
    return dict(reference=digest(CONTROLS),columns=["kmh","rpm100"],runs=results)


def speeds(samples):
    # The speedometer truncates. Take the centre of each 1 km/h interval.
    return "".join(f"{round((kmh+.5)*1000/3.6)}\n" for kmh,_ in samples).encode()


def scan(program,root,samples):
    args=[program,"--rpm-scan","21","--data",root]
    p=subprocess.run(args,input=speeds(samples),capture_output=True,timeout=30,check=True)
    require(not p.stderr,"unexpected scan diagnostic")
    rows=[list(map(int,line.split())) for line in p.stdout.splitlines()]
    require(len(rows)==len(samples) and all(len(r)==4 and 1<=r[0]<=14 and 1<=r[2]<=14
            and 0<=r[1]<200 and 0<=r[3]<200 for r in rows),"invalid scan")
    return rows


def summary(samples,rows):
    require(len(rows)==len(samples),"missing prediction")
    moving=[(r,y) for (speed,y),r in zip(samples,rows) if speed>=LIMITS["min_kmh"] and y>0]
    require(moving,"no moving observations")
    def score(index):
        errors=Counter(abs(r[index]-y) for r,y in moving)
        hits=sum(n for d,n in errors.items() if d<=LIMITS["tolerance_rpm100"])
        misses=[(i,r[index]-y) for i,((speed,y),r) in enumerate(zip(samples,rows))
                if speed>=LIMITS["min_kmh"] and y>0 and abs(r[index]-y)>LIMITS["tolerance_rpm100"]]
        def describe(pair):
            sample,error=pair
            return dict(index=sample,delta_rpm=error*100)
        return dict(matches=hits,absolute_rpm=sum(n*d*100 for d,n in errors.items()),
                    first=describe(misses[0]) if misses else None,
                    worst=describe(max(misses,key=lambda pair:abs(pair[1]))) if misses else None,
                    histogram={str(d):errors[d] for d in sorted(errors)})
    automatic=score(1)
    return dict(samples=len(rows),moving=len(moving),prediction=fingerprint(rows),
                automatic=automatic,flat=score(3),
                ref30=automatic["matches"]*100>=LIMITS["min_percent"]*len(moving))


def run(program,stage):
    source=ref.load(OBSERVED)
    results={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        data={path:digest(root/path) for path in ref.DATA}
        results[ed]={}
        for name,location in SERIES.items():
            ref.identify(data,ref.load(location/f"pilot-{ed}.json")["inputs"])
            pairs=source["runs"][ed][name]
            results[ed][name]=summary(pairs,scan(program,root,pairs))
        for bad in (b"-1\n",b"1.0\n",b"100001\n",b"1"*65):
            proc=subprocess.run([program,"--rpm-scan","21","--data",root],
                                input=bad,capture_output=True,timeout=30)
            require(proc.returncode and not proc.stdout,"accepted invalid speed")
    return dict(platform=ref.platform_of(program),program=digest(program),
                inputs=dict(reference=digest(OBSERVED),limits=LIMITS),results=results)


def validate(result):
    known=ref.load(OBSERVED)
    require(known["reference"]==digest(CONTROLS) and known["columns"]==["kmh","rpm100"]
            and result["inputs"]==dict(reference=digest(OBSERVED),limits=LIMITS),"different inputs")
    require(set(result["results"])==set(EDITIONS),"missing installation")
    for ed,groups in result["results"].items():
        require(set(groups)==set(SERIES),"missing series")
        for name,r in groups.items():
            pairs=known["runs"][ed][name]
            moving=sum(k>=LIMITS["min_kmh"] and y>0 for k,y in pairs)
            require(len(pairs)==r["samples"] and moving==r["moving"]>0,"invalid sample size")
            for key in ("automatic","flat"):
                a=r[key]
                hist={int(k):v for k,v in a["histogram"].items()}
                require(all(d>=0 and type(n) is int and n>0 for d,n in hist.items())
                        and sum(hist.values())==moving and sum(d*n*100 for d,n in hist.items())==a["absolute_rpm"]
                        and sum(n for d,n in hist.items() if d<=LIMITS["tolerance_rpm100"])==a["matches"],
                        "invalid error distribution")
                if a["matches"]==moving:
                    require(a["first"] is None and a["worst"] is None,"spurious outlier")
                else:
                    for case in (a["first"],a["worst"]):
                        require(case and 0<=case["index"]<len(pairs) and
                                case["delta_rpm"]%100==0 and
                                abs(case["delta_rpm"])//100 in hist and
                                abs(case["delta_rpm"])>100*LIMITS["tolerance_rpm100"],"bad outlier")
                        kmh,rpm=pairs[case["index"]]
                        require(kmh>=LIMITS["min_kmh"] and rpm>0 and 0<=rpm+case["delta_rpm"]//100<200,
                                "outlier outside measurement range")
                    require(a["first"]["index"]<=a["worst"]["index"] and
                            abs(a["worst"]["delta_rpm"])==100*max(hist),"bad peak error")
            require(r["ref30"]==(r["automatic"]["matches"]*100>=LIMITS["min_percent"]*moving),
                    "wrong transmission verdict")


def merge(files):
    reports=[ref.load(f) for f in files]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"different transmission output")
    return dict(programs={r["platform"]:r["program"] for r in reports},
                inputs=reports[0]["inputs"],results=reports[0]["results"])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    modes=parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--program",type=Path)
    modes.add_argument("--extract",action="store_true")
    modes.add_argument("--merge",type=Path,nargs=3)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--stage",default="lab13")
    parser.add_argument("--strict",action="store_true",help="require REF-30 on both Steam series")
    args=parser.parse_args()
    require(args.stage.isalnum(),"bad stage")
    if args.extract:
        result=extract()
        text=json.dumps(result,separators=(",",":"))
    else:
        result=run(args.program.resolve(),args.stage) if args.program else merge(args.merge)
        validate(result)
        text=json.dumps(result,indent=1)
    args.out.write_bytes((text+"\n").encode())
    failed=False
    for ed,groups in result.get("results",{}).items():
        for name,item in groups.items():
            print(ed,name,item["automatic"]["matches"],"/",item["moving"],item["ref30"])
            failed |= ed==PRIMARY and not item["ref30"]
    if failed and args.strict:
        raise SystemExit(2)


if __name__=="__main__":
    main()
