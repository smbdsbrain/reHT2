"""CB-17, a native regression test with external data and no observed Steam conversation."""
import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from compare_radio import (ARCHIVE, EDITIONS, TARGETS, digest, fingerprint,
                           interleave, launch, ref, require, stable)
from compare_negotiation import schedule
from compare_rescue import report_control

REQUEST="toggle@39000 call@39000 help@39000 "
PAY=REQUEST+"confirm@39012 confirm@39012"
UNPAID={"back":"back@39012 confirm@39012","lost":"confirm@49000",
        "off":"toggle@39012 confirm@39012"}


def validate_receipt(r):
    offer=r["offer"]
    helper=offer["helper"]
    quote=offer["price_micro"]
    before=r["before"]
    after=r["after"]
    expected=(300000-before["fuel_ppm"])*r["capacity_ul"]/1e6
    require(r["distance_mm"]<=100000 and helper==129 and offer["request"]=="help",
            "wrong contact")
    # The panel rounds a fuel fraction to ppm, hence half a ppm of capacity.
    require(0<offer["fuel_ul"] and abs(offer["fuel_ul"]-expected)<=r["capacity_ul"]/2e6+1
            and abs(quote-500000000-2*offer["fuel_ul"])<=1,"bad estimate")
    call,*emergencies=r["calls"]
    require(call["helper"]==helper and call["tick"]==39012 and call["placed"]
            and call["price_micro"]==call["paid_micro"]==quote and
            0<call["before_ppm"]<before["fuel_ppm"] and call["after_ppm"]==after["fuel_ppm"]==300000,
            "changed price or missing repair")
    require(before["tyres_ppm"]<after["tyres_ppm"]==1000000 and
            before["brakes_ppm"]<after["brakes_ppm"]==1000000 and
            before["odometer_mm"]<after["odometer_mm"] and r["speed_at_stop"]==0,
            "no roadside stop")
    require(len(emergencies)==2 and all("helper" not in c and c["placed"] and
            not c["before_ppm"] and c["paid_micro"]==1153000009 for c in emergencies)
            and call["tick"]<emergencies[0]["tick"]<emergencies[1]["tick"]<r["tick"],
            "emergency service mismatch")
    require(r["after_micro"]==r["opening_micro"]-quote and
            r["service_micro"]==sum(c["paid_micro"] for c in r["calls"]) and
            r["balance_micro"]==r["opening_micro"]+r["receipt_micro"]-r["service_micro"],
            "incorrect service ledger")


def replay(args,trial):
    # The player answers on the radio. Only genuine 911 calls are passed as
    # scheduled emergency keys. A second 911 at the CB tick is an error.
    calls=[x for c in trial["road_calls"] if "helper" not in c for x in ("--rescue-at",str(c["tick"]))]
    proc=subprocess.run(args+["--player","--cb-live"]+calls,input=interleave(trial["commands"],PAY),
                        timeout=150,capture_output=True)
    require(not proc.returncode and not proc.stderr,"interactive replay failed")
    *frames,last=proc.stdout.splitlines()
    result=json.loads(last)
    expect=stable(trial)
    expect.pop("hud_track")
    require(expect==stable(result) and trial["cb"]==result["cb"] and not result["cb_pending"],
            "interactive and scheduled runs disagree")
    shown=[json.loads(line) for line in frames if b'"service_micro":' in line]
    require(len(shown)==1 and shown[0]["tick"]==39012 and
            shown[0]["cb"]["service_micro"]==trial["road_calls"][0]["paid_micro"] and
            shown[0]["hud"]["cash_micro"]==shown[0]["cb"]["cash_micro"],"missing live confirmation")
    return shown[0]["speed_m_s"]


