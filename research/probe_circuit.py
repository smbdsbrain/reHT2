"""Independent DR layout, original constants and fast circuit scenes."""
from collections import defaultdict
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_radio import fingerprint
from compare_race import TARGETS, digest, ref, require
from coverage_inventory import b3d, chunks
from probe_incidents import image

RUN="ring-20261225"
CASES=["CUT-14","CUT-15",*(f"RING-{n:02}" for n in range(1,17))]
ATOMIC=102


def rules(root,edition):
    path=root/"king.exe"
    binary,u,match,ptr,real,_=image(path,edition)
    ai,world,lights,driver=(0,0,0,0) if edition=="steam" else (-0x100,224,-0x8d0,-0x930)
    match(0x16b8e+ai,"83b9d402000009")
    match(0x16fbd+ai,"83b8d40200000975")
    match(0x170162+driver,"8b0d")
    match(0x17019b+driver,"b803000000")
    match(0x1701bf+driver+6,"413bc8")
    match(0x1701f2+driver+6,"ffffffff")
    match(0x26c38+world,"b968010000f7f103d1")
    match(0x26ce5+world,"d9fa")
    match(0x26cec+world,"83f803")
    match(0x26cf5+world,"b803000000")
    match(0x27d60+world,"8b0d")
    require(u(ptr(0x27d62+world))==4,"incorrect minimum")
    # Two double fields are assigned as pairs of immediate 32-bit words.
    for p in (0x26d1c+world+9,0x26d1c+world+25):
        require(struct.unpack("<d",struct.pack("<II",u(p),u(p+8)))[0]==5000.,"award")
    for start,op,expected in [(0x16cd7+ai,"dd05",100.),(0x27969+world,"dc1d",1800.),
            (0x27a26+world,"dc1d",300.),(0x27b06+world,"dc1d",700.),
            (0x27e16+world,"dc0d",.1),(0x27e1f+world,"dc15",3660.),
            (0x27e34+world,"dc0d",1/60),(0x27e4a+world,"dc0d",60.),
            (0x13e6a7+lights,"dc05",3.5),(0x13e60d+lights,"d805",5.),
            (0x13e5d7+lights,"d80d",3.),(0x13e5dd+lights,"dc05",.01)]:
        match(start,op)
        require(real(start+2,"<f" if op.startswith("d8") else "<d")==expected,(edition,hex(start)))
    return dict(binary=binary,offsets=[0x16fbd+ai,0x27d60+world,0x13e6a7+lights,0x17019b+driver])


def way(path):
    tower=dict(chunks(path.read_bytes()))["WTWR"]
    nodes,adj={},defaultdict(list)
    count=0
    for _,room in chunks(dict(chunks(tower))["GDAT"]):
        for k,raw in chunks(room):
            if k=="RNOD":
                fields=dict(chunks(raw))
                name=fields["NNAM"].rstrip(b"\0").decode()
                nodes[name]=struct.unpack("<3d",fields["POSN"])
            elif k=="RSEG":
                fields=dict(chunks(raw))
                pts=list(struct.iter_unpack("<3d",fields["VDAT"][4:]))
                flags=struct.unpack_from("<I",fields["ATTR"])[0]
                count+=1
                if flags&16:
                    continue
                a,b=pts[0],pts[-1]
                if flags&1:
                    # Independent chord sum, 256 pieces per cubic.
                    pts=[tuple((1-t)**3*x+3*t*(1-t)**2*y+3*t*t*(1-t)*z+t**3*w
                               for x,y,z,w in zip(*pts)) for t in (k/256 for k in range(257))]
                distance=sum(math.dist(x,y) for x,y in zip(pts,pts[1:]))
                adj[a].append((b,distance))
                adj[b].append((a,distance))
    require((count,len(nodes))==(115,39),"incomplete DR")
    origin=nodes["finish1_all"]
    def follow(p,visited,distance):
        for q,span in adj[p]:
            if q==origin and len(visited)>2:
                yield len(visited),distance+span
            elif q not in visited:
                yield from follow(q,visited|{q},distance+span)
    cycles=list(follow(origin,{origin},0))
    require(len(cycles)==2 and all(n==70 and abs(d-4068.786)<.05 for n,d in cycles),"ring measurement")
    return nodes,round(cycles[0][1]*1000)


