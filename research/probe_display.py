"""FON, video setup, rear views, ground detail and short rendering transitions."""
import json
import re
import struct
import subprocess as sp
from pathlib import Path
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from probe_depots import TARGETS, digest, fingerprint, ref, require
from probe_incidents import image

RUN="display-20261226"
ATOMIC=216
NAMES="1716339d47417f9345a0c24b93318836e7eec746dba527cf94b6eb393bad97a9"
CASES=("REF-84","REF-85","REF-86","REF-87","DATA-06","DATA-07","ART-08","ART-09","ART-10",
       "CAM-04","DETAIL-04","DETAIL-05","DETAIL-07","SHELL-13","SHELL-14","SHELL-15",
       "INPUT-14","SAVE-53","ART-13","ART-14","ART-15","ART-16","CAM-09","CAM-10",
       "HUD-42","FLOW-47","FLOW-48")
MODES={"sim":CASES}
FONTS=("MENU.FON","LARGE.FON","menublk.fon","matrix.fon","matrix1.fon","matrix2.fon","icon.fon")
SIZES=[[640,480],[800,600],[1024,768],[1600,1200]]
LIMITS=[2,4,8,2,4,16,32,2,60]
TEST="WAIT,DOWN,DOWN,ENTER,DOWN,DOWN,DOWN,DOWN,LEFT,ENTER,"


def verdict(case):
    return "match" if case.startswith("REF-") else "internal"


def fleet_program(program):
    return probe_program(program,"display")


def tools(program):
    return {"trip":program.with_name("reht2_trip"+program.suffix)}


def constants(root,ed):
    game,u,match,_,_,_=image(root/"king.exe",ed)
    delta=0 if ed=="steam" else 0x7d0
    start=0x112f77-delta
    match(start,"25 f0 01 00 00")
    sizes=[]
    for i in range(4):
        p=start+6+37*i
        match(p,"3d")
        require(u(p+1)==0x140-0x10*i,"video option")
        match(p+25,"68")
        match(p+30,"68")
        sizes.insert(0,[u(p+31),u(p+26)])
    lines=(root/"mess.txt").read_bytes().splitlines()
    shift=0 if ed=="steam" else 9
    for i,(w,h) in enumerate(sizes):
        require(f"{w}x{h}".encode() in lines[166+shift+i],"resolution text")
    require(b"1024x768" in lines[122+shift] and b"%d" in lines[125+shift],"video reset")
    memory=[]
    for at in (0x11301f,0x113044,0x113060,0x113091,0x1130b5,0x1130d3,0x1130f7,0x11311f):
        match(at-delta,"3d")
        memory.append(u(at-delta+1))
    match(0x113140-delta,"817c2414")
    memory.append(u(0x113144-delta))
    require(memory==[n*1048576 for n in LIMITS] and sizes==SIZES,"display constants")
    return dict(game=game,sizes=sizes,mib=LIMITS,fallback=sizes[2])


def font(path):
    b=path.read_bytes()
    w,h,bpp,d=struct.unpack_from("<HHBB",b,12)
    start=18+b[0]+(768 if bpp==8 else 0)
    cw,ch=w//16,h//16
    require(bpp in (8,16) and d in (0,32) and 1<=cw<=32 and 2<=ch<=32,"FON header")
    pixels=struct.unpack_from("<"+str(w*h)+("B" if bpp==8 else "H"),b,start)
    rows=[bytes(int(p!=0) for p in pixels[j:j+w]) for j in range(0,len(pixels),w)]
    if not d&32:
        rows.reverse()
    active=ink=advances=digits=0
    for i in range(256):
        x=i%16*cw
        y=i//16*ch
        rule=rows[y][x:x+cw]
        begin=len(rule)-len(rule.lstrip(b"\0"))
        advance=begin+len(rule[begin:])-len(rule[begin:].lstrip(b"\1"))+1
        advances+=(i+1)*advance+begin
        digits+=advance if 48<=i<=57 else 0
        for line in rows[y+1:y+ch]:
            count=sum(line[x:x+cw])
            active+=bool(count)
            ink+=count
    return [cw,ch-1,active,ink,advances,digits]