def paid(args):
    with TemporaryDirectory() as temp:
        path=Path(temp)/"delivery.html"
        r=launch(args+["--pilot","--auto-rescue","--trajectory","--report",path]+schedule(PAY))
        template=report_control(path.read_text("utf8"),r)
    cb=r["cb"]
    require(r["delivered"] and not r["cb_pending"] and "cb_spent_micro" not in r and
            [e["result"] for e in cb[:5]]==["ok"]*4+["unavailable"] and
            sum("service_micro" in e for e in cb)==1 and cb[3]["service_micro"]==cb[2]["offer"]["price_micro"]
            and all("offer" not in e for e in cb[3:]) and
            [e for e in r["events"] if e[1]=="motorist"]==[[39012,"motorist"]],"duplicate confirmation")
    panels={p["tick"]:p for p in r["hud_track"]}
    before,after=panels[39000],panels[39012]
    require(before["cash_micro"]==r["opening_micro"] and after["cash_micro"]==cb[3]["cash_micro"]
            and r["balance_micro"]==r["hud"]["cash_micro"],"wrong dashboard balance")
    driver=next(s for s in cb[2]["stations"] if s[0]=="driver")
    require(cb[2]["selected"]==cb[2]["offer"]["helper"]==driver[1],"receiver changed")
    out=dict(offer=cb[2]["offer"],distance_mm=driver[2],before=before["service"],after=after["service"],
             after_micro=after["cash_micro"],speed_at_stop=replay(args,r),calls=r["road_calls"],
             tick=r["tick"],capacity_ul=r["capacity_ul"],opening_micro=r["opening_micro"],
             service_micro=r["service_spent_micro"],balance_micro=r["balance_micro"],
             receipt_micro=r["transaction_micro"],transcript=fingerprint(cb),
             template=template,commands=fingerprint(r["commands"]))
    validate_receipt(out)
    return out


def controls(args):
    base=args+["--pilot","--auto-rescue"]
    plain=launch(base)
    require(plain["delivered"] and "cb" not in plain and len(plain["road_calls"])==3,"wrong control")
    results={}
    for name,keys in UNPAID.items():
        trial=launch(base+schedule(REQUEST+keys))
        events=trial["cb"]
        require(stable(trial)==stable(plain) and "offer" in events[2] and
                all("offer" not in e and "service_micro" not in e for e in events[3:]) and
                events[4]["result"] in ("unavailable","empty"),"unconfirmed call changed game")
        if name=="lost":
            require(events[3]["result"]=="lost" and events[3]["tick"]<49000,"missed range loss")
        results[name]=[events[3]["tick"],events[3]["result"],events[4]["result"],fingerprint(events)]
    return dict(balance_micro=plain["balance_micro"],tick=plain["tick"],tests=results)


def run(program,goods,stage="lab13"):
    require(digest(goods)==ref.load(ref.EVIDENCE/"race-original.json")["goods"],"different table")
    rows={}
    for ed in EDITIONS:
        root=ARCHIVE/ed/stage/"game"
        ref.identify({k:digest(root/k) for k in ref.DATA},ref.load(ref.EVIDENCE/f"pilot-{ed}.json")["inputs"])
        args=[program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21",
              "--race","--hud","--fuel-ppm","350000"]
        rows[ed]=dict(paid=paid(args),unpaid=controls(args))
    return dict(platform=ref.platform_of(program),program=digest(program),goods=digest(goods),results=rows)


def validate(data):
    require(set(data["results"])==set(EDITIONS) and
            data["goods"]==ref.load(ref.EVIDENCE/"race-original.json")["goods"],"wrong inputs")
    for item in data["results"].values():
        validate_receipt(item["paid"])
        cases=item["unpaid"]["tests"]
        require(set(cases)==set(UNPAID) and cases["lost"][1:3]==["lost","empty"] and
                all(cases[k][:3]==[39012,"ok","unavailable"] for k in ("off","back")),"missing control")


def merge(files):
    reports=[ref.load(f) for f in files]
    require(len(reports)==3 and {r["platform"] for r in reports}==TARGETS,"missing platform")
    for r in reports:
        validate(r)
        require(r["results"]==reports[0]["results"],"different native results")
    return dict(programs={r["platform"]:r["program"] for r in reports},goods=reports[0]["goods"],
                results=reports[0]["results"])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--program",type=Path)
    mode.add_argument("--merge",nargs=3,type=Path)
    parser.add_argument("--goods",type=Path)
    parser.add_argument("--out",required=True,type=Path)
    args=parser.parse_args()
    if args.program and not args.goods:
        parser.error("--program requires --goods")
    result=merge(args.merge) if args.merge else run(args.program.resolve(),args.goods)
    validate(result)
    args.out.write_bytes((json.dumps(result,indent=1,allow_nan=False)+"\n").encode())
    for key,row in result["results"].items():
        print(key,row["paid"]["offer"],row["paid"]["balance_micro"],"controls",len(row["unpaid"]["tests"]))


if __name__=="__main__":
    main()
