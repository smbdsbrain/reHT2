"""Equipment, fire and concealed cargo. No original game process is launched."""
import json
import math
from pathlib import Path
import re
import struct
import subprocess

from compare_radio import fingerprint
from compare_race import TARGETS,digest,ref,require
from probe_incidents import image

RUN="devices-20261225"
ATOMIC=136
CASES=("SERVICE-10","SERVICE-12","SERVICE-13","SERVICE-14","SERVICE-15","SERVICE-17",
       "HIT-07","HIT-08","HIT-09","HUD-11","HUD-17","HUD-19","ORDER-22","INPUT-02")
MODES={"sim":CASES}


def rules(root,ed):
    known,u,match,_,real,_=image(root/"king.exe",ed)
    cab,opt,car,hud,road,post=(0,)*6 if ed=="steam" else (-0x780,-0x8d0,-0x8f0,-0x930,48,-0xa0)
    # Operand offsets apply only to the two images identified by image().
    fire=[(0x149d99,"d81d",60.),(0x149def,"d81d",5.),(0x14e461,"d81d",10.),
          (0x14e49a,"d81d",5.),(0x14e4d8,"d835",60.),(0x14e525,"dc0d",.2),
          (0x14e554,"dc1d",5.),(0x14e5d7,"dc25",.25)]
    for p,op,value in fire:
        match(p+car,op)
        require(real(p+car+2,"<f" if op.startswith("d8") else "<d")==value,"fire threshold")
    scalars=[(0x143bdd+opt,"f",4000.),(0x138402+opt,"f",-3.),(0x16790e+car,"f",40.),
             (0x1679d0+car,"d",.03),(0x1679dd+car,"d",.3),(0x1012a3+cab,"d",.36),
             (0x101308+cab,"d",1.0001),(0x10139a+cab,"d",1.75),(0xce3a8+road,"f",1.),
             (0x171881+hud,"d",3.6),(0xd1576+post,"d",50.),(0x174e50+hud,"d",.99),
             (0x175f85+hud,"d",76.),(0x176135+hud,"f",76.)]
    for p,fmt,value in scalars:
        require(real(p,"<"+fmt)==value,f"equipment constant {p}")
    direct=[(0x1437da+opt,0x3e99999a),(0x143894+opt,0x40800000),(0x143899+opt,0x40800000),
            (0x143bb2+opt,21348),(0x1494fa+car,21400),(0x154be5+car,21204),
            (0xee247+cab,0x3c360b61),(0xee257+cab,0x3c888889)]
    for p,bits in direct:
        require(u(p)==bits,f"equipment operand {p}")
    match(0x143883+opt,"8db5705300005757578bce")
    match(0xce394+road,"8b84249002000083c40885c0740e")
    match(0x171812+hud,"8b84248804000083c4083bc60f85")
    return dict(binary=known,operands=len(fire)+len(scalars)+len(direct),branches=3)


def merchandise(path):
    # Read the decoded table independently of the C++ tokenizer.
    pattern=r'\(\s*(\w+)\s+\w+\s+([\d.]+)\s+([\d.]+)\s*\(\s*[\d.]+\s+([\d.]+(?:#e[+-]?\d+)?)\s+([\d.]+)\s*\(([^()]*)\)\s*[\d.]*\s*\)\s*([\d.]+)'
    items=[]
    for name,kg,m3,value,price,flags,resist in re.findall(pattern,path.read_text(encoding="cp1251")):
        tags=flags.split()
        items.append(dict(key=name,kg=float(kg),m3=float(m3),value=float(value.replace('#','')),price=float(price),
                          truck="trucks" in tags,illegal="illegal" in tags,fuel="fuel" in tags,resist=float(resist)))
    require(len(items)==107 and items[26]["key"]=="AUTO_MECCANO","merchandise order")
    return items