def heights(exe,root):
    output=sp.run([exe,"--sample",root],capture_output=True,timeout=30,check=True)
    stats={}
    grids=[]
    for line in output.stdout.decode("ascii").splitlines():
        name,*values=line.split()
        require(name in ("ENV","MTR") and name not in stats,"terrain branch")
        tile=[(root/name/f"terrain{i}.raw").read_bytes() for i in range(3)]
        words=[struct.unpack("<66049H",b) for b in tile]
        grid=[]
        for i in range(0,769,4):
            a,x=divmod(i,257)
            for j in range(0,769,4):
                b,y=divmod(j,257)
                region=2 if a+b!=2 else int((not a and y>=x) or (not b and x>=y))
                v=words[region][x*257+y]
                z=struct.unpack("<f",struct.pack("<f",424.9+100*v/65535))[0]
                grid.append(int(z*1000+.5))
        require(grid==list(map(int,values)),"height or orientation")
        stats[name]=[len(grid),min(grid),max(grid),fingerprint(grid)]
        grids.append(grid)
    require(len(grids)==2,"missing grid")
    stats["changed"]=sum(x!=y for x,y in zip(*grids))
    return stats


def scenes(program,tables,root,ed,source=None,accept=False):
    exe=tools(program)["trip"]

    def run(*options):
        p=sp.run([exe,"--headless","--data",root,"--visual-report",*map(str,options)],capture_output=True,timeout=40)
        require(not p.returncode,(options,p.stderr))
        return json.loads(p.stdout)

    def menu(commands,*options):
        return run("--menu-input",commands,*options)["display"]

    result={"source":constants(source or root,ed)}
    f=menu("WAIT,HOVER=50:245,HOVER=450:279,WAIT=650","--fonts")
    inputs=[font(root/name) for name in FONTS]
    require(f["fonts"]==inputs and f["tip"]==1,"font geometry or hitbox")
    result["fonts"]=inputs
    result["hints"]=[f["hint"],menu("WAIT,HOVER=50:245,HOVER=450:279,WAIT=649")["tip"],
                     menu("WAIT,HOVER=50:245,HOVER=450:279,WAIT=650,LEAVE")["tip"]]
    result["heights"]=heights(fleet_program(program),root)
    result["preview"]=[]
    for action in ("WAIT=9999","WAIT=9999,ENTER","WAIT=10000","ESC","UNAVAILABLE"):
        m=menu(TEST+action)
        result["preview"].append([m["mode"],m["preview"],*m["size"]])
    with TemporaryDirectory() as tmp:
        path=Path(tmp)/"video.rhti"
        command=TEST+"WAIT=9999,ENTER,DOWN,RIGHT,DOWN,RIGHT,DOWN,LEFT,DOWN,RIGHT,TAB,UP,UP,ENTER,ENTER"
        applied=run("--preferences",path,"--menu-input",command,"--lite","--quality",2,"--ticks",2)["display"]
        saved=path.read_bytes()
        restored=menu("WAIT","--preferences",path)
        require(path.read_bytes()==saved and applied["mirrors"]==1 and applied["size"]==restored["size"],"trip settings")
        result["saved"]=[len(saved),saved[4],*[restored[k] for k in ("mode","mirrors","range","effects","mib")]]
    # Use the same initial pose and drive input for every display preset.
    runs={}
    motion=set()
    for name,args in [("off",[0,0,1,0]),("sides",[2,3,1,2]),("low",[1,1,0,2]),("far",[1,2,3,0])]:
        if not accept and name in ("low","far"):
            continue
        mirrors,effects,detail,limit=args
        row=run("--lite","--world","--vehicle",21,"--quality",2,"--ticks",35,"--from","room_aa_000",
                "--mirrors",mirrors,"--effects",effects,"--detail",detail,"--texture-mib",limit)
        r=row["display"]
        require(row["ticks"]==35 and row["contacts"]==4 and row["world"]["heightfield"]==1,"valley drive")
        motion.add(tuple(round(row[k]*1000) for k in ("x","y","z","speed")))
        require(r["mib"]==limit and r["mirrors"]==mirrors and bool(r["rear_meshes"])==bool(mirrors),"rear view")
        a,b,count=r["textures"]
        if limit:
            require(b<a and b<=limit*1048576 and count>0,"texture budget")
        else:
            require(a==b and count==0,"texture recovery")
        require(r["particles"]==[0,0,2*(effects&1),0,0] and r["live"]==2*(effects&1),"fumes")
        require(r["reflections"]==(4 if effects&2 else 0) and
                (all(r["surfaces"]) if effects&2 else not any(r["surfaces"])),"surface pass")
        runs[name]=r
    require(len(motion)==1,"rendering changed the simulation")
    result["valley"]=runs
    result["motion"]=list(motion.pop())
    check(ed,result,accept)
    return result


