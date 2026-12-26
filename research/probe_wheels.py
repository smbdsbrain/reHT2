"""Independent wheel geometry and grip checks for the two local editions."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_radio import fingerprint
from compare_race import ARCHIVE,TARGETS,digest,ref,require
from probe_incidents import image
from coverage_inventory import b3d

RUN="wheels-20261225"
ATOMIC=196
SCENARIOS=("DRIVE-04","DRIVE-09","DRIVE-11","DRIVE-12","DRIVE-13","DRIVE-14","SERVICE-07","SERVICE-08","FLEET-03")
INVENTORY=ref.load(ref.EVIDENCE.parent/"inventory.json")


def wheel_keys():
    roots={r[0] for r in INVENTORY["b3d"]["COMMON.TRUCKS"]["roots"] if r[1]==24}
    for i,(name,*_) in enumerate(INVENTORY["tech"]):
        for j in range(8):
            if not any(f"{name}{part}{j}Space" in roots for part in ("Wheel","AddWheel")):
                break
            yield f"WHEEL.{i:02}.{j:02}"


WHEELS=tuple(wheel_keys())
GRIP=tuple(f"GRIP.ROW{i}.{j:02}" for i in range(6) for j in range(14))
CASES=(*SCENARIOS,*WHEELS,*GRIP)
# Preserve active powertrain reports and the open telemetry discrepancies.
MODES={"sim":("FLEET-03","DRIVE-12","DRIVE-13","DRIVE-14","SERVICE-07",*WHEELS,*GRIP)}


def constants(data,start,size):
    # Read the immediate coefficients stored by a known tuning initializer.
    # Only literal writes to the tuning buffer are accepted. No code runs.
    values=[0.]*size
    seen=set()
    literals={}
    p=start
    while p<start+512:
        op=data[p]
        p+=1
        if op==0xc3:
            break
        if op in (0x8b,0x33):
            require(data[p] in (0xc1,0xd2),"unexpected initializer")
            if op==0x33:
                literals[2]=0
            p+=1
            continue
        if 0x50<=op<=0x5f:
            continue
        if 0xb9<=op<=0xbf:
            literals[op-0xb8]=struct.unpack_from("<f",data,p)[0]
            p+=4
            continue
        require(op in (0x89,0xc7),("unknown tuning record",hex(p-1)))
        field=data[p]
        p+=1
        require(field&7==0 and field>>6 in (1,2),"unexpected tuning destination")
        if field>>6==1:
            offset=data[p]
            p+=1
        else:
            offset=struct.unpack_from("<I",data,p)[0]
            p+=4
        require(offset%4==0 and offset//4<size and offset not in seen,"invalid coefficient")
        seen.add(offset)
        if op==0xc7:
            value=struct.unpack_from("<f",data,p)[0]
            p+=4
        else:
            value=literals[(field>>3)&7]
        require(0<=value<=5,"invalid tyre parameter")
        values[offset//4]=value
    require(len(seen)==size-size//14 and all(i*4 not in seen for i in range(0,size,14)),"incomplete table")
    return values


def profile(root,ed):
    known,u,match,_,real,_=image(root/"king.exe",ed)
    source=(root/"king.exe").read_bytes()
    diff=0 if ed=="steam" else -0x780
    init=0x101fb0+diff
    limits=constants(source,init,84)
    roughness=constants(source,init+0x210,28)
    # Check references at the wheel lookup as well as the two initializers.
    address=u(init+0x201)
    require(address==u(init+0x9bf) and u(init+0x2b1)==u(init+0x988)==address-112
            and u(init+0x97e)==address-56 and u(init+0x99c)==address+340,"wrong grip table")
    match(init+0x995,"8b964c3f0000a1")
    match(init+0x9a0,"8d0450")
    match(init+0x9aa,"8d0cc5000000002bc8")
    require(real(0x102c52+diff)==.6,"custom wet coefficient")
    require(b"%sWheel%dSpace\x00" in source and b"%sAddWheel%dSpace\x00" in source,"wheel names")
    shift=0 if ed=="steam" else -0x8f0
    require(u(0x154be5+shift)==21204 and u(0x154c52+shift)==21136,"cab/cargo mapping")
    for pos,value in ((0x154dad,35.),(0x154dfa,2.),(0x154e0c,10.),(0x154e44,15.),(0x154e4c,5.)):
        require(real(pos+shift+2,"<f")==value,"impact calibration")
    return known,struct.pack("<4sI112f",b"RHTG",1,*roughness,*limits)


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"wheels")


def expected(root,calibration):
    records=(root/"vehicle.tech").read_bytes()
    model=root/"COMMON"/"TRUCKS.B3D"
    raw=model.read_bytes()
    mounts={}
    for depth,key,kind,start in b3d(model)[0]:
        if not depth and kind==24 and "Wheel" in key:
            require(key not in mounts,("duplicate mount",key))
            mounts[key]=struct.unpack_from("<3f",raw,start+76)
    for i in range(43):
        start=57+i*2416
        def at(off,fmt):
            return struct.unpack_from("<"+fmt,records,start+off)
        name=at(2302,"20s")[0].split(b"\0")[0].decode("ascii")
        require(name==INVENTORY["tech"][i][0],"wrong slot")
        cx,cy,cz=at(36,"3f")
        mass,radius=at(96,"2f")
        travel=at(748,"8f")
        flags=[at(p,"8I") for p in (300,332,364)]
        physical=[name+f"Wheel{j}Space" for j in range(8) if name+f"Wheel{j}Space" in mounts]
        extra=[name+f"AddWheel{j}Space" for j in range(8) if name+f"AddWheel{j}Space" in mounts]
        n=len(physical)
        require(n in (2,4,6) and n+len(extra)<=8,"support count")
        points=physical+extra
        front=mounts[points[0]][1]-cy
        rear=sum(mounts[key][1]-cy for key in physical[2::2])/max(1,n//2-1)
        front_share=1 if n==2 else rear/(rear-front)
        # Predict normal reactions by moment balance, independent of the spring solver.
        shares=[front_share/2]*2+[(1-front_share)/max(1,n-2)]*(n-2)+[0]*len(extra)
        brakes=sum(q for j,q in enumerate(shares) if flags[2][j])
        for j,key in enumerate(points):
            require(key.endswith(f"Wheel{j}Space"),"wheel gap")
            x,y,z=mounts[key]
            width=at(184 if j<2 else 188,"f")[0]
            role=[v[j] if j<n else 0 for v in flags]
            values=(x-cx+(width if j%2 else -width),y-cy,z-cz,radius,travel[j],10/radius)
            load=shares[j]*mass*10
            force=-.5*mass*shares[j]/brakes if role[2] else 0.
            yield f"WHEEL.{i:02}.{j:02}",[n,len(points),*role,*[round(v*1e6) for v in values],round(load),round(force)]
    values=struct.unpack_from("<112f",calibration,8)
    for i in range(6):
        for j in range(14):
            mu=values[28+i*14+j] if j else .3 if i&1 else .5
            work=3*values[j]+4*values[j+14] if j else .01
            yield f"GRIP.ROW{i}.{j:02}",[round(1.4*mu*1e6),round(work*1e6)]


def scan(program,root,path):
    out=subprocess.run([fleet_program(program),"--scan",root,path],capture_output=True,timeout=12)
    require(not out.returncode and not out.stderr,("wheels",out.returncode,out.stderr[:350]))
    found={}
    for line in out.stdout.decode().splitlines():
        prefix,*fields=line.split()
        i,j,*values=map(int,fields)
        item={"W":f"WHEEL.{i:02}.{j:02}","G":f"GRIP.ROW{i}.{j:02}"}[prefix]
        require(item not in found,"duplicate row")
        found[item]=values
    require(set(found)==set(WHEELS+GRIP),"incomplete wheel scan")
    count=0
    for key,expected_row in expected(root,path.read_bytes()):
        row=found[key]
        start=5 if key.startswith("WHEEL.") else 0
        require(row[:start]==expected_row[:start] and len(row)==len(expected_row)
                and all(abs(x-y)<=1 for x,y in zip(row[start:],expected_row[start:])),(key,row,expected_row))
        count+=1
    require(count==len(found),"incomplete comparison")
    fleet=Counter(row[0] for key,row in found.items() if key.startswith("WHEEL.") and key.endswith(".00"))
    return dict(axles=[fleet[2],fleet[4],fleet[6]],supports=sum(n*q for n,q in fleet.items()),
                mounts=len(WHEELS),materials=len(GRIP),output=fingerprint(found))


def scenes(program,tables,root,ed,source=None):
    binary,data=profile(source or root,ed)
    with TemporaryDirectory(prefix="reht2-grip-") as folder:
        path=Path(folder)/"table.rhtg"
        path.write_bytes(data)
        fleet=scan(program,root,path)
        base=[program,"--data",root,"--goods",tables/"merchandise.txt","--offer","AUTO_MECCANO","21",
              "--solo","--hud","--grip",path]

        def play(mask,rain,commands=b""):
            args=[*base,"--equipment",str(mask)]
            if rain:
                args.append("--wet")
            args+=(["--player"] if commands else ["--pilot","--event","cancel@2000"])
            p=subprocess.run(args,input=commands,capture_output=True,timeout=12)
            require(p.returncode==3 and not p.stderr,(ed,mask,rain,p.returncode,p.stderr[:300]))
            rows=[json.loads(line) for line in p.stdout.splitlines()]
            last=rows[-1]
            require(last["events"][-1][1]=="forfeited" and last["cargo_id"]==26 and last["hud"]["devices"]["installed"]==mask,
                    "wrong offer or equipment")
            w=last["wheels"]
            require(w["faces"]>18000 and w["wet"]==rain and w["count"]==w["supports"]==6 and w["touch"]==63,
                    "incomplete route or axle")
            return rows

        routes=[]
        for mask in (0,512,1024):
            for rain in (False,True):
                row=play(mask,rain)[-1]
                w=row["wheels"]
                require(not w["fallback"] and all(z[0]==1 and z[1]>0 for z in w["contacts"]),"asphalt contact")
                routes.append([mask,rain,row["progress_mm"],w["lateral_mm_s2"],w["lift_mm"]])
        turns=[]
        commands=b"Num+\n"+b"120 Up Centre\n"*4+b"10 Down Left\n"*10+b"Num-\n"
        for mask in (0,4096):
            frames={v["tick"]:v for v in play(mask,True,commands)}
            for tick in (121,531,581):
                w=frames[tick]["wheels"]
                require(w["fallback"]==63 and w["touch"]==63,"unexpected yard material")
                if tick>=531:
                    angles=[contact[-1] for contact in w["contacts"]]
                    require(angles[0]==angles[1]>0 and not any(angles[2:]),"front axle steering")
                turns.append([mask,tick,w["spin"],w["lock"],w["traction"],w["abs"],w["lateral_mm_s2"]])
        return dict(binary=binary,table=digest(path),tech=digest(root/"vehicle.tech"),
                    model=digest(root/"COMMON"/"TRUCKS.B3D"),fleet=fleet,asphalt=routes,turns=turns,
                    faces=w["faces"])


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==TARGETS and len(set(data["programs"].values()))==3
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC,"wheel builds")
    require(set(data["fleet_programs"])==TARGETS and len(set(data["fleet_programs"].values()))==3,"fleet builds")
    require({f"grip_{i}_{j:02}" for i in range(6) for j in range(14)}<=set(data["cases"]),"grip cells")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values(),data["wheels"]]
    for ed,result in data["results"].items():
        s=result["wheels"]
        f=s["fleet"]
        hashes.extend([s["tech"],s["model"],s["table"],f["output"]])
        require(s["binary"]==ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"],"wrong original")
        require(f["axles"]==[4,30,9] and f["supports"]==182 and f["mounts"]==len(WHEELS)==204
                and f["materials"]==len(GRIP)==84 and s["faces"]==18608,"incomplete scan")
        routes=s["asphalt"]
        require([r[:2] for r in routes]==[[m,wet] for m in (0,512,1024) for wet in (False,True)]
                and all(110000<r[2]<160000 for r in routes)
                and all(routes[i][3]>routes[i+1][3]>0 for i in (0,2,4))
                and routes[2][3]>routes[0][3] and routes[3][3]>routes[1][3],"tyre choice or weather")
        turns=s["turns"]
        require([r[:6] for r in turns]==[[0,121,63,0,0,0],[0,531,0,21,0,0],[0,581,0,63,0,0],
                                         [4096,121,0,0,63,0],[4096,531,0,0,0,21],[4096,581,0,0,0,63]]
                and turns[2][-1]==0<turns[5][-1],"slip or lock sequence")
    require(all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),"fingerprint")
    a,b=(data["results"][ed]["wheels"] for ed in ("steam","gog"))
    require({k for k in a if a[k]!=b[k]}=={"binary"},"unexpected edition drift")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        expected_cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
                        for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(expected_cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==expected_cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/wheels-reht2.md"
                        and r["original"]=="evidence/wheels-original.md" for r in rows),"stale wheel cells")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description="Export a local RHTG calibration for --grip")
    parser.add_argument("--edition",choices=["steam","gog"],default="steam")
    parser.add_argument("--data",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    _,blob=profile(args.data or ARCHIVE/args.edition/"lab13"/"game",args.edition)
    require(args.out.suffix.lower()==".rhtg","use a separate .rhtg file")
    args.out.parent.mkdir(parents=True,exist_ok=True)
    args.out.write_bytes(blob)
    print(args.edition,len(blob),digest(args.out))