def fleet(exe,root,path):
    tech=(root/"vehicle.tech").read_bytes()
    products=merchandise(path)
    bound,end,motors,slots=struct.unpack_from("<4I",tech,33)
    require((bound,end,motors,slots)==(17,26,39,43),"unexpected TECH groups")
    result=subprocess.run([exe,"--fleet",root,path],capture_output=True,timeout=12)
    require(result.returncode==0,("fleet failure",result.stderr[-300:]))
    rows=iter(result.stdout.splitlines())
    covered=[]
    def read(kind,*expected):
        fields=next(rows).split()
        actual=list(map(int,fields[1:]))
        require(fields[0]==kind and actual[:len(expected)]==list(expected),(actual,expected))
        covered.append(actual)
        return actual[len(expected):]
    allowed=masked=mass=0
    for slot in range(slots):
        pos=57+2416*slot
        weight=struct.unpack_from("<f",tech,pos+96)[0]
        if slot<motors:
            for mask in (0,335896):
                require(not read(b"D",slot,mask,3 if mask else 1+int(weight>=4000),
                                 2 if mask else 0,int(not mask),4 if mask else 2,3 if mask else 0,
                                 round((1-601/7200)*1e9),round((1-.2*601/7200)*1e9),69),"device columns")
        kg,_,height,floor=struct.unpack_from("<4f",tech,pos+272)
        volume=height*floor
        def terms(p):
            by_weight=kg/p["kg"]
            by_space=volume/p["m3"]
            q=.85*min(by_weight,by_space)
            cost=10*math.sqrt(p["value"]*q)
            rate=3*(1500*(.115 if p["truck"] else .04)+(1.2-p["price"])*cost/10)
            return by_weight<=by_space,q,cost,rate
        for index,p in enumerate(products):
            ok=(slot<end and (slot>=bound)==p["truck"] and kg>0 and volume>0 and not p["illegal"] and not p["fuel"])
            tail=read(b"P",slot,index,int(ok))
            if not ok:
                require(not tail,"denied shipment")
                continue
            allowed+=1
            by_weight,q,cost,rate=terms(p)
            mass+=int(by_weight)
            expected=[by_weight,p["kg"]*q*1000,p["m3"]*q*1000,rate*1000]
            for dv in (15,4.5):
                loss=(1-p["resist"])*dv*.02
                if loss<.01:
                    loss=0
                expected.extend([(1-loss)*1e9,(1.5*rate-cost*loss)*1000])
            group=[i for i,t in enumerate(products) if t["illegal"] and not t["fuel"] and t["truck"]==p["truck"]]
            hidden=group[slot%len(group)]
            masked+=int(hidden!=index)
            expected.extend([index,hidden,terms(products[hidden])[3]*1000])
            require(len(tail)==11 and all(abs(x-y)<=.50001 for x,y in zip(tail,expected)),
                    ("shipment",slot,index,tail,expected))
    require(next(rows,None) is None,"trailing fleet rows")
    return dict(pairs=slots*len(products),vehicles=motors,panels=motors*2,allowed=allowed,
                disguised=masked,by_mass=mass,by_space=allowed-mass,output=fingerprint(covered))


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"devices")


