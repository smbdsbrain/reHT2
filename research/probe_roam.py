"""ROAM. Verify the native moving window against independent WAY and B3D readers."""
from collections import Counter, defaultdict
import math
import json
import re
import struct
import subprocess

from compare_orders import TARGETS, digest, ref, require
from coverage_inventory import b3d, chunks, index
from probe_visual import INVENTORY, checksum

RUN="roam-20261225"
ATOMIC=189
SCENARIOS=tuple(f"WORLD-{i:02}" for i in range(1,15))+("ART-04","ART-12","HIT-05")
REGIONS=tuple(k for k in INVENTORY["way"] if k.startswith("ENV."))
PINS=("mapBenzo_","mapSto_","mapPark_","map_town_","mapNumBenzo_","mapNameStore_","node_store_","map_gasholder_")


def inventory_cases():
    for scene in REGIONS:
        roots=INVENTORY["b3d"][scene]["roots"]
        suffixes={name[5:] for name,tag,_ in roots if tag==19 and name!="room_cf11"}
        for i,(name,_,_) in enumerate(roots):
            if any(name.startswith(p) and name[len(p):] in suffixes for p in ("hit_road_","hit_obj_")):
                yield f"MAP3.{scene}.{i:04}"
        for i,(_,segments,nodes) in enumerate(INVENTORY["way"][scene]):
            room=f"{scene}.{i:03}"
            yield "ROOM."+room
            for j in range(segments):
                yield f"SEG.{room}.{j:03}"
            for j,name in enumerate(nodes):
                # The warehouse batch already owns these cells.
                if not re.fullmatch(r"node_store_\d{4}",name):
                    yield f"NODE.{room}.{j:03}"


CASES=SCENARIOS+tuple(inventory_cases())
MODES={"sim":CASES}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"roam")


def tools(program):
    return {"trip":program.with_name("reht2_trip"+program.suffix)}


def verdict(case):
    return "internal"


def mm(x):
    return int(math.copysign(math.floor(abs(x)*1000+.5),x))


def regions(file,scene,rooms):
    raw=file.read_bytes()
    nodes,_=b3d(file)
    roots=INVENTORY["b3d"][scene]["roots"]
    names={n for n,_,_ in roots}
    instances=Counter()
    switches={}
    ordinal=-1
    current=None
    for depth,name,kind,offset in nodes:
        if not depth:
            root=name
            ordinal+=1
            require(roots[ordinal][:2]==[name,kind],(scene,ordinal,"root identity"))
            current=None
            if kind!=19:
                continue
            require(name not in rooms and name[5:7]==scene[4:].lower(),(scene,name))
            loc=((1+26*(ord(name[5])-97)+ord(name[6])-97)<<16)+ordinal
            pair=sum(1<<j for j,p in enumerate(("hit_road_","hit_obj_")) if p+name[5:] in names)
            current=rooms[name]=dict(loc=loc,pair=pair,exits=[],tunnel=False)
        switches={d:pair for d,pair in switches.items() if d<depth}
        if depth-1 in switches and struct.unpack_from("<I",raw,offset-4)[0]==444:
            switches[depth-1][0]+=1
        if kind==21:
            switches[depth]=[0,struct.unpack_from("<I",raw,offset+60)[0]]
        if kind==18 and all(frame==initial for frame,initial in switches.values()) and root.startswith(("hit_road_","hit_obj_")):
            target=raw[offset+88:offset+120].split(b"\0")[0].decode("ascii")
            basis=raw[offset+56:offset+88].split(b"\0")[0].decode("ascii")
            require(basis in names and (target in names or target in {"benzo_hit","benzo_bottom_hit"}),"hit template")
            instances["room_"+root.split("_",2)[2]]+=1
        if current is None:
            continue
        if kind==13 and name=="tunnel":
            require(struct.unpack_from("<I",raw,offset+56)[0]==22,"unexpected tunnel trigger")
            current["tunnel"]=True
        if kind==30:
            other=raw[offset+56:offset+88].split(b"\0")[0].decode("ascii").split(":")[-1]
            x,y,_,u,v,_=struct.unpack_from("<6f",raw,offset+88)
            current["exits"].append([other,mm(math.hypot(u-x,v-y))])
    require(ordinal+1==len(roots),scene)
    for key,n in instances.items():
        rooms[key]["instances"]=n


