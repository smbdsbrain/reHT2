"""Two continuous deliveries and the hand-off between discovery, map and trip."""
import json
import re
import subprocess as sp
from functools import lru_cache
from pathlib import Path
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from probe_depots import TARGETS, archived, digest, fingerprint, ref, require, supply
from probe_tail import tools, trip

RUN="crossing-20261226"
ATOMIC=161
SCENES={
    "steam":"22fd3b2bd0cb59d6b265e2c2e5ba672b89abffdcb464542bb8f933f6441f7e63",
    "gog":"12c99920a40374d752a1afc0666ed12f9776f3f5c2aac661f07a379c9d3350aa",
}
NAMES="3a1c35eb20efac313d0a913d90b0325ee64afc741dcd26ff5548a9c605ca9b07"
CASES=("FLOW-03","FLOW-04")
MODES={"sim":CASES}


def fleet_program(program):
    return probe_program(program,"crossing")


@lru_cache(maxsize=3)
def deliveries(program):
    # The controlled scenes use portable in-memory data. Run only once
    # per executable even when there are several source catalogues.
    p=sp.run([fleet_program(program),"--show"],timeout=30,capture_output=True)
    require(not p.returncode and not p.stderr,"continuous driving")
    rows=[json.loads(line) for line in p.stdout.splitlines()]
    check(rows,True)
    return rows


def check(rows,timed=False):
    expected=("a4014ad4b63f5cc3b554e615823fb633db79882ebb670fa4d55ec3b990490f54" if timed else
              "91114ef320a3c68b19b04b2dbc15bec3b4e75ab3cb0a5f7f43680529f21c6ab7")
    require(fingerprint(rows)==expected,
            "changed physical run, notice or settlement")
    via,public,fast,wait,edge,late,cancel=rows
    for row in rows:
        book=row["diary"]
        require(book["regions"]==4 and book["night_rain_ticks"]==row["tick"] and not book["missed"],
                "incomplete driving interval")
        require(row["cash"]==40000000000+row["score"]-row["police"],"unaccounted expense")
    require(via["diary"]["opened"]==1 and not public["diary"]["opened"] and via["m"]<public["m"] and
            via["tick"]<public["tick"] and via["integrity"]<public["integrity"] and
            via["score"]<public["score"] and via["limit"]==public["limit"],"shortcut comparison")
    for run in (fast,wait,edge,late,cancel):
        sequence=[name for _,name,_ in run["diary"]["events"]]
        order=[sequence.index(k) for k in ("cb_call","cb_refused","pending","pursuit","released","fine")]
        require(order==sorted(order) and sequence.count("fine")==1 and run["police"]==830000000,
                "dispatch order")
    require(fast["rank"]==1 and wait["rank"]==2 and fast["score"]>wait["score"]==edge["score"] and
            edge["tick"]==edge["limit"]==late["tick"]-1 and edge["goal"] and not late["goal"] and
            cancel["score"]==late["score"]<0 and 351.5<cancel["x"]<late["x"]<352.5,"finish boundary")


def scenes(program,tables,root,ed,source=None,accept=False):
    exe=tools(program)["trip"]
    with TemporaryDirectory(prefix="reht2-crossing-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
        first=folder/"prior.rhtm"
        after=folder/"last.rhtm"
        sample=b"2\npose 1 302 750 3\npose 1 346 750 5\n"
        raw=sp.run([program,"--cut-scan","--data",root,"--save",first],
                   input=sample,timeout=20,capture_output=True)
        require(not raw.returncode and not raw.stderr and
                json.loads(raw.stdout)["samples"]==[[299,-1,[],0],[299,0,[299],1]],"branch 299")
        def drive(ticks,*opts):
            return trip(exe,root,tables,stock,"0803",ticks,"--clock-second",0,"--fair",0,
                        "--climate",1,"--map",1,*opts)
        start=("--population","--keys-at",1,"UP")
        restored=("--map-load",first)
        data=dict(map=digest(first),stock=digest(stock))
        whole=folder/"whole.rhtk"
        extra=("--run-save",whole) if accept else ()
        loaded=drive(160,*start,*restored,"--map-save",after,*extra)
        diary=loaded["diary"]
        require(first.read_bytes()==after.read_bytes() and diary["opened"]==1 and
                diary["contacts"]==loaded["impacts"]==1 and diary["night_rain_ticks"]==160 and
                diary["events"][-1]==[158,"fleet_contact",0] and not diary["missed"],
                "journey, storm or duplicate impact")
        if accept:
            before=drive(160,*start)
            cut=folder/"cut.rhtk"
            split=folder/"split.rhtk"
            first_half=drive(157,*start,*restored,"--run-save",cut)
            end=drive(3,*restored,"--run-load",cut,"--run-save",split)
            require(not first_half["diary"]["contacts"] and end["resumed"]==157 and
                    whole.read_bytes()==split.read_bytes() and end["diary"]==diary,"lost event on replay")
            a,b=before["world"],loaded["world"]
            require(a["roads"]+1==b["roads"] and a["marks"]==b["marks"] and
                    dict(before["diary"],opened=1)==diary and before["job"]==loaded["job"] and
                    before["rig_contacts"]==loaded["rig_contacts"],"map affected physical controls")
            data.update(physics="onboard",lines=[a["roads"],b["roads"],b["marks"]],diary=diary,runs=deliveries(program))
        return data


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong continuous journey cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"trip executables")
    previous=ref.load(ref.EVIDENCE/"tail-reht2.json")
    require(data["crossing"]==previous["tail"],"different goods")
    for ed,result in data["results"].items():
        require(set(result)=={"crossing"},"unexpected series")
        batch=result["crossing"]
        timed=batch.get("physics")=="onboard"
        require(set(batch)==({"lines","map","stock","diary","runs"} | ({"physics"} if timed else set())) and
                batch["stock"]==previous["results"][ed]["tail"]["stock"] and
                batch["lines"]==[1851,1852,159] and
                fingerprint([batch["map"],batch["diary"]])==SCENES[ed],"altered map or daytime")
        check(batch["runs"],timed)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,"sim",platform) for case in CASES for ed in ("steam","gog") for platform in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/crossing-reht2.md"
                        and r["original"]=="evidence/crossing-original.md" for r in rows),"stale journey scenarios")