def scenes(program,tables,root,ed,source=None):
    runner=fleet_program(program)
    path=tables/"merchandise.txt"
    facts=rules(source or root,ed)
    combos=fleet(runner,root,path)
    base=[program,"--data",root,"--goods",path,"--offer","AUTO_MECCANO","21","--solo","--hud"]
    def play(args,commands=b""):
        p=subprocess.run([*base,*map(str,args)],input=commands,capture_output=True,timeout=12)
        require(p.returncode==3 and not p.stderr,(ed,args,p.returncode,p.stderr[-240:]))
        lines=[json.loads(line) for line in p.stdout.splitlines()]
        require(lines[-1]["events"][-1][1]=="forfeited" and lines[-1]["cargo_id"]==26,"wrong stop")
        return lines
    signals=[]
    commands=(b"Num+\n118 Release Centre\n1 Release Centre\nHorn On\n1 Release Centre\n"
              b"Horn Off\n119 Release Centre\nNum-\n")
    for mask,progress,roll,secret in [(425984,250001,2,True),(262144,250001,2,False),
                                     (32768,250000,2,False),(32768,250001,1,False)]:
        rows=play(["--equipment",mask,"--player","--cargo-risk",progress,roll,0],commands)
        require([r["tick"] for r in rows]==[0,1,119,120,120,121,121,240,241],"input timing")
        panel=[r["hud"] for r in rows]
        require([p["devices"]["scanner"] for p in panel]==[secret]*8+[False],"scanner")
        codes=[p["order"]["cargo_id"] for p in panel[1:8]]
        require(codes==[26,26]+[30 if secret else 26]*4+[26],"cargo label")
        horn=[p["devices"]["horn"] for p in panel]
        require(horn==[0]*4+[3 if mask&262144 else 2]*2+[0]*3,"held horn")
        gps=[p.get("gps") for p in panel]
        if mask&131072:
            require(not gps[0] and not gps[-1] and gps[1]==gps[7] and gps[1]["remaining_mm"]==17353889,
                    "navigator visibility")
            require(abs(math.hypot(gps[1]["forward_ppm"],gps[1]["left_ppm"])-1e6)<1,"bearing")
        else:
            require(not any(gps),"navigator without equipment")
        signals.append([mask,codes,horn,gps[1],rows[-1]["maximum"],rows[-1]["transaction_micro"]])
    require(signals[0][-2:]==signals[1][-2:]!=signals[2][-2:]==signals[3][-2:],"payment changed with scanner")
    incidents=[]
    for mask,end,fire,charges,counts in [(65536,603,2,4,600),(65536,604,4,3,601),
                                         (65536,1204,4,3,601),(65536,1205,0,3,601),(0,604,2,0,601)]:
        last=play(["--pilot","--equipment",mask,"--water","--fire-at",2,"--event",f"cancel@{end}"])[-1]
        p=last["hud"]["devices"]
        require([p["fire"],p["charges"],p["engine_ppb"]]==[fire,charges,round((1-counts/7200)*1e9)],
                ("fire step",end,p))
        require([2,"fire"] in last["events"] and (([603,"suppressed"] in last["events"])==(charges==3))
                and p["bars"][2]==69 and p["engine_warning"] and p["repair"][0]==counts*5000//7200,
                ("suppression",last["events"],p))
        incidents.append([end,p["fire"],p["charges"],p["engine_ppb"],p["repair"][0]])
    return dict(source=facts,tech=digest(root/"vehicle.tech"),fleet=combos,controls=signals,fire=incidents)


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==TARGETS and len(set(data["programs"].values()))==3
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC,"device builds")
    require(set(data["fleet_programs"])==TARGETS and len(set(data["fleet_programs"].values()))==3,"fleet builds")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values(),data["devices"]]
    for ed,result in data["results"].items():
        s=result["devices"]
        f=s["fleet"]
        hashes.extend([s["tech"],f["output"]])
        require(s["source"]["binary"]==ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"]
                and s["source"]["operands"]==30 and s["source"]["branches"]==3,"wrong original")
        require([f[k] for k in ("pairs","vehicles","panels","allowed","disguised","by_mass","by_space")]==
                [4601,39,78,1201,1201,654,547] and len(s["controls"])==4 and len(s["fire"])==5,
                "incomplete fleet sample")
        require([a[:3] for a in s["fire"]]==[[603,2,4],[604,4,3],[1204,4,3],[1205,0,3],[604,2,0]]
                and [a[1][2] for a in s["controls"]]==[30,26,26,26],"transition changed")
    require(all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),"fingerprint")
    a,b=(data["results"][ed]["devices"] for ed in ("steam","gog"))
    require({k for k in a if a[k]!=b[k]}=={"source"},"unexpected edition drift")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        expected={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
                  for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(expected) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==expected and
                all(r["verdict"]=="internal" and r["actual"]=="evidence/devices-reht2.md"
                    and r["original"]=="evidence/devices-original.md" for r in rows),"stale device cells")
