"""Headless brake and trailer controls using the installed data."""
import json
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

from atomic_build import delivery_program,probe_program,stage_trip_files
from probe_depots import TARGETS,ARCHIVE,digest,fingerprint,ref,require,archived,supply
import probe_handover as study
import probe_hitch as hitch
from report_template import race_template

RUN="lamps-20261226"
ATOMIC=52
JOURNALS={
    "steam": {
        "depot": "ea9544582707e103c47c6b066da10b562eaa5d33c6ea1b8ca00d3574edc907bf",
        "storm": "39b1d518b02ffbd0360adb934502eb09fb48a802fb75f3b05d1e8d913feff3cb",
        "platform": "bc99181ce5c5d4a4c11546dec8729d97710d3091350a5e3f53ad4fcacfb7e2ac"
    },
    "gog": {
        "depot": "24ff441e8834696c58d782a10a28cddeaa0c97ede1ca4b13ded9a49f3dab8106",
        "storm": "a6bbf6d1939d69fab6f3c65e69ddb2bb70de6b423c85fa59e225b1caad7864ac",
        "platform": "c0d277e2ff4e976d4943c3bd2351f197bc479718bf6bf833b0b9a90036cb8a26"
    }
}
CASES=("HUD-05",)
SCENES=("depot","storm","platform")
COMMANDS=["Num+","B","120 Up Centre","T","1200 Up Centre","1 Up Centre","T","B","180 Up Left","Num-"]
STATES=[[0,0,1],[1,0,1],[2,1,1],[122,1,1],[123,1,2],[1323,1,2],
        [1324,1,0],[1325,1,1],[1326,0,1],[1506,0,1]]
CHANGES=[[0,0,1],[2,1,1],[123,1,2],[1324,1,0],[1325,1,1],[1326,0,1]]


def verdict(case):
    return "internal"


def lamps(hud):
    require(type(hud["parking_brake"]) is bool,"missing parking light")
    return [hud["tick"],int(hud["parking_brake"]),hud["hitch"]]


def drive(program,root,goods,stock,key):
    cab,rear,weight,payload,solo,debit=hitch.DRIVES[key]
    base=[program,"--data",root,"--goods",goods,"--depot",stock,str(cab),"--from","0401",
          "--seed","1","--face-gate","0402","--player","--hud","--solo","--trailer",str(rear)]
    def run(commands,*args,code=3):
        p=subprocess.run([*base,*args],input=("\n".join(commands)+"\n").encode(),capture_output=True,timeout=40)
        require(p.returncode==code and not p.stderr,(key,p.returncode,p.stderr[:200]))
        return [json.loads(line) for line in p.stdout.splitlines()]
    rows=run(COMMANDS)
    require([lamps(r["hud"]) for r in rows[:-1]]==STATES and
            all(r["tick"]==r["hud"]["tick"] for r in rows),"lamps, timer or command order")
    ticket=rows[1]["manifest"]["lines"]
    require(len(ticket)==1 and ticket[0]["ticket"]==33 and ticket[0]["deadline"]==63417,"wrong shipment")
    for r in rows[1:-1]:
        linked=r["hud"]["hitch"]==1
        stored=r["hud"].get("trailer_load")
        require((linked and stored is None) or (not linked and stored and stored["kg"]==payload and
                stored["left_ticks"]==63417-r["tick"] and not r["hud"]["order"] and r["hud"]["time"]!="00:00"),
                "cargo left behind without its clock")
        require(r["trailer"]["attached"]==linked and r["trailer"]["supports_down"]!=linked and
                r["on_board_kg"]==(payload if linked else 0) and r["trailer"]["cargo_kg"]==payload and
                r["manifest"]["lines"]==ticket and r["manifest"]["mass_kg"]==(weight+payload if linked else solo),
                "cargo, supports or mass changed")
    require(all(r["speed_m_s"]==0 and r["xyz"]==rows[2]["xyz"] for r in rows[2:9])
            and rows[9]["speed_m_s"]>2 and rows[-1]["transaction_micro"]==debit and
            rows[-1]["events"][-1]==[1507,"forfeited"],"motion or debit")
    path=stock.with_name(key+".rhtt")
    run(COMMANDS[:4],"--save",path,"--at","123",code=0)
    resumed=run(COMMANDS[4:],"--resume",path)
    def clean(group):
        return [{k:v for k,v in row.items() if k not in ("run_us","setup_us","peak_rss_bytes")} for row in group]
    require(path.read_bytes()[:8]==b"RHTT\x02\0\0\0" and clean(rows[4:])==clean(resumed),"restart changed trip")
    report=stock.with_name(key+".html")
    trace,=run(COMMANDS,"--trajectory","--report",report)
    text=report.read_text("utf8")
    first,last=race_template()
    require(text.startswith(first) and text.endswith(last) and 'id="parkingLamp"' in first and
            'id="couplingLamp"' in first and 'hidden=!f.parking_brake' in last and
            'hidden=!f.hitch' in last,"stale lamp display")
    frames=json.loads(text[len(first):-len(last)])["hud_track"]
    require(frames==trace["hud_track"],"incomplete report")
    changes=[]
    for frame in frames:
        state=lamps(frame)
        if not changes or changes[-1][1:]!=state[1:]:
            changes.append(state)
    require(changes==CHANGES,"missing intermediate transition")
    return dict(slots=[cab,rear],kg=payload,debit=debit,states=[lamps(r["hud"]) for r in rows[:-1]],
                changes=changes,speed=round(rows[9]["speed_m_s"]*1000),resume=resumed[0]["tick"],
                journal=digest(path),template=fingerprint([first,last]))