def read_way(file,scene,ways,anchors,endpoints,edges):
    raw=file.read_bytes()
    table=dict(chunks(dict(chunks(raw))["WTWR"]))["GDAT"]
    pos=0
    census=[]
    for _,room in chunks(table):
        fields=list(chunks(room))
        name=dict(fields)["RNAM"].rstrip(b"\0").decode("ascii")
        require(name not in ways,name)
        segments=ways[name]=[]
        nodes=[]
        for tag,data in fields:
            if tag=="RNOD":
                f=dict(chunks(data))
                key=f["NNAM"].rstrip(b"\0").decode("ascii")
                nodes.append(key)
                pin=next((k+1 for k,p in enumerate(PINS) if key.startswith(p)),0)
                point=struct.unpack("<3d",f["POSN"])
                orientation=struct.unpack("<12d",f["ORTN"]) if "ORTN" in f else ()
                anchors.append((point,[name,key,pin,struct.unpack("<I",f["FLAG"])[0],
                                       *map(mm,point),int(bool(orientation)),*map(mm,orientation)]))
            if tag!="RSEG":
                continue
            pos=raw.index(b"RSEG"+struct.pack("<I",len(data))+data,pos)
            f=dict(chunks(data))
            flags,_,lanes=struct.unpack("<IdI",f["ATTR"])
            pts=list(struct.iter_unpack("<3d",f["VDAT"][4:]))
            width=struct.unpack("<dd",f["WDTH"])
            segments.append([flags,lanes,len(pts),*map(mm,(*width,*pts[0],*pts[-1]))])
            for side,p in enumerate((pts[0],pts[-1])):
                endpoints[p].append((name,pos,side))
            edges[pts[0]].add(pts[-1])
            edges[pts[-1]].add(pts[0])
            pos+=8+len(data)
        census.append([name,len(segments),nodes])
    require(census==INVENTORY["way"][scene],(scene,"ordered WAY census"))


def reference(root):
    files=index(root)
    rooms,ways={},{}
    anchors=[]
    endpoints=defaultdict(list)
    edges=defaultdict(set)
    sources={}
    for scene in REGIONS:
        code=scene.replace(".","/").lower()
        regions(files[code+".b3d"],scene,rooms)
        read_way(files[code+".way"],scene,ways,anchors,endpoints,edges)
        for key in (code+".b3d",code+".way"):
            sources[key]=digest(files[key])
    named={p for p,_ in anchors}
    dead=sorted(v[0] for p,v in endpoints.items() if len(v)==1 and p not in named)
    sizes=[]
    rest=set(endpoints)
    while rest:
        q=[rest.pop()]
        for p in q:
            more=edges[p]&rest
            rest-=more
            q.extend(more)
        sizes.append(len(q))
    require(len(rooms)==1036 and len(ways)==941 and ways.keys()<=rooms.keys(),"WAY to B3D identity")
    require("room_cf11" not in ways and not rooms["room_cf11"]["exits"],"unexpected empty root")
    graph=[len(endpoints),len(sizes),sum(p in endpoints for p,_ in anchors)]
    return dict(rooms=rooms,ways=ways,nodes=[a for _,a in anchors],dead=dead,graph=graph,
                sizes=sorted(sizes,reverse=True),sources=checksum(sources))


