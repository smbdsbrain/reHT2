"""Independent course geometry, score rules, complete matches and UDP loopback."""
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
import math
import re
import struct
import subprocess as sp

from atomic_build import probe_program
from coverage_inventory import b3d, chunks
from probe_depots import TARGETS, digest, fingerprint, ref, require
from probe_incidents import image

RUN="sport-20261226"
ATOMIC=200
NAMES="3eefa1aa26d892c14b1c4825f2c8e6d938db17e3ca8c5cbfb73641d59560eb21"
CASES=("REF-80","REF-81","REF-82","REF-83",*(f"NET-{i:02}" for i in range(1,10)),
       *(f"SPORT-{i:02}" for i in range(1,10)),"INPUT-13","HUD-41","FLOW-44","FLOW-45","FLOW-46")
MODES={"network":CASES}
FILES=["MTR/tr.way","MTR/tr.b3d","MENV/dr.way","MENV/dr.b3d","MTB/tb.b3d",*(f"MTR/terrain{i}.raw" for i in range(3))]
GATES=[50,200,50,400,400,50,200,50,100]


def verdict(case):
    return "match" if case.startswith("REF-") else "internal"


def fleet_program(program):
    return probe_program(program,"sport")


def tools(program):
    return {"sport":program.with_name("reht2_sport"+program.suffix)}


def survey(path):
    road=dict(chunks(path.read_bytes()))["WTWR"]
    nodes,segments={},[]
    for _,room in chunks(dict(chunks(road))["GDAT"]):
        for kind,body in chunks(room):
            if kind not in {"RNOD","RSEG"}:
                continue
            d=dict(chunks(body))
            if kind=="RNOD":
                key=d["NNAM"].rstrip(b"\0").decode("ascii")
                if key.startswith(("start","check","fline","finish")):
                    require(key not in nodes,"duplicate named point")
                    nodes[key]=struct.unpack_from("<ddd",d["POSN"])
            else:
                segments.append((struct.unpack("<dd",d["WDTH"]),list(struct.iter_unpack("<ddd",d["VDAT"][4:]))))
    return nodes,segments


def actions(path):
    raw=path.read_bytes()
    nodes=b3d(path)[0]
    for i,(_,_,kind,offset) in enumerate(nodes):
        if kind==13:
            op,arg=struct.unpack_from("<II",raw,offset+56)
            if op==7:
                yield arg,nodes[i-4:i],raw


def courses(root,run):
    nodes,_=survey(root/"MENV/dr.way")
    planes=Counter(k for k,_,_ in actions(root/"MENV/dr.b3d"))
    require(planes==Counter({i:2 for i in range(5)}),"DR marks")
    laps=[]
    for d in (1,2):
        arena=run("circuit","--direction",d,"--inspect")
        grid=[list(nodes[f"start{d}_{i}"]) for i in range(1,9)]
        require(grid==arena["layout"] and len(arena["gates"])==len(planes),"MENV positions")
        laps.append([len(grid),arena["walls"],arena["faces"],round(arena["lap"]*1000),
                     *[round(n*1000) for n in arena["gates"]]])
    # Validate connectivity with the native file order, independently of the
    # engine's lookup by start point. No RNOD-to-RNOD chords as distances.
    nodes,segments=survey(root/"MTR/tr.way")
    require(len(nodes)==32 and len(segments)==26 and all(w==(4,4) for w,_ in segments),"trial widths")
    route=run("trial","--inspect")
    require(len(route["layout"])==8 and route["walls"]==8 and len(route["gates"])==3,"trial size")
    lengths=[]
    for i,row in enumerate(route["layout"],1):
        ids=[15,16,18,17,19] if i==6 else list(range(3*(i-1)+2*(i>6),3*i+2*(i>6)))
        start,check,line,park=[nodes[f"{s}1_{i}"] for s in ("start","check","fline","finish")]
        require(list(start[:2])==row[:2] and abs(start[2]-row[6])<.001 and len(ids)==row[2],"trial start")
        path=[segments[k][1] for k in ids]
        ends=[check,line,park]
        require(path[0][0]==start and path[1][0]==check and path[-1][0]==line,"trial starts")
        require(all(math.dist(p[-1],q[0])<.0005 for p,q in zip(path,path[1:])), "broken trial connector")
        require(all(math.dist(p[-1],q)<.0005 for p,q in zip([path[0],*path[-2:]],ends)),"trial ends")
        metres=[sum(math.dist(x,y) for x,y in zip(seg,seg[1:])) for seg in path]
        mm=[round(sum(metres[:cut])*1000) for cut in (1,-1,len(ids))]
        require(row[3:6]==mm,("trial distances",i,mm,row))
        lengths.append(mm)
    boxes={}
    for k,parents,raw in actions(root/"MTR/tr.b3d"):
        axes=[[],[]]
        for _,_,kind,o in parents:
            x,y,z,d=struct.unpack_from("<4f",raw,o+56)
            axis=int(abs(y)>abs(x))
            require(kind==9 and abs(z)<.001 and abs((x,y)[axis])>.999,"trial plane")
            axes[axis].append(-d/(x,y)[axis])
        expected=sorted(axes[0])+sorted(axes[1])
        require(len(expected)==4 and math.dist(expected,route["gates"][k])<.00001,"trial gate")
        boxes[k]=[round(v*1000) for v in expected]
    field=run("ball","--inspect")
    path=root/"MTB/tb.b3d"
    raw=path.read_bytes()
    centre=radius=None
    rails=[]
    for _,name,kind,o in b3d(path)[0]:
        if kind==24 and name=="AnmObj0251000Space":
            centre=struct.unpack_from("<3f",raw,o+76)
        if kind==37 and name=="Ball_0":
            radius=struct.unpack_from("<f",raw,o+52)[0]
        if kind==20 and name.startswith("s_"):
            count,action,material,num=struct.unpack_from("<4I",raw,o+56)
            if action:
                require((count,action,material,num)==(2,2,2,4),"bad award")
            points=struct.unpack_from("<f",raw,o+72)[0] if action else 0
            xy=[struct.unpack_from("<ff",raw,o+72+4*num+j*12) for j in range(count)]
            rails.extend((p,q,points) for p,q in zip(xy,xy[1:]))
    require(len(rails)==len(field["layout"])==field["walls"]==26 and centre and radius,"rink")
    for j,(p,q,points) in enumerate(rails):
        require(rails[j-1][1]==p and math.dist((*p,points),field["layout"][j])<.00001,"rink edge")
    require(math.dist((*centre,radius),field["sphere"])<.00001,"ball size")
    return dict(files=fingerprint([digest(root/f) for f in FILES]),laps=laps,trial=lengths,
                zones=[boxes[i] for i in range(3)],awards=[int(v) for _,_,v in rails if v],
                sphere=[round(v*1000000) for v in field["sphere"]],target=field["target"])


