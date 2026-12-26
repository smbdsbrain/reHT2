"""Independent byte checks for the native scene, material and vehicle pipeline."""
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
from compare_orders import TARGETS,digest,ref,require
from coverage_inventory import b3d,index

RUN="atlas-20261225"
ATOMIC=174
SCENARIOS=("DATA-01","DATA-02","DATA-03","DATA-04","DATA-05","DATA-10","ART-02","ART-03",
           "ART-05","ART-07","ART-11","FLEET-02","FLEET-04","FLEET-06","FLEET-10","CAM-01","CAM-07")
INVENTORY=ref.load(ref.EVIDENCE.parent/"inventory.json")
LIBRARIES={k.lower().replace(".","/"):v for k,v in INVENTORY["b3d"].items()}
PACKS={k:same for k,same in INVENTORY["packs"] if k.endswith((".res",".ovl"))}
TECH=INVENTORY["tech"]
EMPTY={("env/cf","room_cf11"),("menv/dr","room_dr_099"),("mtr/tr","room_tr_001"),("mtr/tr","room_tr_002")}


def inventory_cases():
    bodies={v[0] for v in TECH}
    cabs={v[4]+"Cab" for v in TECH[:39]}
    for scene,info in INVENTORY["b3d"].items():
        for i in range(info["materials"]):
            yield f"MAT.{scene}.{i:04}"
        for i,(name,tag,_) in enumerate(info["roots"]):
            if scene=="COMMON.TRUCKS" and name in bodies:
                yield f"TRUCK.{scene}.{i:04}"
            elif scene=="COMMON.CABINES" and name in cabs:
                yield f"CAB.{scene}.{i:04}"
            elif not scene.startswith("COMMON.") and tag==19:
                yield f"MAP3.{scene}.{i:04}"
    for path in PACKS:
        yield "PACK."+path.upper().replace("/",".")
    for slot in range(len(TECH)):
        yield f"TECH.{slot:02}"


CASES=SCENARIOS+tuple(inventory_cases())
NET={k for k in CASES if k.split(".")[1:2] in (["MENV"],["MTB"],["MTR"])}
MODES={"sim":tuple(k for k in CASES if k not in NET),"network":tuple(sorted(NET))}


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"atlas")


def verdict(case):
    return "internal"


def checksum(value):
    return hashlib.sha256(json.dumps(value,separators=(",",":"),sort_keys=True).encode()).hexdigest()


def read_res(raw):
    pos=0
    def token():
        nonlocal pos
        start=pos
        pos=raw.index(b"\0",pos)+1
        return raw[start:pos-1].decode("cp1251","replace")
    blocks={}
    while pos<len(raw):
        kind,count=token().split()
        require(kind not in blocks,kind)
        items=blocks[kind]=[]
        for _ in range(int(count)):
            value=token()
            if kind.endswith("FILES"):
                size,=struct.unpack_from("<I",raw,pos)
                items.append((value,pos+4,size))
                pos+=4+size
            else:
                items.append(value)
    require(pos==len(raw),"RES size")
    return blocks


def overlay(raw,sections):
    files={s.split()[0].lower().replace("\\","/") for k,lst in sections.items() if k.endswith("FILES")
           for s,_,_ in lst}
    clusters={}
    groups=[]
    for block in re.split(r"(?im)^\s*end\s*$",raw.decode("cp1251","replace")):
        lines=[s.strip().lower().replace("\\","/") for s in block.splitlines() if s.strip()]
        if not lines:
            continue
        first,*members=lines
        if first=="overlay":
            groups.extend(members)
        else:
            label,name=first.split()
            require(label=="cluster" and name not in clusters and members and set(members)<=files,name)
            clusters[name]=members
    require(set(groups)<=clusters.keys() and clusters,"OVL membership")
    return [len(clusters),sum(map(len,clusters.values())),sum(s.strip().lower()==b"overlay" for s in raw.splitlines())]