def compare(lines,refdata):
    lines=iter(lines)
    require(next(lines)=="G "+" ".join(map(str,refdata["graph"])),"endpoint topology")
    dead=[]
    for _ in refdata["dead"]:
        tag,name,pos,side=next(lines).split()
        require(tag=="E","missing terminal")
        dead.append((name,int(pos),int(side)))
    require(sorted(dead)==refdata["dead"],"open endpoint mismatch")
    pins=Counter()
    for expected in refdata["nodes"]:
        tag,room,key,*data=next(lines).split()
        require(tag=="N" and [room,key,*map(int,data)]==expected,("anchor",room,key))
        pins[expected[2]]+=1
    seen={}
    surfaces={}
    totals=Counter()
    guides=[]
    for line in lines:
        tag,name,*fields=line.split()
        require(name in refdata["rooms"] and name not in seen,("room",name))
        room=refdata["rooms"][name]
        if tag=="X":
            require(name=="room_cf11" and not fields,"unexpected stub")
            seen[name]=[]
            continue
        require(tag=="R","room header")
        values=list(map(int,fields))
        loc,modules,count,faces,planes,walls,triangles,materials,tunnel,guide,pair,instances,links=values
        peers={name}|{peer for peer,_ in room["exits"]}
        require(peers<=refdata["rooms"].keys() and loc==room["loc"] and count==len(peers)
                and modules==len({n[5:7] for n in peers}) and materials>0 and triangles>0
                and instances==room.get("instances",0) and tunnel==room["tunnel"] and pair==room["pair"] and links==len(room["exits"]),
                (name,"window",values,room))
        for peer,span in room["exits"]:
            tag,dest,length=next(lines).split()
            require(tag=="P" and peer==dest and abs(int(length)-span)<=1,(name,"portal",peer,span))
        if guide:
            guides.append(name)
        totals.update(active=1,instances=instances,tunnels=tunnel,portals=links,faces=faces,planes=planes,walls=walls,
                      hit_road=pair&1,hit_obj=pair>>1,cross_region=sum(n[5:7]!=name[5:7] for n,_ in room["exits"]))
        seen[name]=values
        for seq,expected in enumerate(refdata["ways"].get(name,())):
            tag,*record=next(lines).split()
            values=list(map(int,record))
            masks=values[11:]
            require(tag=="S" and values[:11]==expected and len(masks)==3 and all(0<=v<=7 for v in masks),
                    (name,seq,"ordered RSEG",values,expected))
            surfaces[name+"."+str(seq)]=masks
            totals.update(segments=1,full=int(masks==[7]*3),empty=int(masks==[0]*3),
                          center=sum(bool(m&2) for m in masks),supported=sum(bin(m).count("1") for m in masks))
    require(seen.keys()==refdata["rooms"].keys(),"missing rooms")
    return dict(sources=refdata["sources"],graph=refdata["graph"],sizes=refdata["sizes"],
                open_ends=sorted([list(v) for v in dead]),places=[pins[k] for k in range(9)],
                positions=checksum(refdata["nodes"]),windows=checksum(seen),masks=checksum(surfaces),
                guides=sorted(guides),totals=dict(totals),gaps={k:v for k,v in surfaces.items() if v!=[7]*3})


ROUTES={
    "bridge":["be08","be09","bf00","bf01","bf02","bf03"],
    "tunnel":["ab_121","ab_012","ab_123"],
    "station":["ag_009","ag_010","ag_011"],
}


def commands(program,root):
    def drive(cmd):
        p=subprocess.run([tools(program)["trip"],"--data",root,"--headless","--world","--vehicle","21",
                          "--quality","2",*cmd.split()],capture_output=True,timeout=30)
        require(not p.returncode and not p.stderr,(cmd,p.returncode,p.stderr[:200]))
        d=json.loads(p.stdout)
        require(d["profile"]=="world-v1" and d["hz"]==120 and d["slot"]==21 and d["visual"]["root"]=="ZilR",
                ("wrong drive",cmd))
        return d

    def snapshot(d):
        w=d["world"]
        return {**{k:w[k] for k in ("rooms","peak_rooms","peak_modules","module_loads","module_drops","refreshes",
                                     "faces","terrain","map","marks","roads","event","changes","tunnel","arrived","dents")},
                "body":d["visual"]["body_faces"],"hits":d["impacts"],"contacts":d["min_contacts"],
                "crossings":d["crossings"],"ticks":d["ticks"],"stopped":abs(d["speed"])<.051,
                "position_dm":[round(10*d[k]) for k in ("x","y","z")],
                "weather":[d["weather"][k] for k in ("zone","shelter","rain_ppm")] if "weather" in d else []}

    results={}
    for route,path in ROUTES.items():
        for reverse in (False,True):
            a,b=(path[-1],path[0]) if reverse else (path[0],path[-1])
            options=""
            if route=="bridge" and not reverse:
                options="--map 1 --lite"
            if route=="tunnel":
                options="--weather --fair 0 --map 2"
            results[route+("_back" if reverse else "")]=snapshot(drive(f"--from room_{a} --to room_{b} {options}"))
    for name,args in dict(shuttle="--route shuttle",wall="--route wall",clear="--from room_ac_016 --ticks 3",
                          fall="--from room_ac_016 --change 1 6 --ticks 3",
                          reopen="--from room_ac_016 --change 1 6 --change 2 0 --ticks 3",
                          forced="--from room_ab_121 --climate 2 --fair 0 --ticks 128",
                          terrain="--from room_aa_000 --ticks 120").items():
        results[name]=snapshot(drive(args))
    return results