def scene(path):
    blob=path.read_bytes()
    markers,parents={},[]
    frames=defaultdict(int)
    entry=[]
    faces=[0,0]
    links=0
    for depth,name,kind,off in b3d(path)[0]:
        if depth and parents[depth-1][0]=="refer_StartKey" and blob[off-4:off]==struct.pack("<I",444):
            frames[parents[depth-1][2]]+=1
        if kind==13 and struct.unpack_from("<I",blob,off+56)[0]==26:
            require(parents[depth-1][1]==9 and parents[0][0]=="room_dr_099" and
                    struct.unpack_from("<4f",blob,parents[depth-1][2]+56)==(1.,0.,0.,2885.),"access road")
            entry.append(struct.unpack_from("<I",blob,off+60)[0])
        if kind==13 and struct.unpack_from("<I",blob,off+56)[0]==7:
            require(parents[depth-1][1]==9 and parents[depth-2][0]=="refer_StartKey","split parent")
            arg=struct.unpack_from("<I",blob,off+60)[0]
            plane=parents[depth-1][2]
            # In each StartKey pair, 444 separates the two animation frames.
            frame=1+frames[parents[depth-2][2]]
            x,y,z,w=struct.unpack_from("<4f",blob,plane+56)
            require(not z and (frame,arg) not in markers and abs(x)+abs(y)==1,"invalid gate")
            # The normal of 014 is opposite to the convention at the
            # other four splits. The forward axis follows the WAY circuit.
            sign=1 if parents[0][0]=="room_dr_014" else -1
            markers[frame,arg]=(sign*x,sign*y,sign*w)
        if kind==18 and name.startswith("link_hit_Tribune"):
            links+=1
        if kind==23 and parents[0][0].startswith("hit_road_dr"):
            selector=next((p for title,_,p in parents[:depth] if title=="refer_StartKey"),None)
            enabled,_,params=struct.unpack_from("<3I",blob,off+40)
            cursor=off+52+4*params
            size=struct.unpack_from("<I",blob,cursor)[0]
            cursor+=4
            for _ in range(size):
                n=struct.unpack_from("<I",blob,cursor)[0]
                if enabled:
                    for i in range(2):
                        if selector is None or frames[selector]==i:
                            faces[i]+=n-2
                cursor+=4+12*n
        parents[depth:]=[(name,kind,off)]
    require(entry==[0,1] and len(markers)==10 and links==8 and faces==[6082,6082],("DR census",faces))
    return markers,faces[0]