def scoring(root,ed):
    sha,_,check,_,real,_=image(root/"king.exe",ed)
    table,goal=(0x174530,0x176670) if ed=="steam" else (0x173c00,0x175d40)
    check(table+147,"dc1d")
    check(table+304,"dc1d")
    check(table+403,"fe027d0fdd41f8dc19dfe0f6c441741183fe02752bdd41f8dc19dfe0f6c401")
    check(goal+45,"dc15")
    check(goal+127,"046a055068b9030000")
    check(goal+200,"5268b8030000")
    return dict(game=sha,thresholds=[real(table+149),real(table+306),real(goal+47)])


def party(exe,data,joiner=None,incompatible=None):
    """Use real sockets. Wait for the port assigned by the OS, no fixed sleep."""
    client=joiner or exe
    def args(app,folder,mode):
        return [app,"--data",folder,"--mode",mode,"--headless","--wait-ms","12000"]

    with sp.Popen([*args(exe,data,"ball"),"--name","Алексей","--players","3","--host","0","--night","--wet",
                   "--difficulty","1","--traffic","15","--throttle","1000","--ticks","810"],
                  stdout=sp.PIPE,stderr=sp.PIPE) as host:
        try:
            port=str(json.loads(host.stdout.readline())["port"])
            remote=["--join","127.0.0.1",port,"--name"]
            for folder,mode,name,reason in [(incompatible or data,"ball" if incompatible else "trial","Rick","incompatible"),
                                            (data,"ball","алексей","duplicate")]:
                p=sp.run([*args(client,folder,mode),*remote,name],capture_output=True,timeout=8)
                require(p.returncode==1 and p.stderr.strip()==reason.encode(),("join refusal",reason,p.stderr))

            def join(name):
                p=sp.run([*args(client,data,"ball"),*remote,name,"--ready-ms","55","--pilot"],
                         capture_output=True,timeout=22)
                require(not p.returncode,("guest",name,p.stderr))
                return json.loads(p.stdout)

            with ThreadPoolExecutor(max_workers=2) as pool:
                guests=list(pool.map(join,["Rick","Андрей"]))
            out,err=host.communicate(timeout=6)
            require(not host.returncode,("host",err))
        finally:
            if host.poll() is None:
                host.kill()
                host.wait()
    shared=json.loads(out)
    require(shared.pop("me")==1 and sorted(g.pop("me") for g in guests)==[2,3],"peer identifiers")
    require(all(g==shared for g in guests),"different final snapshots")
    cars=shared["cars"]
    require(shared["stage"]=="playing" and shared["final"] and shared["elapsed"]==390 and
            {c["name"] for c in cars}=={"Алексей","Rick","Андрей"} and len(cars)==3 and
            all(c["ready"] and not c["out"] for c in cars) and sum(c["contacts"] for c in cars)>=2 and
            shared["ball"][2] in {1,2,3},"expected actual contact")
    return dict(tick=shared["tick"],rules=shared["rules"],agreed=1+len(guests),
                rejected=["edition" if incompatible else "arena","duplicate"],contact=True)