# ROAM originally used temporary WAY strips in AA000. The RAW field changes
# only the centre cross-section of segment 10. Keep both surveys immutable.
WAY_PROGRAMS="1e2fcbf3076e20dcc7fc54d6caf832e15d02e02184f86a0990cdd06009b16911"
WAY_SURVEY="ba9c284da4fb75359d898fc866be94e34bb3f9827bb28ee6e5b6bfccb747e8db"
RAW_SURVEY="fdb5f4155b81ebc3a58c595c6f08cfa2bf3927b3f95ab6a4cb81110ffa0b6e31"


def check_result(d,legacy=False):
    survey=d["survey"]
    require(checksum(survey)==(WAY_SURVEY if legacy else RAW_SURVEY),
            "world geometry, topology, lane masks or anchors changed")
    cli=d["cli"]
    for route,path in ROUTES.items():
        for reverse in (False,True):
            key=route+("_back" if reverse else "")
            w=cli[key]
            require(w["rooms"]==["room_"+k for k in (path[::-1] if reverse else path)]
                    and w["crossings"]==len(path)-1 and w["refreshes"]==len(path)
                    and w["arrived"] and w["stopped"] and not w["hits"] and w["contacts"]==4
                    and w["faces"]>0 and not any(w["dents"]),("incomplete drive",key))
    a,b=cli["bridge"],cli["bridge_back"]
    require(a["peak_rooms"]==4 and b["peak_rooms"]==7 and a["module_drops"]==1 and
            a["module_loads"]==b["module_loads"]==3 and a["map"]==1 and a["marks"]==159 and a["roads"]==1851,
            "map or working set")
    for key in ("tunnel","tunnel_back"):
        w=cli[key]
        require(w["tunnel"] and w["map"]==2 and w["weather"]==[5,1,0] and 0<w["marks"]<159,"shelter")
    require(cli["forced"]["weather"]==[2,0,1000000],"forced weather")
    w=cli["shuttle"]
    require(w["rooms"]==["room_be09","room_bf00"]*7 and w["module_loads"]==3 and
            w["contacts"]==4 and w["crossings"]==13 and not w["hits"],"seam oscillation")
    w=cli["wall"]
    require(w["dents"]==[0,0,2,0,0,0,0,0] and w["hits"]==1 and w["stopped"] and
            w["body"]==1580 and a["body"]==1604 and w["refreshes"]==2,"damage")
    a,b,c=(cli[k] for k in ("clear","fall","reopen"))
    require((a["faces"],b["faces"],c["faces"])==(1022,1034,1022) and
            (a["hits"],b["hits"],c["hits"])==(0,1,1) and (b["event"],c["event"])==(6,0)
            and c["changes"]==2 and c["refreshes"]==3,"dynamic barrier")
    require(cli["terrain"]["contacts"]==4 and not cli["terrain"]["hits"],"valley ground support")


def scenes(program,tables,root,ed,source=None,accept=True):
    root=source or root
    expected=reference(root)
    p=subprocess.run([fleet_program(program),"--survey",root],capture_output=True,timeout=90)
    require(not p.returncode and not p.stderr,(ed,p.stderr[:300]))
    result=dict(game=digest(root/"king.exe"),tech=digest(root/"vehicle.tech"),
                survey=compare(p.stdout.decode("ascii").splitlines(),expected),cli=commands(program,root))
    check_result(result)
    return result


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"trip_descend","chart_arrow","exit_first","wall_sweep","ground_layers","steer_joint",
             "trail_tunnel","switch_17","load_path","trip_stale"}<=set(data["cases"]),"roam cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"roam binaries")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    require(data["roam"]==prior["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        d=result["roam"]
        require(all(d[k]==prior["results"][ed]["firm"][k] for k in ("game","tech")),"wrong edition")
        check_result(d,legacy=checksum(data["fleet_programs"])==WAY_PROGRAMS)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/roam-reht2.md"
                        and r["original"]=="evidence/roam-original.md" for r in rows),"stale roam cells")


