"""Independent recorder controls, short driving films and read-only playback."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import re
import struct
import subprocess

from atomic_build import probe_program
from probe_depots import TARGETS, archived, digest, fingerprint, ref, require, supply
from probe_incidents import image
from probe_shift import tools

RUN="video-20261226"
ATOMIC=178
NAMES="fb5c7f546ea405e00969008f8c003c5f397d9515743add0d37b867b6d9964065"
CASES=("REF-77","REF-78","REF-79",*(f"VIDEO-{i:02}" for i in range(1,14)),
       "DETAIL-03","CAM-08","INPUT-12","SHELL-12","HUD-40","SOUND-09","SAVE-51","SAVE-52",
       "FLOW-41","FLOW-42","FLOW-43")
MODES={"sim":CASES}


def verdict(case):
    return "match" if case.startswith("REF-") else "internal"


def fleet_program(program):
    return probe_program(program,"video")


def controls(program,game,ed):
    path=game/"king.exe"
    sha,u,check,ptr,real,_=image(path,ed)
    exe=path.read_bytes()
    base=0x1101c0 if ed=="steam" else 0x10f9f0
    check(base+5,"83c0e5573dbd000000")
    ids,targets=ptr(base+26),ptr(base+33)
    branches=[i+27 for i,v in enumerate(exe[ids:ids+190]) if v!=9]
    require(branches==[27,*range(208,217)] and exe[ids]==exe[ids+189]==0,"button dispatch")
    ops=[ptr(targets+4*exe[ids+code-27]) for code in branches]
    check(ops[6]+33,"c781101f000001000000")
    check(ops[7]+33,"c781101f0000ffffffff")
    check(ops[8]+8,"c782d00b000001000000")
    rate=[struct.unpack("<d",struct.pack("<II",u(ops[k]+lo),u(ops[k]+hi)))[0]
          for k,lo,hi in [(3,13,29),(4,12,28)]]
    check(ops[5]+6,"33f65f89b2181f0000")
    keys=[round(real(base+i)*10) for i in [0xe9,0x100,0x113,0x124,0x137,0x15b,0x16c,0x19c]]
    low,reverse,large,bound,medium,small,forward,high=keys
    require(keys==[-20,-10,3,-3,2,1,10,20] and rate==[1,-1],"transport constants")
    require(b"demo.tr0\0\0\0\0%s.tr\0" in exe,"recorder names")

    def change(n,code):
        if code==209:
            if n<low:
                return n
            delta=large if n<=reverse else medium if n<=bound else small if n<=large else medium if n<=forward else large
            return n-delta
        if n>high:
            return n
        delta=large if n>=forward else medium if n>=large else small if n>=bound else medium if n>=reverse else large
        return n+delta

    paths=[]
    for start,n in ((211,reverse),(212,0),(210,forward)):
        for action in (208,209):
            row=[start,action]
            for _ in range(32):
                row.append(change(n if len(row)==2 else row[-1],action))
            paths.append(row)
    p=subprocess.run([fleet_program(program),"--rates"],capture_output=True,timeout=10)
    require(not p.returncode and not p.stderr and [list(map(int,l.split())) for l in p.stdout.splitlines()]==paths,
            "C++ speed sequence")
    return dict(game=sha,branches=branches,keys=keys,samples=192,paths=fingerprint(paths),demo=(game/"demo.tr0").is_file())


def scenes(program,tables,root,ed,source=None,accept=False):
    evidence=controls(program,source or root,ed)
    trip=tools(program)["trip"]
    with TemporaryDirectory(prefix="reht2-video-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
        def run(path,*opts,bad=False):
            args=[trip,"--data",root,"--headless","--lite","--films",path,*opts]
            cmd=subprocess.run(list(map(str,args)),capture_output=True,timeout=60)
            if bad:
                require(cmd.returncode in (1,2) and cmd.stderr,("accepted invalid film",opts,cmd.returncode))
                return None
            require(not cmd.returncode and not cmd.stderr,(ed,opts,cmd.returncode,cmd.stderr[:180]))
            return json.loads(cmd.stdout)
        def record(name,ticks,*opts):
            path=folder/name
            live=run(path,"--ticks",ticks,"--record",name,*opts)
            file=path/("film-"+name+".rhtv")
            data=file.read_bytes()
            info=live["recording"]
            require(data[:8]==b"RHTV\x01\0\0\0" and info["name"]==name and info["ticks"]==ticks and
                    info["frames"]==1+(ticks+3)//4 and info["bytes"]==len(data) and not info["armed"] and not info["truncated"],"pending movie")
            return live,path,file

        def wall():
            live,path,file=record("Wall",1105,"--world","--vehicle",21,"--route","wall","--quality",2,"--weather","--mix")
            played=run(path,"--play","Wall","--mix","--transport","seek=53,next,prev,next,reverse,us=33334,home,finish")
            silent=run(path,"--play","Wall","--mix","--transport",
                       "seek=53,next,prev,seek=276,next,home,seek=276,play,faster,us=33334")
            require(silent["mixed"]==0 and silent["steps"][-1]["tick"]==1105,"audio while stepping or fast forwarding")
            frames=played["steps"]
            require(live["impacts"]==1 and frames[2]==frames[4] and frames[1]==frames[3]
                    and frames[2]["events"]&16 and not frames[1]["events"] and frames[6]["rate"]==-10
                    and frames[1]["xyz"]==frames[6]["xyz"] and frames[0]["xyz"]==frames[7]["xyz"]
                    and frames[-1]["dents"]==sum(live["world"]["dents"]) and live["mixed_blocks"]>0
                    and played["mixed"]>0 and played["bytes"]==file.stat().st_size,"wall, damage or sound")
            for axis,v in zip("xyz",frames[-1]["xyz"]):
                require(abs(1000*live[axis]-v)<1,"end displacement")
            return dict(ticks=[f["tick"] for f in frames],dents=[f["dents"] for f in frames],
                        loaded=played["loads"],drawn=played["drawn"],sound=played["mixed"]>0,step_audio=silent["mixed"])

        def library():
            path=folder/"library"
            config=folder/"menu.rhti"
            menu=["--preferences",config,"--menu-input"]
            toggle="WAIT,F9,ENTER,TEXT=Горный,ENTER,ENTER"
            off=run(path,*menu,toggle+",ENTER")
            require(not off["armed"] and not config.exists() and not path.exists(),"recording leaked before start")
            live=run(path,*menu,toggle+",TAB,DOWN,ENTER,ENTER","--ticks",13,"--keys-at",1,"V",
                     "--keys-at",5,"-","--keys-at",9,"V")
            title="Горный"
            before=digest(config)
            film=path/("film-"+title+".rhtv")
            tag=digest(film)
            require(live["recording"]["name"]==title and not live["recording"]["armed"],"menu latch")
            demo=run(path,*menu,"WAIT,F9,DOWN,DOWN,ENTER")
            play=run(path,*menu,"WAIT,F9,UP,ENTER")
            seq=run(path,"--play",title,"--transport","next,next,next,next,next,home,exit")
            require(seq["closed"] and demo["demo"] and not play["demo"] and demo["steps"]==play["steps"] and
                    play["steps"][-1]==seq["steps"][4] and digest(config)==before,"profile or demo mismatch")
            run(path,"--record",title,"--world","--ticks",5,bad=True)
            run(path,"--record","../bad","--world","--ticks",5,bad=True)
            run(path,"--record","Road","--world","--ticks",8)
            listing=run(path,"--list-films")["films"]
            require(listing==["Road",title] and digest(film)==tag,"list or overwrite")
            alt=path/"film-Road.rhtv"
            other=digest(alt)
            run(path,*menu,"WAIT,F9,UP,DEL,ESC")
            require(film.exists() and digest(film)==tag,"cancelled removal")
            run(path,*menu,"WAIT,F9,UP,DEL,ENTER")
            require(not film.exists() and digest(alt)==other and run(path,"--list-films")["films"]==["Road"],"removal")
            (path/"film-Road.rhtv.writing").mkdir()
            (path/"film-Broken.rhtv").write_bytes(alt.read_bytes()[:-3])
            run(path,"--play","Broken",bad=True)
            run(path,"--play",title,bad=True)
            run(path,"--play","Road","--transport","exit,next",bad=True)
            run(path,*menu,"WAIT,F9,UP,UP,DEL,ENTER")
            require(run(path,"--list-films")["films"]==["Broken","Road"] and digest(alt)==other and
                    digest(config)==before,"foreign deletion or profile change")
            return dict(demo=demo["frames"],camera=[s["cabin"] for s in seq["steps"]],steps=[s["tick"] for s in seq["steps"]],
                        list=listing,deleted=1,rejected=5,profile=True)

        def career(name):
            journal=folder/(name+".rhtk")
            gate,ticks,path_args={
                "Post":("0104",2600,["--section","room_db_018","room_db_021","--traffic",1,"--patrols"]),
                "Valley":("0104",1380,["--section","room_da_190","room_aa_000"]),
                "Stores":("0102",9,["--business",1,"load","--business",5,"drop","--business",7,"collect"]),
            }[name]
            live,path,file=record(name,ticks,"--world","--career",gate,"--tables",tables,"--supply",stock,
                                  "--seed",38,"--free","--vehicle",21,"--solo","--quality",2,"--run-save",journal,*path_args)
            signature=digest(journal),digest(file),digest(stock)
            script={"Post":"seek=218,seek=580,seek=609,prev,next,home,finish",
                    "Valley":"finish,home,seek=345,home",
                    "Stores":"next,next,prev,next,finish"}[name]
            result=run(path,"--play",name,"--transport",script,"--run-save",journal)
            require((digest(journal),digest(file),digest(stock))==signature,"movie modified session")
            frames=result["steps"]
            end=frames[-2 if name=="Valley" else -1]
            require(end["tick"]==ticks and end["room"]==live["world"]["room"] and end["cash"]==live["job"]["balance_micro"]
                    and abs(end["xyz"][0]-live["x"]*1000)<1 and abs(end["xyz"][1]-live["y"]*1000)<1,
                    ("movie terminal",name,end))
            if name=="Post":
                require(frames[3]==frames[5] and any(x[0]==2 for x in frames[3]["actors"])
                        and not frames[4]["shot"] and frames[3]["shot"]==frames[3]["hit"]==1
                        and result["steps"][1]["panel"]==31 and frames[2]["panel"]==32
                        and end["dents"]==sum(live["world"]["dents"]),"post reversal")
            elif name=="Valley":
                require(frames[1]==frames[3] and frames[2]==frames[4] and live["world"]["heightfield"],"portal reversal")
            else:
                require(frames[1]==frames[3] and frames[2]==frames[4] and frames[1]["kg"]==6800
                        and frames[0]["cash"]>end["cash"] and not end["kg"],"cab or ledger")
            return dict(ticks=[s["tick"] for s in frames],rooms=[s["room"] for s in frames],
                        panels=[s["panel"] for s in frames],actors=[len(s["actors"]) for s in frames],
                        cash=end["cash"],dents=end["dents"],maximum=result["actors"],preserved=True)

        with ThreadPoolExecutor(max_workers=3) as pool:
            jobs={"wall":pool.submit(wall),"Post":pool.submit(career,"Post")}
            if accept:
                jobs.update(library=pool.submit(library),Valley=pool.submit(career,"Valley"),Stores=pool.submit(career,"Stores"))
            result={"source":evidence,**{name:job.result() for name,job in jobs.items()}}
    check(ed,result,accept)
    return result


def check(ed,d,accept):
    source=dict(game=ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"],
                branches=[27,*range(208,217)],keys=[-20,-10,3,-3,2,1,10,20],samples=192,
                paths="f38428eadcbdb9f09263dd2c39a500aaf1e818da51ccf66989dde8c874e6bb8e",demo=False)
    require(d.get("source")==source,"wrong transport sources")
    require(d.get("wall")==dict(dents=[0,0,2,0,2,2,0,0,2],drawn=19,loaded=6,sound=True,step_audio=0,
                                 ticks=[0,212,216,212,216,216,212,0,1105]),"wall playback")
    def road(name,ticks,rooms,panels,actors,cash=40000000000,dents=0):
        expected=dict(ticks=ticks,rooms=["room_"+key for key in rooms.split()],panels=panels,actors=actors,
                      maximum=max(actors),cash=cash,dents=dents,preserved=True)
        require(d.get(name)==expected,("film mismatch",ed,name,d.get(name)))
    road("Post",[0,872,2320,2436,2432,2436,0,2600],"db_018 db_019 db_020 db_020 db_020 db_020 db_018 db_020",
         [13,31,32,32,32,32,13,32],[0,1,1,1,1,1,0,1],dents=4)
    if accept:
        road("Stores",[0,4,8,4,8,9],"ar_046 "*6,[14,0,14,0,14,14],[5]*6,cash=39310072468)
        road("Valley",[0,1380,0,1380,0],"da_190 aa_000 da_190 aa_000 da_190",[13]*5,[0]*5)
        require(d.get("library")==dict(camera=[0,1,1,0,0,0,0,0],deleted=1,demo=5,list=["Road","Горный"],
                                        profile=True,rejected=5,steps=[0,4,8,12,13,13,0,0]),"movie list")
    require(set(d)=={"source","wall","Post"}|({"Stores","Valley","library"} if accept else set()),"video cases")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong video cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"video binaries")
    require(data["video"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        require(set(result)=={"video"},"unexpected scene")
        d=result["video"]
        require(d.get("source") and isinstance(d["source"],dict),"missing sources")
        check(ed,d,True)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/video-reht2.md"
                        and r["original"]=="evidence/video-original.md" for r in rows),"stale video cells")