def probes(direction,nodes,markers,faces,length,run):
    d=direction
    requests,expected=[],[]
    def ask(value,*args):
        requests.append(" ".join(map(str,args)))
        expected.append(value)
    def cross(k,tick,result,side=0,z=0,reverse=False):
        x,y,h=centres[k]
        nx,ny,w=markers[d,k]
        require(nx*x+ny*y+w==0,"trigger position")
        x-=ny*side
        y+=nx*side
        if reverse:
            nx,ny=-nx,-ny
        ask(result,"cross",tick,x-nx,y-ny,h+z,x+nx,y+ny,h+z)
    grid_y=nodes[f"start{d}_3"][1]
    near=[-2850,-2424,0] if d==1 else [-2942.5,-3050,0]
    far=[-2942.5,-3050,0] if d==1 else [-2850,-2401,0]
    centres=[[-2785,grid_y,0],near,[-2202,-2765,3],far,[-2935,grid_y,0]]
    for time,racing,ready,reverse,shift,result in [
            (14399,0,4,0,0,1),(14400,0,4,0,0,1),(14401,0,4,0,0,3),(50,0,3,0,0,4),
            (50,0,4,1,0,0),(50,1,4,0,0,0),(50,1,4,1,0,2),(50,1,4,1,10,0),
            (50,0,4,0,10,0),(50,0,4,0,-10,0)]:
        a,b=(-2884,-2886) if reverse else (-2886,-2884)
        ask(result,"access",time,racing,ready,a,-2766+shift,1,b,-2766+shift,1)
    for t in (0,79,80,119,120,199,200,239,240,319,320,359,360,419,420,421,422,1021,1022):
        phase=math.floor(3*t/120+.01)
        ask((3 if t>1021 else 2) if t>420 else int(phase<9 and phase%3==2),"lamp",t)
    for range_m,ready in [(699.999,4),(700,3),(900,9)]:
        ask(None,"invite",100,range_m,900,ready,100)
    for cost in [0,599.9,600,1201,36600,90001]:
        deadline=100+math.floor(min(.1*cost,3660)/60)*7200
        for t in (99,100,deadline,deadline+1):
            ask([deadline,int(100<=t<=deadline)],"invite",100,700,cost,4,t)
    empty=[-1,0,0,0,0,0]
    cross(0,420,[0,0,0,0,0,0])
    for k in range(5):
        cross(k,450,empty,reverse=True)
        for side in (-36,36):
            cross(k,450,empty,side)
        cross(k,450,empty,z=8)
    cross(0,450,[0,2,1,0,0,0])
    cross(0,451,[0,0,1,0,0,0])
    cross(2,452,[2,1,1,0,1,0])
    cross(4,453,[4,0,1,0,1,0])
    ask(None,"reset")
    # Normal pass, short pass on both shoulders, no fourth lap.
    for lap,lateral in enumerate((0,-1,1)):
        for k in range(5):
            tick=500+10*lap+k
            offset=(20 if centres[k][0]==-2942.5 else 10)*lateral
            ask_laps=lap+(k==4)
            score=2 if k<4 else 3 if lap<2 else 4
            cross(k,tick,[k,score,(k+1)%5,ask_laps,0,tick-421 if score==4 else 0],offset)
    cross(4,530,[4,0,0,3,0,103])
    cross(0,531,[0,0,0,3,0,103])
    order=[nodes["check_point"+str(i)] for i in ((1,2,3) if d==1 else (1,3,2))]
    ask([0,0],"node",*order[1])
    x,y,z=order[0]
    ask([0,0],"node",x,y,z+100)
    for i,p in enumerate(order*3):
        ask([2,i+1],"node",*p)
    ask([0,9],"node",*order[0])
    # Side stand section, open strip beyond it and a direct pass.
    side=-1 if d==2 else 1
    for dist,clear,material in ((0,1,0),(40,0,2),(65,1,2)):
        y=grid_y+dist*side
        ask([material,0,clear],"road",-2935,y,0)
        ask([1-clear,5367 if not clear else 12000],"wall",-2941,y,0,-2932,y,0)
    ask(None,"reset")
    for i in range(4):
        cross(i,600+i,[i,2,i+1,0,0,0])
    cross(4,607,[-1,0,4,0,0,0],65*side)
    cross(4,608,[4,3,0,1,0,0])
    for p,result in [((-2913,-3050,-3),[9,-2741,1]),((-2913,-3030,-3),[2,-885,1]),
                     ((-2516.667,-3048,8.833),[6,8833,1]),((-2516.667,-3040,8.83),[2,9047,1]),
                     ((-2942.5,-3050,0),[1,-222,1]),((-2942.5,-3070,0),[2,214,1])]:
        ask(result,"road",*p)
    out=run("--ring-scan",d,stream=str(len(requests))+"\n"+"\n".join(requests))
    pos,width=out["entrance"]
    require(pos[0]==-2885000 and abs(pos[1]+2766032)<200 and abs(pos[2]-1197)<100 and
            width==6000,"access centre")
    require(out["profile"]=="ring-scan-v1" and out["direction"]==d and out["segments"]==70 and
            abs(out["length_mm"]-length)<50 and [out["faces"],out["fences"],out["stands"]]==[faces,1018,50],
            "course geometry")
    mm=lambda p:[round(v*1000) for v in p]
    require(out["targets"]==[mm(p) for p in order] and
            out["works"]==[mm(nodes["pos_work_dr_"+str(i)]) for i in (33,37)],"WAY sequence")
    require(len(out["grid"])==8 and len(out["planes"])==5,"size")
    for i,row in enumerate(out["grid"],1):
        p=nodes[f"start{d}_{i}"]
        require(row==[mm(p)[0]-mm(nodes[f"finish{d}_all"])[0],mm(p),0,mm(nodes[f"finish{d}_{i}"])],"grid")
    for i,(_,p,x,y,left,right) in enumerate(out["planes"]):
        nx,ny,w=markers[d,i]
        require([x,y]==[nx*1000,ny*1000] and abs(p[0]*nx+p[1]*ny+w*1000)<=1 and
                14000<=min(left,right)<=max(left,right)<=31000,"split")
    require(len(out["samples"])==len(expected),"missing probes")
    for req,actual,wanted in zip(requests,out["samples"],expected):
        require(actual==wanted,(d,req,actual,wanted))
    return dict(queries=len(expected),length=out["length_mm"],atlas=fingerprint(out),
                gates=[p[0] for p in out["planes"]])