def segment_index():
    return {f"{name}.{j}":f"SEG.{scene}.{i:03}.{j:03}" for scene in REGIONS
            for i,(name,count,_) in enumerate(INVENTORY["way"][scene]) for j in range(count)}


def extract_gaps(lines):
    # Fast development check only. Acceptance still parses both data formats from scratch.
    wanted=segment_index()
    rooms=set()
    seen=set()
    gaps={}
    name=None
    for line in lines:
        tag,*row=line.split()
        if tag in {"R","X"}:
            name=row[0]
            require(name not in rooms,("repeat room",name))
            rooms.add(name)
            n=0
        elif tag=="S":
            require(name and len(row)==14,"malformed segment")
            key=f"{name}.{n}"
            n+=1
            require(key in wanted,("unlisted segment",key))
            seen.add(key)
            mask=list(map(int,row[-3:]))
            require(all(0<=v<=7 for v in mask),("bad mask",key))
            if mask!=[7,7,7]:
                gaps[key]=mask
    require(seen==set(wanted) and len(rooms)==1036,"partial survey")
    return gaps


def changes(old,new):
    for k in sorted(old.keys() | new.keys()):
        a=old.get(k,[7,7,7])
        b=new.get(k,[7,7,7])
        if a!=b:
            gained=sum(bin(y&~x).count("1") for x,y in zip(a,b))
            lost=sum(bin(x&~y).count("1") for x,y in zip(a,b))
            yield k,a,b,gained,lost


def status():
    import argparse
    from pathlib import Path
    p=argparse.ArgumentParser(description="Inspect or compare WAY contact masks without replaying drives")
    p.add_argument("--edition",choices=("steam","gog"),default="steam")
    p.add_argument("--scanner",type=Path,help="test_roam executable from the active build")
    p.add_argument("--data",type=Path,help="installation root, required with --scanner")
    p.add_argument("--region",help="limit printed rows to the two-letter region code")
    p.add_argument("--empty",action="store_true",help="only rows with zero support")
    p.add_argument("--limit",type=int,default=30)
    opts=p.parse_args()
    if bool(opts.data)!=bool(opts.scanner) or opts.limit<1:
        p.error("supply --data and --scanner together and a positive limit")
    if opts.region and "ENV."+opts.region.upper() not in REGIONS:
        p.error("unknown region")
    index=segment_index()
    base=ref.load(ref.EVIDENCE/"roam-reht2.json")["results"][opts.edition]["roam"]["survey"]["gaps"]
    current=base
    if opts.scanner:
        result=subprocess.run([opts.scanner.resolve(),"--survey",opts.data],capture_output=True,timeout=90)
        require(not result.returncode and not result.stderr,result.stderr[:300])
        current=extract_gaps(result.stdout.decode("ascii").splitlines())
    delta=list(changes(base,current))
    gains=sum(x[3] for x in delta)
    losses=sum(x[4] for x in delta)
    print(f"{opts.edition}: {len(index)-len(current)}/{len(index)} complete, "
          f"{len(current)} gaps, {sum(not any(v) for v in current.values())} empty, "
          f"{len(delta)} changed, +{gains} -{losses} samples")
    rows=delta if opts.scanner else ((k,v,v,0,0) for k,v in sorted(current.items()))
    shown=0
    for key,a,b,g,l in rows:
        if opts.region and not key.startswith("room_"+opts.region.lower()):
            continue
        if opts.empty and any(b):
            continue
        print(index[key],key,"/".join(map(str,a)),*(["->","/".join(map(str,b)),f"+{g}",f"-{l}"] if opts.scanner else []))
        shown+=1
        if shown==opts.limit:
            break
    return 1 if losses else 0


if __name__=="__main__":
    raise SystemExit(status())
