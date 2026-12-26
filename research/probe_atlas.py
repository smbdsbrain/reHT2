"""Independent WAY landmarks, fall switch geometry, pager strings and event census."""
from collections import Counter,defaultdict
import re
import struct
from compare_orders import digest,ref,require
from coverage_inventory import b3d,chunks
from probe_incidents import image
from probe_roadworks import CONTROL,ORDER,mm,rules
from probe_traffic_targets import catalogue

FALLS=dict(zip((1,2,3,4,5,6,7,8,15,16,17),
               ("ab1","ab2","ab3","abda1","abda2","ac1","ac2","ac3","da1","da2","da3")))
SLIDES=tuple(FALLS)
LANDMARKS=("mapBenzo_","mapSto_","mapPark_","map_town_","mapNumBenzo_","mapNameStore_",
           "node_store_","map_gasholder_")


def roads(env):
    nodes,_,_=catalogue(env)
    points=[]
    counts=[0]*len(LANDMARKS)
    positions=[]
    anchors={}
    for i,(_,_,name,p) in enumerate(nodes):
        if name.startswith("debris_"):
            anchors[name[7:]]=p
        for kind,prefix in enumerate(LANDMARKS):
            if name.startswith(prefix):
                points.append([i,kind,name,mm(p)])
                positions.append(p)
                counts[kind]+=1
                break
    links=defaultdict(list)
    index=0
    for path in sorted(env.iterdir(),key=lambda f:f.name.lower()):
        if path.suffix.lower()!=".way":
            continue
        tree=dict(chunks(path.read_bytes()))["WTWR"]
        for _,room in chunks(dict(chunks(tree))["GDAT"]):
            for tag,data in chunks(room):
                if tag!="RSEG":
                    continue
                seg=dict(chunks(data))
                flags,_,_=struct.unpack("<IdI",seg["ATTR"])
                pts=list(struct.iter_unpack("<3d",seg["VDAT"][4:]))
                positions.extend(pts)
                links[frozenset((pts[0],pts[-1]))].append((index,flags))
                index+=1
    bounds=[mm(f(axis) for axis in zip(*positions)) for f in (min,max)]
    gates=[]
    for site,key in FALLS.items():
        pair=frozenset(anchors[key+str(n)] for n in (0,1))
        choices=links[pair]
        require(len(pair)==2 and len(choices)==1,(key,"ambiguous span"))
        link,flags=choices[0]
        require(bool(flags&64)==(site!=6),(key,"closed bit"))
        gates.append(dict(site=site,link=link,flags=flags))
    require(counts==[34,22,17,26,8,16,58,2] and index==2259,"map inventory")
    return points,counts,bounds,gates


def surfaces(env,gates):
    keys={"refer_Fall"+FALLS[g["site"]].upper()+"Key":g for g in gates}
    for g in gates:
        g["frames"]=[dict(rock=0,road=0,signs_mm=[]) for _ in range(2)]
    polygons=Counter()
    for path in env.iterdir():
        if path.suffix.lower()!=".b3d" or path.stem.lower() not in ("ab","ac","da"):
            continue
        tree,_=b3d(path)
        raw=path.read_bytes()
        spaces={name:mm(struct.unpack_from("<3f",raw,p+76)) for _,name,t,p in tree if t==24}
        def word(offset):
            return struct.unpack_from("<I",raw,offset)[0]
        for j,(depth,name,kind,at) in enumerate(tree):
            if kind!=21 or name not in keys:
                continue
            require(word(at+56)==2,name)
            frame=0
            signs=set()
            for level,_,tag,p in tree[j+1:]:
                if level<=depth:
                    break
                # Only delimiters on direct children belong to this switch.
                if level==depth+1 and word(p-4)==444:
                    frame+=1
                require(frame<2,name)
                out=keys[name]["frames"][frame]
                if tag==18:
                    space=raw[p+56:p+88].split(b"\0")[0].decode("ascii")
                    if space not in signs:
                        signs.add(space)
                        out["signs_mm"].append(spaces[space])
                elif tag==23:
                    surface,material,extra,size=struct.unpack_from("<4I",raw,p+40)
                    require(surface in (0,1) and not extra and material in (0,1,10),(path,p))
                    cursor=p+56
                    for _ in range(size):
                        n=word(cursor)
                        require(n in (3,4),name)
                        polygons[n]+=1
                        out["road" if surface else "rock"]+=n-2
                        cursor+=4+12*n
                    require(word(cursor)==555,name)
    require(polygons=={3:1584,4:64},("fall surfaces",polygons))
    for g in gates:
        for f in g["frames"]:
            f["signs_mm"].sort()
            require(f["rock"]>0 and bool(f["road"])==(6<=g["site"]<=8),g)


def switches(root,ed):
    game=root/"king.exe"
    baseline=ref.load(CONTROL)["editions"][ed]
    require(rules(game,ed)==baseline["rules"],"roadworks source changed")
    _,_,match,_,_,call=image(game,ed)
    activate=baseline["rules"]["activation"]
    switch=call(activate+32)
    require(switch==call(activate+55),"activation and reset diverge")
    refresh=call(activate+75)
    match(switch+164,"885e1c")
    match(switch+199,"6a40 51 e8")
    match(switch+240,"a880 7505 24bf 894208")
    match(refresh,"5633f656 e8")
    match(refresh+9,"83c404 46 83fe02 7cf1")
    counts=baseline["saves"]["counts"]
    require(sum(counts.values())==baseline["saves"]["frames"],"event census")
    observed={ORDER[i-1]:counts[str(i)] for i in SLIDES if str(i) in counts}
    return dict(observed=observed,switch=switch,refresh=refresh,source=digest(CONTROL))


def templates(file):
    text=file.read_text("utf-8-sig").strip()
    require(text.startswith("(") and text.endswith(")"),"message catalogue")
    rows=[]
    for line in text[1:-1].splitlines():
        if not line.strip():
            continue
        m=re.fullmatch(r'\s*\(\s*([A-Za-z0-9_]+)\s*\.\s*"([^"]*)"\s*\)\s*',line)
        require(m is not None,"message syntax")
        rows.append((m[1],m[2].replace("\\n","\n")))
    names={key for key, in ref.load(ref.EVIDENCE.parent/"inventory.json")["kb"]["messages"]}
    require(len(rows)==len(names) and {k for k,_ in rows}==names,"message inventory")
    return rows