def scenes(program,tables,root,ed,source=None,accept=False):
    exe=tools(program)["sport"]

    def run(mode,*options):
        p=sp.run([exe,"--headless","--data",root,"--mode",mode,*map(str,options)],capture_output=True,timeout=70)
        require(not p.returncode,(mode,options,p.stderr))
        return json.loads(p.stdout)

    def brief(mode,tick):
        control=["--throttle",1000] if mode=="ball" else ["--pilot"]
        result=run(mode,"--view","--ticks",tick,*control)
        require(result["tick"]==tick and result["stage"]=="playing" and result["final"],"short sport scene")
        return [[c[k] for k in ("x","y","z","speed","gate","contacts")] for c in result["cars"]]

    def match(mode,players,direction):
        f=run(mode,"--direction",direction,"--players",players,"--pilot","--ticks",178000)
        cars=f["cars"]
        require(f["stage"]=="results" and f["final"] and len(cars)==players and
                all(c["ready"] and not c["out"] and not c["penalty"] for c in cars),("unfinished",ed,mode,players,f))
        ball=mode=="ball"
        if not ball:
            require(all(c["finish"]>0 and c["lap"]==(3 if mode=="circuit" else 0) for c in cars),"laps")
        results=[c["score" if ball else "finish"] for c in cars]
        for c,v in zip(cars,results):
            require(c["place"]==1+sum((x>v if ball else x<v) for x in results),"rank")
        return [f["tick"],f["winner"],f["ball"][3],results]

    with ThreadPoolExecutor(max_workers=4) as pool:
        jobs={}
        if accept:
            jobs["network"]=pool.submit(party,exe,root)
            for n in (2,3,4,8):
                jobs[f"ball{n}"]=pool.submit(match,"ball",n,1)
            for d in (1,2):
                jobs[f"ring{d}"]=pool.submit(match,"circuit",2,d)
            jobs["trial8"]=pool.submit(match,"trial",8,1)
        for mode,t in (("ball",725),("circuit",1360),("trial",850)):
            jobs[mode]=pool.submit(brief,mode,t)
        result={"source":scoring(source or root,ed),"arenas":courses(root,run),
                **{name:job.result() for name,job in jobs.items()}}
    check(ed,result,accept)
    return result


def check(ed,d,accept):
    expected=dict(
        source=dict(game=ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"],thresholds=[10,1,1000]),
        arenas=dict(files="775b5e8438de3bd7a972869cda5720b10c962c4b8d27d7fc80ed58e95ac8e206",
                    laps=[[8,893,5950,4068786,165017,1846589,2850372,3734026,15000],
                          [8,893,5950,4068786,165017,1796040,2679695,3660477,15000]],
                    trial=[[5754014,9300939,9394621],[5213854,9029257,9078210],
                           [5788635,9346545,9429503],[5050301,8631485,8682102],
                           [5106221,8683368,8738370],[5299174,8908446,8956585],
                           [5103544,9304528,9370615],[6170712,9791488,9836140]],
                    zones=[[2272500,2287500,-3240000,-3180000],[4523652,4538652,-5658340,-5598340],
                           [2188500,2203500,-3789000,-3729000]],awards=GATES,sphere=[0,0,2500000,2503501],target=1000),
        ball=[[-745,0,0,2261,0,1],[1712,-118,0,-2280,0,1]],
        circuit=[[184114,-78458,0,16399,1,0],[196211,-81021,0,15082,1,0]],
        trial=[[2304505,-3223618,451959,15487,1,0],[2299083,-3193999,451959,15487,1,0]])
    if accept:
        expected.update(
            network=dict(tick=810,rules=[1,1,15,1,1],agreed=3,rejected=["arena","duplicate"],contact=True),
            ring1=[129582,2,0,[129162,128939]],ring2=[130608,2,0,[130188,129962]],
            trial8=[82426,4,0,[72700,70973,78608,65820,73490,69545,76085,82006]],
            ball2=[71880,2,14,[900,1000]],ball3=[35973,2,14,[500,1000,800]],
            ball4=[78993,2,14,[250,1050,350,150]],ball8=[76707,8,23,[250,150,100,250,450,200,750,1000]])
    require(isinstance(d,dict) and set(d)==set(expected),"wrong sport scenes")
    for key,value in expected.items():
        require(d[key]==value,("wrong sport scene",ed,key,d[key]))


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong sport cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"sport"},"missing sport")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"sport binaries")
    require(data["sport"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        require(set(result)=={"sport"},"unexpected scene")
        check(ed,result["sport"],True)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/sport-reht2.md"
                        and r["original"]=="evidence/sport-original.md" for r in rows),"stale sport cells")