def scenes(program,tables,root,ed,source=None,accept=False):
    """Run the two batches of 120 directed probes. Full drives only at acceptance."""
    def run(mode,d,*options,stream="",reject=False):
        cmd=[program,mode,str(d),"--data",root,*map(str,options)]
        p=subprocess.run(cmd,input=stream.encode(),capture_output=True,timeout=18)
        if reject:
            require(p.returncode and b"invalid_ring_save" in p.stderr and not p.stdout,"bad save accepted")
            return
        require(not p.returncode and not p.stderr,(mode,d,options,p.stderr[:250]))
        return json.loads(p.stdout)

    files={p.name.lower():p for p in (root/"ENV").iterdir() if p.name.lower() in ("dr.way","dr.b3d")}
    nodes,length=way(files["dr.way"])
    markers,faces=scene(files["dr.b3d"])
    result=dict(files={key:digest(p) for key,p in files.items()},chords=length,faces=faces,
                directions=[probes(d,nodes,markers,faces,length,run) for d in (1,2)])
    if (source or root).joinpath("king.exe").is_file() or accept:
        result["source"]=rules(source or root,ed)
    opts=["--tables",tables] if tables else []
    # Eight places. The timer starts only after the green light.
    start=run("--ring",1,*opts,"--entry",-2886,-2766,1,-2884,-2766,1,"--rivals",7,"--grid",5,"--invite",700,1200,14400,stream="421 Ctrl+Up Left\n")
    require(start["admission"]["minutes"]==2 and start["admission"]["signals"]==1 and
            start["lamp"]==2 and not start["elapsed"] and len(start["cars"])==8 and
            [r["slot"] for r in start["cars"]]==[5,1,2,3,4,6,7,8] and
            all(r["speed_mm_s"]==0 and r["xyz_mm"]==[round(x*1000) for x in nodes[f"start1_{r['slot']}"]]
                for r in start["cars"]),"lineup")
    if tables:
        require(" 2 " in start["admission"]["text"] and "%" not in start["admission"]["text"],"invitation")
    late=run("--ring",1,*opts,"--rivals",4,"--invite",700,1200,14401)
    outside=run("--ring",1,"--rivals",4,"--invite",700,1200,0,"--entry",-2886,-2730,1,-2884,-2730,1)
    require(outside.get("status")=="outside","wrong tunnel")
    wait=run("--ring",1,"--rivals",4,"--invite",699,1200,0)
    require(late.get("status")=="late" and late["admission"]==start["admission"] and
            wait.get("status")=="waiting","invitation gate")
    result["roster"]=fingerprint(start)
    with TemporaryDirectory(prefix="reht2-ring-") as work:
        folder=Path(work)
        path=folder/"race.rhtr"
        short=run("--ring",1,"--pilot","--ticks",2000,"--save",path)
        require(short["cars"][0]["expected"]==1 and short["cars"][0]["speed_mm_s"]>5000 and
                short["condition"][0]<10**9 and short["condition"][-1]>90000,"launch")
        resumed=run("--ring",1,"--resume",path,"--pilot","--ticks",2350)
        require(resumed==run("--ring",1,"--pilot","--ticks",2350),"RHTR continuation")
        run("--ring",2,"--resume",path,reject=True)
        run("--ring",1,"--resume",path,"--fuel-ppb",400000000,reject=True)
        stopped=run("--ring",1,"--resume",path,stream="120 Down Left\nquit\n")
        require(stopped["cars"][0]["withdrawn"] and not stopped["prize_micro"] and
                stopped["cars"][0]["xyz_mm"][1]!=short["cars"][0]["xyz_mm"][1],"early exit")
        result["prefix"]=dict(tick=short["tick"],save=digest(path),commands=(path.stat().st_size-72)//8,
                              continued=fingerprint(resumed),quit=stopped["tick"])
        if accept:
            account=folder/"owner.rhtc"
            victory=folder/"first.rhtc"
            loss=folder/"second.rhtc"
            owned=run("--garage",tables/"vd.txt","--vehicles",tables/"evehicles.txt",
                      "--goods",tables/"merchandise.txt","--owned",63,"--opening-micro",22000000000,
                      "--company-save",account)
            require(owned["owned"]["slot"]==21,"variant")
            common=["--tables",tables,"--grid",4,"--rivals",1,"--pilot"]
            first=run("--ring",1,*common,"--company-load",account,"--company-save",victory)
            last=folder/"last.rhtr"
            closing=run("--ring",1,*common,"--company-load",account,"--ticks",105950,"--save",last)
            require(closing["cars"][0]["laps"]==2 and closing["cars"][0]["expected"]==4 and
                    not closing["prize_micro"] and run("--ring",1,*common,"--company-load",account,
                    "--resume",last)==first,"finish from saved prefix")
            result["closing"]=[closing["tick"],first["tick"]-closing["tick"],digest(last)]
            require(first["company"]==[first["tick"],27000000000,1,1] and first["prize_micro"]==5000000000
                    and 360*120<=first["licence_until"]-first["tick"]<720*120 and first["grants"]==1 and
                    victory.read_bytes()[4]==5,"award")
            # With an almost empty tank the result must not reset the car.
            second=run("--ring",2,*common,"--company-load",victory,"--company-save",loss)
            require(second["company"]==[first["tick"]+second["tick"],27000000000,0,0] and
                    not second["grants"] and not second["prize_micro"] and
                    loss.read_bytes()[4]==4 and second["cars"][1]["laps"]==3 and
                    second["cars"][1]["finish"]<second["cars"][0]["finish"] and
                    second["condition"][-1]>first["condition"][-1]*1.9 and
                    all(a<b for a,b in zip(second["condition"][:3],first["condition"][:3])),"runner-up")
            check=run("--ring",2,*common,"--company-load",loss,"--ticks",0)
            require(check["condition"]==second["condition"] and check["company"]==second["company"],"RHTC reload")
            group=run("--ring",1,"--pilot")
            require(all(r["laps"]==3 and not r["contacts"] for r in group["cars"]) and
                    [r["place"] for r in group["cars"]]==[4,3,2,1] and
                    not group["prize_micro"],"four finishers")
            result["drives"]=[]
            for item in (first,second,group):
                own,*others=item["cars"]
                require(item["elapsed"]==own["finish"]==own["splits"][2] and
                        0<own["splits"][0]<own["splits"][1]<own["splits"][2] and
                        own["laps"]==3 and own["wet"] and own["works"] and
                        [v[3] for v in item["events"] if v[1]==own["slot"]]==list(range(5))*3 and
                        all(r["targets"]==9 and r["laps"]>=2 for r in others),"lap chronology")
                result["drives"].append(dict(direction=item["direction"],splits=own["splits"],
                      finish=[r["finish"] for r in item["cars"]],place=own["place"],
                      company=item.get("company"),condition=item["condition"],events=fingerprint(item["events"])))
            result["saves"]=[digest(victory),digest(loss)]
    return result


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==TARGETS and len(set(data["programs"].values()))==3
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and set(data["ring"])=={"vd.txt","Ms.txt","evehicles.txt","merchandise.txt"},"ring builds")
    hashes=[*data["programs"].values(),*data["ring"].values()]
    for ed,results in data["results"].items():
        c=results["ring"]
        shifts=[0x16fbd,0x27d60,0x13e6a7,0x17019b] if ed=="steam" else [0x16ebd,0x27e40,0x13ddd7,0x16f86b]
        require(c["source"]["binary"]==ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"]
                and c["source"]["offsets"]==shifts,"incorrect original")
        require(set(c["files"])=={"dr.way","dr.b3d"} and c["faces"]==6082 and c["chords"]==4068782 and
                [d["gates"] for d in c["directions"]]==[[165017,1846589,2850372,3734026,15000],
                [165017,1796040,2679695,3660477,15000]] and
                all(d["queries"]==130 and d["length"]==4068786 for d in c["directions"]),"DR coverage")
        r=c["prefix"]
        require([r["tick"],r["commands"],r["quit"]]==[2000,252,2121] and c["closing"][:2]==[105950,154],
                "checkpoints")
        hashes.extend([c["roster"],*c["files"].values(),r["save"],r["continued"],*c["saves"],
                       c["closing"][2],*(d["atlas"] for d in c["directions"])])
        drives=c["drives"]
        require([(v["direction"],v["place"],v["finish"]) for v in drives]==[
            (1,1,[105683,0]),(2,2,[106422,106414]),(1,4,[107396,106998,106867,105541])],"results")
        for d in drives:
            a,b,end=d["splits"]
            require(0<a<b<end==d["finish"][0] and 0<d["condition"][0]<10**9,"race clocks and use")
            hashes.append(d["events"])
        first,second,group=drives
        require(first["company"]==[106104,27000000000,1,1] and second["company"]==[212947,27000000000,0,0]
                and group["company"] is None and len(c["saves"])==2 and
                [first["condition"][-1],second["condition"][-1]]==[11902563,23928482],"career")
    require(all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),"fingerprint")
    a,b=(data["results"][ed]["ring"] for ed in ("steam","gog"))
    require({k for k in a if a[k]!=b[k]}=={"prefix","source","closing","saves"} and
            {k for k in a["prefix"] if a["prefix"][k]!=b["prefix"][k]}=={"save"},"edition drift")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        expected={(case,ed,target) for case in CASES for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(expected) and {(r["id"],r["edition"],r["platform"]) for r in rows}==expected and
                all(r["mode"]=="sim" and r["verdict"]=="internal" and r["actual"]=="evidence/ring-reht2.md"
                    and r["original"]=="evidence/ring-original.md" for r in rows),"stale ring cells")