def record(build,tables,local_copy=False):
    program=delivery_program(build,"Release")
    test=probe_program(program,"lamps")
    target=ref.platform_of(program)
    names=[line.split("\t")[2] for line in (build/"quick-Release.tsv").read_text("utf8").splitlines()
           if line.startswith("lamps\t")]
    require(ref.platform_of(test)==target and len(names)==len(set(names))==ATOMIC,"lamps binary or tests")
    subprocess.run([test,"--batch",*names],check=True,capture_output=True,timeout=15)
    rows={}
    goods=tables/"merchandise.txt"
    source=ref.load(ref.EVIDENCE/"hitch-reht2.json")
    require(digest(goods)==source["hitch"],"goods changed")
    for ed in ("steam","gog"):
        root=ARCHIVE/ed/"lab13/game"
        old=source["results"][ed]["hitch"]
        game,limits=hitch.limits(root,ed)
        require(game==old["game"] and limits==old["limits"],"different hitch rules")
        with TemporaryDirectory(prefix="reht2-lamps-") as tmp:
            folder=Path(tmp)
            stock=folder/"stock.rhto"
            stock.write_bytes(supply(list(archived(ed)),goods)[0])
            require(digest(stock)==old["stock"] and digest(root/"vehicle.tech")==old["tech"] and
                    digest(root/"COMMON"/"TRUCKS.B3D")==old["trucks"],"different inputs")
            if local_copy:
                dest=folder/"game"
                dest.mkdir()
                stage_trip_files(root,dest)
                for name in ("vehicle.tech","merchandise.sch","WEATHER.INI","TRUCK.INI"):
                    shutil.copyfile(root/name,dest/name)
                root=dest
            rows[ed]=dict(game=game,tech=old["tech"],stock=old["stock"],trucks=old["trucks"],
                          rigs={key:drive(program,root,goods,stock,key) for key in SCENES})
    return dict(target=target,binaries=dict(test=digest(test),delivery=digest(program)),cases=names,results=rows)


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==TARGETS and set(data["results"])=={"steam","gog"}
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"cab_edge","cab_loss","cab_stop","tape_bad","tape_off","input_reverse","tape_truck"}<=set(data["cases"]),
            "missing lamp cases")
    binaries={v for a in data["programs"].values() for v in a.values()}
    require(len(binaries)==6 and all(set(b)=={"delivery","test"} for b in data["programs"].values()) and
            all(re.fullmatch(r"[a-f0-9]{64}",v) for v in binaries),"mixed programs")
    source=ref.load(ref.EVIDENCE/"hitch-reht2.json")["results"]
    for ed,d in data["results"].items():
        old=source[ed]["hitch"]
        require(set(d["rigs"])==set(SCENES) and all(d[k]==old[k] for k in ("game","tech","trucks","stock")),
                "different installation")
        for key,row in d["rigs"].items():
            cab,rear,_,payload,_,debit=hitch.DRIVES[key]
            require(row["states"]==STATES and row["changes"]==CHANGES and row["slots"]==[cab,rear] and
                    row["resume"]==123 and row["kg"]==payload and row["debit"]==debit and
                    row["speed"]==dict(depot=2573,storm=3186,platform=2248)[key],"lamps, speed or order")
            require(row["journal"]==JOURNALS[ed][key] and
                    row["template"]=="5052e526466677400dbecefd9a8466ed6964cb4ff2645621f9b3d093522d6559",
                    "different trailer journal or HTML")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        require(len(rows)==6 and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==
                {("HUD-05",ed,"sim",target) for ed in ("steam","gog") for target in TARGETS} and
                all(r["verdict"]=="internal" and r["actual"]=="evidence/lamps-reht2.md" and
                    r["original"]=="evidence/lamps-original.md" for r in rows),"stale HUD-05 results")


def merge(rows):
    return study.merge(rows,RUN,audit)


if __name__=="__main__":
    study.main(__doc__,record,merge)