def check(ed,d,accept):
    require(d["source"]==dict(game=ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"],
            sizes=SIZES,mib=LIMITS,fallback=SIZES[2]),"display reference")
    require(d["saved"]==[148,2,4,1,320,2,2],"saved display")
    require(d["preview"]==[[0,1,1600,1200],[4,0,1600,1200]]+[[3,0,1024,768]]*3,"timeout or rollback")
    require(isinstance(d.get("hints"),list) and d["hints"][1:]==[0,0] and ("ARROWS" if ed=="gog" else "СТРЕЛКАМИ") in d["hints"][0],"hint")
    require(set(d)=={"source","fonts","hints","heights","preview","saved","valley","motion"},"display sections")
    require(d["motion"]==[4269595,-5525283,451995,2295],"valley position")
    require(d["heights"]=={
        "ENV":[37249,431567,524508,"7af534a3f60ed72f20250e31d6237b789e2a76189e8976074b1e4b08eba27bd7"],
        "MTR":[37249,431567,524508,"671939cfaa71d255181c7f728691b0abf37b3111935a5ae38ed0ae476842609b"],
        "changed":705},"terrain branch")
    fonts={"steam":"b4a00150afa75a6575c35de6a8fe1439d0519305f2feb0b5c952bd808024f490",
           "gog":"a7d075b59a456aecc245e5796218f990d3ac515d7cad2d1f799b5290ca2194cd"}
    require(fingerprint(d["fonts"])==fonts[ed],"wrong font data")
    require(d["hints"][0]==("ВЫБРАТЬ РАЗМЕР СТРЕЛКАМИ И НАЖАТЬ ENTER ДЛЯ ПРОБЫ" if ed=="steam"
            else "CHOOSE RESOLUTION WITH ARROWS AND PRESS ENTER TO TEST"),"language")
    expected={"off":(210,0,0,0,0,0,[4,9,2624]),"sides":(210,2,2,127,4,2,[4,9,2624])}
    if accept:
        expected.update(low=(115,2,1,79,0,2,[4,5,2368]),far=(480,0,1,95,4,0,[12,16,7168]))
    require(isinstance(d.get("valley"),dict) and set(d["valley"])==set(expected),"missing display mode")
    for mode,(distance,mib,mirrors,rear,planes,live,ground) in expected.items():
        textures=[2209700,1226660,2] if mib else [2204580,2204580,0]
        require(d["valley"][mode]==dict(size=[640,360],mode=0,range=distance,mib=mib,textures=textures,
            mirrors=mirrors,rear_meshes=rear,reflections=planes,surfaces=[1,5,3] if planes else [0]*3,ground=ground,
            particles=[0,0,live,0,0],live=live),("rendering changed",ed,mode,d["valley"][mode]))


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong display cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"display binaries")
    require(data["display"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    for ed,result in data["results"].items():
        require(set(result)=={"display"},"unexpected scene")
        check(ed,result["display"],True)
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/display-reht2.md"
                        and r["original"]=="evidence/display-original.md" for r in rows),"stale display cells")