def sample(raw,record):
    # LOAD uses top-down indexed BGR, world images use 16-bit PFRM masks.
    name,p,n=record
    w,h,bpp,origin=struct.unpack_from("<HHBB",raw,p+12)
    if bpp==8:
        colors,depth=struct.unpack_from("<HB",raw,p+5)
        require(depth in (24,32) and origin==32 and raw[p:p+3]==b"\0\x01\x01",name)
        stride=depth//8
        table=p+18
        base=table+stride*colors
        require(base+w*h==p+n,name)
        pixels=[]
        for i in (0,w*h//2,w*h-1):
            entry=raw[base+i]
            require(entry<colors,name)
            j=table+stride*entry
            rgba=raw[j:j+3][::-1]+(raw[j+3:j+4] if stride==4 else b"\xff")
            pixels.append(int.from_bytes(rgba,"big"))
        return [w,h,0,*pixels],0
    start=p+30
    last=start+2*w*h
    require(raw[p:p+3]==b"\x0c\0\x02" and bpp==16 and origin==32 and last<=p+n,name)
    pos=raw.rindex(b"PFRM",last,p+n)
    masks=struct.unpack_from("<4I",raw,pos+8)
    bump=not any(masks)
    if bump:
        masks=struct.unpack_from("<3I",raw,pos+24)+(0,)
        require(masks==(65280,255,0,0),name)
    pixels=[]
    for i in (0,w*h//2,w*h-1):
        value,=struct.unpack_from("<H",raw,start+2*i)
        pix=bytes(255 if not mask else (255*(mask&value)+mask//2)//mask for mask in masks)
        pixels.append(int.from_bytes(pix,"big"))
    blend=0
    if masks[3]:
        # A masked black texel is handled separately by the material.
        alpha=set(raw[start+1:last:2])
        if masks[3]==0xf000:
            alpha={j>>4 for j in alpha}
            blend=2 if alpha-{0,15} else int(0 in alpha)
        else:
            require(masks[3]==0x8000,name)
            blend=int(min(alpha)<128)
    return [w,h,int(bump),*pixels],blend


def material(i,text,uses,images,colors):
    name,kind,ref_id,*_=text.split()
    j=int(ref_id)-1
    require(j>=0,name)
    if kind=="col":
        whole,frac=colors[j].split(".")
        c=(int(whole+frac)*255+500)//1000
        return [i,uses[i],1,1,0,0,*([c*0x01010100+255]*3)]
    require(kind in ("tex","ttx"),name)
    (w,h,_,*values),blend=images[j]
    if kind=="ttx":
        values=[x if x>>8 else 0 for x in values]
        blend=max(blend,1)
    return [i,uses[i],w,h,blend,int("notile" not in text),*values]


def quality(key,q):
    return key+(str(q) if q else "")


def archive(files,key,q,names,uses):
    base=quality(key,q)
    raw=files[base+".res"].read_bytes()
    blocks=read_res(raw)
    plan=[0,0,0]
    if base+".ovl" in PACKS:
        plan=overlay(files[base+".ovl"].read_bytes(),blocks)
    sizes=[len(blocks.get(kind,())) for kind in ("MATERIALS","TEXTUREFILES","MASKFILES","COLORS","SOUNDFILES")]
    require(sizes[0]==len(names),base)
    images=[sample(raw,record) for record in blocks["TEXTUREFILES"]]
    mats=blocks.get("MATERIALS",[])
    require([m.split()[0] for m in mats]==names,(base,"B3D slot names"))
    slots=[material(i,row,uses,images,blocks["COLORS"]) for i,row in enumerate(mats)]
    return dict(P=[sizes+plan],T=[img for img,_ in images],M=slots)


def scene(path,key):
    info=LIBRARIES[key]
    uses=[0]*info["materials"]
    records,count=b3d(path,uses)
    require(count==len(uses) and [(name,t) for d,name,t,_ in records if not d]==
            [(name,t) for name,t,_ in info["roots"]],key)
    with path.open("rb") as f:
        f.seek(28)
        names=[f.read(32).split(b"\0")[0].decode("cp1251","replace") for _ in range(count)]
    totals=[len(records),len(info["roots"]),sum(uses),sum(t==18 for _,_,t,_ in records),
            {"env/cf":28,"env/dq":2}.get(key,0)]
    return totals,names,uses


def native_rows(lines):
    trees={}
    data={}
    for line in lines:
        tag,*values=line.split()
        if tag=="B":
            name,*fields=values
            require(name not in trees,name)
            trees[name]=list(map(int,fields))
            continue
        if tag=="P":
            key,q,*values=values
            i=(key,int(q))
            require(i not in data,i)
            group=data[i]={t:[] for t in "PTMVCRA"}
        group[tag].append(list(map(int,values)))
    return trees,data


SOURCE=ref.EVIDENCE/"atlas-original.json"
MENU=("load","common/esc15","common/esc16","common/ind15","common/ind16")
PROFILES=[(k,q) for k in LIBRARIES for q in range(4 if k=="common/trucks" else 3)]+[(k,0) for k in MENU]


def keys():
    return sorted(set(PACKS)|{k+".b3d" for k in LIBRARIES}|{"vehicle.tech"})


def pack_summary(data):
    require(len(data["P"])==1,"one header per package")
    counts=data["P"][0]
    require(len(counts)==8 and counts[:2]==[len(data["M"]),len(data["T"])],"package counts")
    return [counts,checksum(data["T"]),checksum(data["M"])]


def asset_reference(root):
    # This path does not run an engine executable or consume its output.
    files=index(root)
    raw=files["vehicle.tech"].read_bytes()
    require(struct.unpack_from("<II",raw,21)==(2416,len(TECH)),"TECH count")
    for slot,vehicle in enumerate(TECH):
        i=57+2416*slot
        body=raw[i+2342:i+2374].split(b"\0")[0].decode("ascii")
        prefix=raw[i+2322:i+2342].split(b"\0")[0].decode("ascii")
        require(body==vehicle[0] and prefix==vehicle[4],(slot,body,prefix))
    passes=Counter()
    trees={}
    packs={}
    for key,q in PROFILES:
        if not q:
            if key in LIBRARIES:
                trees[key],names,uses=scene(files[key+".b3d"],key)
            else:
                names=uses=[]
        data=archive(files,key,q,names,uses)
        passes.update(m[4] for m in data["M"])
        packs[quality(key,q)]=pack_summary(data)
    hashes={k:digest(files[k]) for k in keys()}
    return dict(trees=trees,packs=packs,files=hashes,passes=[passes[1],passes[2]])


def verify_pair(a,b):
    require(a["trees"]==b["trees"] and set(a["trees"])==set(LIBRARIES),"tree drift")
    require(set(a["files"])==set(b["files"])==set(keys()),"source coverage")
    require(set(a["packs"])==set(b["packs"])=={quality(k,q) for k,q in PROFILES},"quality coverage")
    for key in keys():
        require((a["files"][key]==b["files"][key])==PACKS.get(key,True),(key,"edition delta"))
    require(sum(v[0][1] for v in a["packs"].values())==12229,"texture inventory")
    require(sum(v[0][0] for v in a["packs"].values())==17101,"material inventory")


def drive_all(program,roots,jobs):
    from concurrent.futures import ThreadPoolExecutor
    require(1<=jobs<=8,"use 1 to 8 workers")
    def check(n):
        ed,slot=n
        p=subprocess.run([program,"--data",roots[ed],"--headless","--vehicle",str(slot),
                          "--quality","2","--mute"],capture_output=True,timeout=25)
        require(not p.returncode and not p.stderr,(ed,slot,p.stderr[:120]))
        result=json.loads(p.stdout)
        row=result["visual"]
        require(row["root"]==TECH[slot][0] and row["cab"]==TECH[slot][4]+"Cab" and
                row["wheels"] in (4,6,8) and result["slot"]==slot and result["ticks"]==1760 and
                result["frames"]==30 and result["crossings"]==1 and result["contacts"]==4,
                (ed,slot,"trip binding"))
        return row
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        appearances={ed:list(pool.map(check,[(ed,i) for i in range(39)])) for ed in roots}
    require(appearances["steam"]==appearances["gog"],"vehicle binding drift")
    print("78 powered trip bindings OK",checksum(appearances["steam"]))


def reference():
    import argparse
    from compare_orders import ARCHIVE
    p=argparse.ArgumentParser(description="Rebuild independent B3D, TECH, RES and OVL fingerprints")
    for edition in ("steam","gog"):
        p.add_argument("--"+edition,type=Path,default=ARCHIVE/edition/"lab13/game")
    p.add_argument("--write",action="store_true",help="replace the reviewed data reference")
    p.add_argument("--drive",type=Path,help="check all powered models with this reht2_trip executable")
    p.add_argument("--jobs",type=int,default=2)
    args=p.parse_args()
    if args.drive:
        require(not args.write,"driving cannot update the reference")
        drive_all(args.drive,dict(steam=args.steam,gog=args.gog),args.jobs)
        return
    pair={ed:asset_reference(getattr(args,ed)) for ed in ("steam","gog")}
    a,b=pair["steam"],pair["gog"]
    verify_pair(a,b)
    if args.write:
        SOURCE.write_bytes((json.dumps(pair,indent=1,sort_keys=True)+"\n").encode())
    else:
        require(ref.load(SOURCE)==pair,"external assets changed")
    print("verified two editions",len(a["trees"]),"trees",len(a["packs"]),"packages",
          sum(v!=b["packs"][k] for k,v in a["packs"].items()),"different package summaries")


def model_index(key):
    return {name:i for i,(name,tag,_) in enumerate(LIBRARIES[key]["roots"]) if name and tag!=24}


def check_drives(rows):
    trucks=model_index("common/trucks")
    cabins=model_index("common/cabines")
    require(len(rows)==39 and sorted(row[0] for row in rows)==list(range(39)),"powered slots")
    for row in rows:
        slot,body,cab,total,inside,off,brake,reverse,both,lit,stop,tail,all_on,seat=row
        entry=TECH[slot]
        require((body,cab)==(trucks[entry[0]],cabins[entry[4]+"Cab"]),(slot,"TECH -> B3D"))
        require(inside>=seat>0 and total>=max(all_on,both,tail) and
                off>0 and min(brake,reverse,lit)>off and
                both==brake+reverse-off and tail==lit+reverse-off and all_on==stop+reverse-off,
                (slot,"light combinations",row))


def geometry(key,q,group):
    require(not group["A"] or (key,q)==("common/cabines",2),"misplaced driving rows")
    if key=="common/trucks":
        tag="V"
        wanted={i:v[0] for i,v in enumerate(TECH)}
    elif key=="common/cabines":
        tag="C"
        wanted={i:n for n,i in model_index(key).items() if n.endswith("Cab")}
    else:
        tag="R"
        roots=LIBRARIES[key]["roots"] if key in LIBRARIES and key!="common/common" else ()
        wanted={i:n for i,(n,t,_) in enumerate(roots) if t==19}
    rows=group[tag]
    require(sum(len(group[t]) for t in "VCR")==len(rows)==len(wanted) and
            {r[0] for r in rows}==set(wanted),(key,q,"root coverage"))
    for row in rows:
        slot,faces,mats,local,shared,missing,wheels,switches,*bounds=row
        name=wanted[slot]
        require(missing==0,(key,q,slot,"unresolved"))
        if (key,name) in EMPTY:
            require(not any(row[1:]) and LIBRARIES[key]["roots"][slot][2]==1,name)
            continue
        require(faces>=mats>0 and min(local,shared,wheels,switches)>=0,(key,q,name))
        if tag=="V":
            require(wheels in (4,6,8) and len(bounds)==6 and
                    all(100<bounds[i+3]-bounds[i]<50000 for i in range(3)),(slot,wheels,bounds))
        else:
            require(not bounds,name)
    sums=[sum(r[i] for r in rows) for i in range(1,8)]
    return [tag,len(rows),sum(not r[1] for r in rows),*sums,checksum(rows)]


def reduce_rows(trees,groups,expected):
    require(trees==expected["trees"] and set(groups)==set(PROFILES),"B3D records or package list")
    models={}
    outputs={}
    stats=Counter()
    for (key,q),data in groups.items():
        name=quality(key,q)
        summary=pack_summary(data)
        require(summary==expected["packs"][name],(name,"RES, OVL or RGBA mismatch"))
        outputs[name]=summary
        if key in LIBRARIES:
            models[name]=geometry(key,q,data)
            if not q:
                stats["unused"]+=sum(row[1]==0 for row in data["M"])
                stats["direct"]+=sum(row[1]>0 for row in data["M"])
        else:
            require(not any(data[tag] for tag in "VCRA"),"menu geometry")
        stats["bump"]+=sum(row[2] for row in data["T"])
        stats.update(("opaque","cutout","blend")[row[4]] for row in data["M"])
    drives=groups["common/cabines",2]["A"]
    check_drives(drives)
    return dict(trees=checksum(trees),materials=checksum(outputs),models=models,stats=dict(stats),drives=drives)


def tools(program):
    return {k:program.with_name("reht2_"+k+program.suffix) for k in ("view","trip")}


def commands(program,root):
    def invoke(tool,*args,ok=True):
        p=subprocess.run([tools(program)[tool],"--data",root,"--headless",*args],capture_output=True,timeout=20)
        if ok:
            require(p.returncode==0 and not p.stderr,(tool,args,p.stderr[:200]))
            return json.loads(p.stdout)
        require(p.returncode!=0 and not p.stdout and b"cabin unavailable" in p.stderr,args)
    invoke("view","--vehicle","41","--interior",ok=False)
    results={}
    for key,argv in (("district",("--scene","env/af","--root","room_af_020","--quality","1")),
                     ("trailer",("--vehicle","39")),("cab",("--vehicle","0","--interior")),
                     ("damaged",("--vehicle","21","--level","1","--quality","3","--damage","2","--night"))):
        s=invoke("view",*argv)
        require(s["profile"]=="visual-v1" and not s["unresolved"] and s["triangles"]>=s["materials"]>0,key)
        results[key]=[s[k] for k in ("root","quality","level","damage","night","triangles","materials","batches")]
    t=invoke("trip","--vehicle","21","--quality","2","--weather","--sky","wiper@1")
    require(t["weather"]["wiping"] and t["hz"]==120,"cockpit weather")
    results["trip"]=[t[k] for k in ("slot","crossings","frames","ticks","visual")]
    return results


def scenes(program,tables,root,ed,source=None,accept=True):
    root=source or root
    expected=ref.load(SOURCE)[ed]
    files=index(root)
    if accept:
        for key in keys():
            require(digest(files[key])==expected["files"][key],(ed,"wrong asset",key))
    p=subprocess.run([fleet_program(program),"--scan",root],capture_output=True,timeout=75)
    require(not p.returncode and not p.stderr,(ed,p.stderr[:200]))
    result=reduce_rows(*native_rows(p.stdout.decode("ascii").splitlines()),expected)
    result.update(game=digest(root/"king.exe"),tech=digest(files["vehicle.tech"]),
                  assets=checksum(expected["files"]),cli=commands(program,root))
    check_result(result,expected)
    return result


def check_result(result,expected):
    require(result["assets"]==checksum(expected["files"]) and result["tech"]==expected["files"]["vehicle.tech"]
            and result["trees"]==checksum(expected["trees"]) and result["materials"]==checksum(expected["packs"]),
            "wrong asset set or decoded samples")
    require(result["stats"]==dict(unused=2596,direct=2861,bump=75,opaque=12532,
                                   cutout=expected["passes"][0],blend=expected["passes"][1]),"material counts")
    check_drives(result["drives"])
    # These are native regressions. None of the frame counts below are original game captures.
    require(checksum(result["models"])=="bf408ec47fbeeb93bf7e5efbb259ea68c530b3992dca62118f2a3bb23f6d62b9"
            and checksum(result["drives"])=="6e36e87b6d92c088ce56695839fa0bcde7870e972fa654af7ef340625340cb35",
            "model, wheel or visibility drift")
    cli=result["cli"]
    require(cli["district"]==["room_af_020",1,0,0,0,572,17,17] and
            cli["trailer"]==["STrailerM",0,0,0,0,534,9,29] and cli["cab"]==["GazelCab",0,0,0,0,164,38,41] and
            cli["damaged"]==["ZilR",3,1,2,1,861,19,42] and cli["trip"]==[21,1,30,1760,
            dict(root="ZilR",cab="ZilCab",quality=2,level=0,damage=0,body_faces=1604,cab_faces=185,wheels=6)],
            "viewer or driving commands")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"overlay.forward","wire.extreme","wire.strict","tree.world","tree.cycle","tree.namespace","switch.clip",
             "mount.wheel7","texture.duv","drive.spin","drive.blade","lights.all"}<=set(data["cases"]),"atlas cases")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"view","trip"},"missing viewer")
        hashes.extend(group.values())
    require(len(set(hashes))==12 and all(re.fullmatch("[0-9a-f]{64}",v) for v in hashes),"binaries")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    require(data["atlas"]==prior["firm"],"batch catalogue")
    original=ref.load(SOURCE)
    verify_pair(original["steam"],original["gog"])
    for ed,result in data["results"].items():
        s=result["atlas"]
        require(all(s[k]==prior["results"][ed]["firm"][k] for k in ("game","tech")),"wrong edition")
        check_result(s,original[ed])
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/atlas-reht2.md"
                        and r["original"]=="evidence/atlas-original.md" for r in rows),"stale atlas cells")


if __name__=="__main__":
    reference()
