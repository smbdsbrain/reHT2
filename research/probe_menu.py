"""Short runs from the same menu, physical keys, traffic and career journal as the interactive game."""
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from probe_continuity import compare
from probe_depots import TARGETS,digest,fingerprint,ref,require,archived,supply
from probe_journey import order_reference
from probe_firm import expected as vehicle_data
from probe_shift import tools

RUN="menu-20261226"
ATOMIC=196
CASES=("SHELL-01","SHELL-02","SHELL-04","SHELL-05","SHELL-11","INPUT-01","INPUT-07","INPUT-10","DRIVE-06")
MODES={"sim":CASES,"arcade":(*CASES,"INPUT-02","INPUT-05","DRIVE-01")}


def fleet_program(program):
    return probe_program(program,"menu")


def verdict(case):
    return "internal"


def scenes(program,tables,root,ed,source=None,accept=False):
    original=source or root
    result=dict(game=digest(original/"king.exe"),tech=digest(original/"vehicle.tech"))
    order_reference(ed,result)
    binary=tools(program)["trip"]
    with TemporaryDirectory(prefix="reht2-menu-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
        result["supply"]=digest(stock)
        require(result["supply"]==ref.load(ref.EVIDENCE/"continuity-reht2.json")["results"][ed]["continuity"]["supply"],
                "different opening board")
        args=[binary,"--headless","--lite","--quality","2","--data",root,"--tables",tables,
              "--supply",stock,"--career","0104","--seed","38","--traffic","1"]
        settings=folder/"controls.rhti"
        initial=folder/"first.rhtk"
        direct=folder/"direct.rhtk"
        tail=folder/"tail.rhtk"

        def run(menu,*tokens,reject=False):
            raw=subprocess.run([*args,"--menu-input",menu,*map(str,tokens)],capture_output=True,timeout=40)
            if reject:
                require(raw.returncode and not raw.stdout and b"invalid RHTI" in raw.stderr,"invalid preferences accepted")
                return
            require(not raw.returncode and not raw.stderr,(ed,raw.returncode,raw.stderr[:250]))
            return json.loads(raw.stdout)

        # No game ticks are spent on splash, editing or cancelling settings.
        panes=[]
        for path,section,row,locked in (("ENTER",0,0,0),("WAIT,DOWN,ENTER,DOWN,DOWN,ENTER,B",2,2,1),
                                        ("WAIT,DOWN,DOWN,DOWN,ENTER,UP",4,11,0),("WAIT,UP,UP,ENTER",5,0,0)):
            d=run(path,"--preferences",settings)
            require(d["menu"]=="waiting" and not d["continue"] and not settings.exists()
                    and (d["section"],d["row"],d["capture"])==(section,row,locked) and d["triangles"]>100,
                    "bad focus, settings or input leak")
            panes.append([section,row,locked,d["triangles"]])
        result["panes"]=panes
        require(d["models"]==15 and d["choices"]==56,"vehicle filter")
        result["pool"]=[d["models"],d["choices"]]
        remap="WAIT,DOWN,ENTER,ENTER,DOWN,DOWN,ENTER,G,DOWN,DOWN,DOWN,DOWN,ENTER,Q,TAB,UP"
        setup=remap+",ENTER,DOWN,DOWN,RIGHT,DOWN,RIGHT,DOWN,RIGHT,DOWN,LEFT,DOWN,DOWN,ENTER"
        start="WAIT,ENTER,ENTER"
        first=("--keys-at",1,"A,Q,W,L","--keys-at",3,"-")
        more=("--keys-at",24,"G,CTRL,HOME","--keys-at",48,"G,CTRL","--keys-at",86,"-",
              "--keys-at",87,"A","--keys-at",88,"-","--keys-at",112,"G,CTRL")
        opts=("--preferences",settings,"--page",1)
        cut=run(setup,*opts,"--ticks",10,*first,"--run-save",initial)
        c=cut["controls"]
        require(c["gear"]==1 and c["shift"]==9 and c["manual"] and c["arcade"] and not cut["speed"]
                and cut["road"]["pages"]==1 and cut["road"]["stations"]==38 and
                (c["traffic"],c["fair"],c["days"])==(2,65,45) and cut["job"]["cargo"]==6800
                and cut["weather"]["wiping"] and cut["weather"]["lights"],"first shift, controls or loading")
        require(settings.stat().st_size==128 and settings.read_bytes()[:4]==b"RHTI" and
                initial.read_bytes()[:5]==b"RHTK\x02","wrong input format")
        result["settings"]=digest(settings)
        result["clutch"]=[cut["ticks"],c["gear"],c["shift"],cut["job"]["cargo"],cut["weather"]["lights"]]
        full=run(start,*opts,"--ticks",145,*first,*more,"--run-save",direct)
        c=full["controls"]
        require(c["gas"]=="G" and c["confirm"]=="Q" and "G GAS" in full["f1"][1] and "Q CONFIRM" in full["f1"][3] and
                "HOME ZOOM OUT" in full["f1"][7] and c["gear"]==3 and c["zoom"]>1 and full["speed"]>0
                and full["job"]["progress_mm"]>0 and full["company"]["variant"]==63 and
                full["company"]["cash"]==40000000000 and c["layout"]=="steam" and not c["off"],"career or remapped F1")
        result["road"]=[full["ticks"],full["slot"],full["company"]["variant"],c["gear"],round(c["rpm"]),
                        round(full["speed"]*1000),full["job"]["progress_mm"],full["company"]["cash"],
                        full["road"]["fuel_ppb"],full["weather"]["second"]]
        result["f1"]=fingerprint(full["f1"])
        if not accept:
            return result
        restored=run("WAIT,DOWN,ENTER",*opts,"--run-load",initial,"--run-save",tail,"--ticks",135,*more)
        compare(restored,full,tail,direct)
        require(restored["resumed"]==10 and restored["controls"]==c and restored["f1"]==full["f1"]
                and digest(settings)==result["settings"],"clutch restart or binding drift")
        result["journal"]=digest(tail)
        result["resume"]=restored["resumed"]
        # The old keys must not load a consignment or press the gas.
        inactive=run(start,*opts,"--ticks",60,"--keys-at",1,"UP,ENTER,A")
        require(not inactive["speed"] and not inactive["job"]["cargo"] and inactive["career"]["empty"],"obsolete key leak")
        off=run(start,*opts,"--ticks",45,"--keys-at",1,"SPACE,G,A","--keys-at",2,"SPACE,G","--keys-at",5,"G")
        require(off["controls"]["off"] and not off["controls"]["rpm"] and not off["speed"] and not off["job"]["used_ml"],
                "engine off still consumes fuel")
        result["off"]=[off["ticks"],off["controls"]["off"],off["job"]["used_ml"],inactive["ticks"],inactive["job"]["cargo"]]
        layout=[]
        for name in ("steam","gog"):
            d=run(start,"--manual","--layout",name,"--keys-at",1,"HOME,S,UP,CTRL","--ticks",61)
            k=d["controls"]
            require(k["layout"]==name and k["manual"] and not k["arcade"] and d["road"]["stations"]==38,
                    "profile override")
            layout.append([round(k["zoom"]*100),k["gear"],round(d["speed"]*1000)])
        require(layout[0]==[112,1,0] and layout[1][:2]==[88,2] and layout[1][2]>0,"physical S / Home")
        result["layout"]=layout
        other=run("WAIT,ENTER,DOWN,LEFT,UP,ENTER","--keys-at",1,"X,UP,CTRL","--ticks",55)
        require(other["slot"]==other["company"]["slot"]==20 and other["company"]["variant"]==78 and
                other["controls"]["gear"]==0 and other["speed"]<0 and other["company"]["cash"]==40000000000,
                "wrong car, gear or opening account")
        result["other"]=[other["slot"],other["company"]["variant"],other["controls"]["gear"],
                         round(other["speed"]*1000),other["visual"]["root"],other["company"]["cash"]]
        # Run the same shipment with the other service policy. A pump cannot
        # change torque, weather or the price of a job outside its zone.
        manual=run(setup.replace("DOWN,DOWN,RIGHT,DOWN,RIGHT","DOWN,DOWN,DOWN,RIGHT"),
                   "--ticks",145,*first,*more,"--page",1)
        require(not manual["controls"]["arcade"] and manual["job"]==full["job"] and
                manual["road"]==full["road"] and manual["f1"]==full["f1"] and
                manual["weather"]==full["weather"] and manual["company"]==full["company"],
                "service mode leaked into driving or billing")
        result["parallel"]=[manual["controls"]["arcade"],manual["controls"]["gear"],manual["road"]["stations"],
                            manual["job"]["progress_mm"]]
        # Hold the ignition switch past a change of steering input, release and
        # restart. Verify Ctrl steering in both directions on the same passenger car.
        turns=[]
        for turn in ("LEFT","RIGHT","LEFT,RIGHT"):
            d=run(start,"--vehicle",0,"--stations","arcade","--ticks",88,
                  "--keys-at",1,"SPACE,L,UP","--keys-at",5,"SPACE,L,UP,LEFT","--keys-at",9,"-",
                  "--keys-at",10,"SPACE,UP,CTRL,"+turn,"--keys-at",13,"UP,CTRL,"+turn)
            ctrl=d["controls"]
            require(ctrl["arcade"] and d["slot"]==0 and d["company"]["variant"]==44 and
                    d["weather"]["lights"]==1 and not ctrl["off"] and ctrl["rpm"]>0 and d["speed"]>0,
                    "ignition, light edge or car")
            turns.append([round(d["yaw"]*1000000),round(d["speed"]*1000)])
        require(turns[0][0]>turns[2][0]>turns[1][0],"Ctrl steering or opposing arrows")
        result["turns"]=turns
        # Select a different paint from the car / truck group for each
        # model. Reject tractors, trailers and a fallback to the default cab.
        choices={}
        for ident,(slot,weight,price,kind) in vehicle_data(original/"vehicle.tech",tables/"evehicles.txt").items():
            if kind in (b"lorry",b"car") and price:
                choices.setdefault(slot,[]).append(ident)
        require(len(choices)==result["pool"][0] and sum(map(len,choices.values()))==result["pool"][1],"incomplete vehicle pool")
        models=[]
        for slot,variants in sorted(choices.items()):
            d=run("WAIT,ENTER,DOWN,RIGHT,UP,ENTER","--vehicle",slot,"--ticks",6,"--keys-at",1,"B")
            require(d["slot"]==d["company"]["slot"]==slot and
                    d["company"]["variant"]==d["controls"]["variant"]==variants[1] and
                    d["controls"]["parking"] and not d["speed"] and not d["job"]["cargo"] and
                    d["company"]["cash"]==40000000000 and d["visual"]["body_faces"]>0,
                    (slot,"wrong paint or initial state"))
            models.append([slot,variants[1],d["visual"]["root"],d["visual"]["cab"],d["job"]["to"]])
        result["models"]=models
        bad=bytearray(settings.read_bytes())
        bad[15]^=1
        settings.write_bytes(bad)
        run(start,*opts,"--ticks",1,reject=True)
        require(settings.read_bytes()==bad,"corrupt file overwritten")
        return result


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            fingerprint(data["cases"])=="eb28590e1ac8fc7caa26053d120073077580170a33e8fa6215c47dc6c2ca9161",
            "wrong menu cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"menu binaries")
    require(data["menu"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    sources=ref.load(ref.EVIDENCE/"continuity-reht2.json")["results"]
    # RHTK v3 preserves keys held at the end of the last sample.
    active={"steam":"368b8eb1e66c9416868f7018b01d91b3376063956112536f8bcc900b2d2bcb21",
            "gog":"5305dbf75821b7de2f72fff6fd35a616cb4e38ba804cf9278a0a6d78faa82ddf"}
    journals={"steam":"3518aa2581951b61b5a8bdee1f88fc08db3f66c7f4e12acfa401512b3bde7591",
              "gog":"475657553e4299630ece178c49389d3bd0ff402bf50fdc16eb545ca4e3b4b3ee"}
    for ed,result in data["results"].items():
        d=result["menu"]
        require(set(result)=={"menu"} and all(d[k]==sources[ed]["continuity"][k] for k in ("game","tech","supply")),
                "different installation, vehicles or supply")
        require(d["panes"]==[[0,0,0,6746],[2,2,1,6926],[4,11,0,9802],[5,0,0,6116]]
                and d["pool"]==[15,56] and fingerprint(d["models"])=="9ffe9cbad689a2d191b7065436b2c03df20dfb533179fc809d048773fd79c7d0",
                "menu focus, scene or starter list changed")
        require(d["settings"]=="b5da8230bf6310f8b6682a3cc60999055bb770ee409ac4ccf76ef1d1407bdc02"
                and d["f1"]=="92bab44595d238b9dd6347a8c43c7b905e2e3a8f05c909aac9ed356061111e1d"
                and d["layout"]==[[112,1,0],[88,2,2137]],"settings or physical mapping")
        require(d["clutch"]==[10,1,9,6800,1] and d["resume"]==10 and d["journal"] in (journals[ed],active[ed])
                and d["road"]==[145,21,63,3,993,1342,800,40000000000,999728248,36118]
                and d["parallel"]==[0,3,38,800],"journal, clutch, price or weather drift")
        require(d["other"]==[20,78,0,-1561,"RenaultR",40000000000] and d["off"]==[45,1,0,60,0]
                and d["turns"]==[[-2228611,2055],[-2377880,2055],[-2303611,2055]],"starter, reverse or steering")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/menu-reht2.md"
                        and r["original"]=="evidence/menu-original.md" for r in rows),"stale menu cells")


def frames(program,tables,directory):
    """The two exact raster samples are optional and separate from logic tests."""
    from probe_depots import ARCHIVE
    scripts={"steam":("WAIT,ENTER,DOWN",5940,"d2c284c3d588311801147f0c0906c09784a3e6ea199c0731a2d80896626fb255"),
             "gog":("WAIT,DOWN,ENTER,ENTER,DOWN,DOWN,ENTER,B",6896,"a348a2dde96cd98546780d918a0f2ca8b2d2ef3767391943e8ec2bf40f8a29cc")}
    target=ref.platform_of(program)
    directory.mkdir(exist_ok=True,parents=True)
    for ed,(keys,faces,expected) in scripts.items():
        dest=directory/f"{ed}-{target}.bmp"
        require(not dest.exists(),"use an empty capture folder")
        with TemporaryDirectory(prefix="reht2-screen-") as tmp:
            stock=Path(tmp)/"supply.rhto"
            stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
            data=subprocess.check_output([program,"--data",ARCHIVE/ed/"lab13/game","--tables",tables,
                "--supply",stock,"--career","0104","--quality","2","--lite","--capture",dest,
                "--menu-input",keys],timeout=45)
        require(json.loads(data)["triangles"]==faces and digest(dest)==expected,("different raster sample",ed,dest))
        print(target,ed,faces,"triangles",expected)


if __name__=="__main__":
    import argparse
    parser=argparse.ArgumentParser(description="Check two offscreen GLES menu frames")
    for option in ("trip","tables","frames"):
        parser.add_argument("--"+option,type=Path,required=True)
    args=parser.parse_args()
    frames(args.trip,args.tables,args.frames)
