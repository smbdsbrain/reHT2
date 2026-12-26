"""Independent WAY survey and batched checks for map exploration. No original game is launched."""
from collections import Counter, defaultdict
import heapq
from itertools import permutations
import json
import math
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

from compare_radio import fingerprint
from compare_race import require
from coverage_inventory import chunks
from probe_atlas import roads,mm
from probe_incidents import image
from probe_traffic_targets import catalogue

RUN="cuts-20261225"
CASES=[f"CUT-{i:02}" for i in (1,2,3,4,5,6,7,8,11,12,17,18)]


def rules(root,ed):
    known,_,match,_,real,_=image(root/"king.exe",ed)
    trigger=0x2d24c+(0 if ed=="steam" else 224)
    panel=0x1296c6-(0 if ed=="steam" else 2240)
    # Verify both emission paths, the shared bit, object exclusion,
    # strict comparison and mark-by-road callback on the archived builds.
    match(panel,"c1ea05 f6d2 83e201 6689542824")
    match(panel+0x124,"c1ea05 f6d2 83e201 66895428fc")
    match(panel+0x19f,"397820 7506 66c740240100")
    match(trigger-648,"bb00020000")
    match(trigger,"f60010 0f8581000000 dd44241c dc0d")
    match(trigger+19,"d8d9 dfe0 f6c441 ddd8 756e")
    match(trigger+69,"0bf3 897010")
    require(real(trigger+15)==1.2,"new reveal threshold")
    return dict(binary=known,multiplier=real(trigger+15),map=panel,trigger=trigger)


def load(env):
    nodes,_,stamp=catalogue(env)
    fixed={p for flag,_,_,p in nodes if not flag&8}
    links=[]
    edge=defaultdict(list)
    for path in sorted(env.iterdir(),key=lambda f:f.name.lower()):
        if path.suffix.lower()!=".way":
            continue
        tree=dict(chunks(path.read_bytes()))["WTWR"]
        for _,room in chunks(dict(chunks(tree))["GDAT"]):
            for tag,body in chunks(room):
                if tag!="RSEG":
                    continue
                seg=dict(chunks(body))
                flags,_,kind=struct.unpack("<IdI",seg["ATTR"])
                pts=list(struct.iter_unpack("<3d",seg["VDAT"][4:]))
                for p in (pts[0],pts[-1]):
                    edge[p].append(len(links))
                links.append((flags,pts,{2:1.5,3:2}.get(kind,1),path.stem.lower()))
    return stamp,fixed,links,edge


def curve(pts,depth=7):
    # Forward differences for equidistant samples. The engine instead
    # integrates the derivative for arc length. Avoid recursive objects
    # in the fast reference path, especially when testing every exit.
    n=1<<depth
    axes=[]
    for a,b,c,d in zip(*pts):
        linear=3*(b-a)/n
        quad=3*(a-2*b+c)/(n*n)
        cubic=(d-a+3*(b-c))/(n*n*n)
        delta=linear+quad+cubic
        second=2*quad+6*cubic
        third=6*cubic
        axis=[a]
        for _ in range(1,n):
            a+=delta
            delta+=second
            second+=third
            axis.append(a)
        axis.append(d)
        axes.append(axis)
    return list(zip(*axes))


class Survey:
    def __init__(self,env):
        self.stamp,self.fixed,self.links,self.edge=load(env)
        self.hidden=[i for i,l in enumerate(self.links) if l[0]&32]
        self.gates={r["site"]:r["link"] for r in roads(env)[3]}
        self.groups=list(self.components(False))
        self.branches=list(self.components(True))
        self.lengths={}

    def ends(self,i):
        pts=self.links[i][1]
        return pts[0],pts[-1]

    def distance(self,i):
        if i not in self.lengths:
            f,pts,_,_=self.links[i]
            p=curve(pts,8) if f&1 else pts
            self.lengths[i]=sum(map(math.dist,p,p[1:]))
        return self.lengths[i]

    def components(self,branches):
        # Remove split vertices, then compute the connected components.
        pending={i for i in self.hidden if not self.links[i][0]&16 and (branches or self.links[i][0]&64)}
        while pending:
            first=min(pending)
            group=[first]
            pending.remove(first)
            for i in group:
                for p in self.ends(i):
                    if branches and (p in self.fixed or len(self.edge[p])!=2):
                        continue
                    for j in self.edge[p]:
                        if j in pending and not (self.links[j][0]^self.links[i][0])&64:
                            pending.remove(j)
                            group.append(j)
            yield sorted(group)

    def walk(self,group):
        ends=Counter(w for i in group for w in self.ends(i))
        p=min((w for w in ends if ends[w]==1),default=min(ends))
        left=set(group)
        while left:
            i=min(left.intersection(self.edge[p]))
            left.remove(i)
            a,b=self.ends(i)
            yield i,1 if p==a else -1
            p=b if p==a else a

    def mouths(self,group):
        ends={p for i in group for p in self.ends(i)}
        for w in sorted(ends):
            if len(self.edge[w])==1 or set(self.edge[w])-set(group):
                i=min(j for j in self.edge[w] if j in group)
                yield (i,self.ends(i).index(w),w,len(self.edge[w])==1)

    def shortest(self,start,end,gate):
        # Small reference Dijkstra on the undirected subgraph, keyed by
        # exact XYZ rather than engine vertex numbers. No public bypass.
        queue=[(0,start,[])]
        best={start:0}
        while queue:
            cost,w,path=heapq.heappop(queue)
            if w==end:
                return cost,path
            if cost!=best[w]:
                continue
            for i in self.edge[w]:
                if i==self.gates.get(gate) or not self.links[i][0]&64:
                    continue
                a,b=self.ends(i)
                other=b if w==a else a
                score=cost+self.distance(i)*self.links[i][2]
                if score<best.get(other,math.inf):
                    heapq.heappush(queue,(score,other,path+[(i,1 if w==a else -1)]))
                    best[other]=score
        return None

    def verify(self,row,start,end,gate,mode):
        reference=self.shortest(start,end,gate) if mode=="cut" else None
        if row is None:
            require(reference is None and (mode=="cut" or len(self.edge[start])==1 or len(self.edge[end])==1),
                    ("unexpected disconnection",mode,start,end,gate))
            return
        length,cost,path=row
        point=start
        physical=weighted=0.
        for n in path:
            i=abs(n)-1
            require(0<=i<len(self.links) and i!=self.gates.get(gate),"invalid or closed RSEG")
            f,_,weight,_=self.links[i]
            require(not f&(8 if n>0 else 4) and (mode!="cut" or f&64) and
                    (mode!="ai" or not f&64),("access",mode,i))
            a,b=self.ends(i)[::1 if n>0 else -1]
            require(math.dist(point,a)<=.050001,("gap in path",i,point,a))
            point=b
            physical+=self.distance(i)
            weighted+=self.distance(i)*weight
        # Independent estimates can differ slightly on long curved objects.
        require(point==end and abs(physical-length/1000)<.05 and abs(weighted-cost/1000)<.1,
                ("length",mode,start,end,physical,length/1000,weighted,cost/1000))
        if mode=="cut":
            require(reference is not None and abs(reference[0]-cost/1000)<.1,"suboptimal hidden path")


def itinerary(s):
    groups=[]
    for group in s.groups:
        ports=list(s.mouths(group))
        pairs=[]
        for a,b in permutations(ports,2):
            for site in ([0,*s.gates] if group[0]==18 else [0]):
                pairs.append((a,b,site))
        groups.append(dict(first=group[0],links=len(group),rooms=sorted({s.links[i][3] for i in group}),
                           mouths=[[i,end,mm(w),dead] for i,end,w,dead in ports],pairs=pairs))
    return groups


def batch(s,query,save):
    commands=[]
    def add(cmd):
        commands.append(cmd)
        return len(commands)-1
    # First query each ordered pair with a clean map, then again with
    # the same route endpoints once every discoverable branch is known.
    def routes(pairs,modes):
        for a,b,site in pairs:
            yield [add(f"route {mode} {a[0]} {a[1]} {b[0]} {b[1]} {site}") for mode in modes]
    groups=itinerary(s)
    pairs=[p for g in groups for p in g.pop("pairs")]
    clean=list(routes(pairs,["ai","known","cut","all"]))
    guide=add("guide 325 750 4 299 1 0")
    checks=[]
    for reverse in (False,True):
        add("reset")
        for group in s.branches:
            trace=list(s.walk(group))
            if reverse:
                trace=[(i,-d) for i,d in trace[::-1]]
            frames=[add(f"walk 1 {i} {d}") for i,d in trace]
            checks.append((group[0],frames))
    revealed=list(routes(pairs,["ai","known"]))
    add("reset")
    # Open a short multi-room detour under the AC1 obstruction. The
    # partially known path still can't bridge two mouths.
    passage=[next(p for p in pairs if p[0][0]==165 and p[1][0]==176 and p[2]==6)]
    prefix=next(routes(passage,["known"]))[0]
    for i,d in s.walk(next(g for g in s.branches if 165 in g)):
        add(f"walk 1 {i} {d}")
    partial=next(routes(passage,["known"]))[0]
    add("reset")
    a,b,site=passage[0]
    _,detour=s.shortest(a[2],b[2],site)
    for i,d in detour:
        add(f"walk 1 {i} {d}")
    complete=next(routes(passage,["known"]))[0]
    for i,d in reversed(detour):
        add(f"walk 1 {i} {-d}")
    returned=next(routes(passage,["known"]))[0]
    for group in s.branches:
        if 348 in group:
            continue
        for i,d in s.walk(group):
            add(f"walk 1 {i} {d}")
    add("pose 2 346 1250 5")
    report=query(commands,"--save",save)
    samples=report["samples"]
    require(report["profile"]=="cut-v1" and report["links"]==len(s.links)==2259 and
            report["hidden"]==s.hidden and report["gates"]==[list(t) for t in s.gates.items()] and
            len(commands)==len(samples),"unexpected survey catalog")
    require([[i,g] for i,_,g in report["branches"]]==[[g[0],g] for g in s.branches],"wrong branch cuts")
    spans=[]
    for i,span,branch in report["branches"]:
        points=[p for j in branch for p in (curve(s.links[j][1]) if s.links[j][0]&1 else s.links[j][1])]
        axes=list(zip(*points))
        size=math.sqrt(sum((max(x)-min(x))**2 for x in axes))
        require(abs(size-span/1000)<.001,("wrong branch bounds",i))
        spans.append(span)
    events=[]
    for key,frames in checks:
        hits=[samples[x] for x in frames if samples[x][2]]
        require(len(hits)==1 and hits[0][2]==[key] and hits[0][1]>=0,("missing discovery",key,hits))
        events.append(hits[0][:3])
    cases=[]
    for ((a,b,site),first,last) in zip(pairs,clean,revealed):
        ai,known,short,explore=[samples[j] for j in first]
        after,shown=[samples[j] for j in last]
        require(ai==known==after and explore==shown,("visibility leak",a,b,site))
        for mode,item in (("ai",ai),("cut",short),("all",explore)):
            s.verify(item,a[2],b[2],site,mode)
        cases.append([a[0],b[0],site,*[row[:2] if row else None for row in (ai,short,explore)]])
    require(samples[prefix]==samples[partial] and samples[complete]==samples[returned] and
            samples[complete][2]==[d*(i+1) for i,d in detour] and samples[complete][0]<samples[prefix][0] and
            set(report["opened"])=={g[0] for g in s.branches}-{348},"incomplete shortcut or save")
    require(samples[guide][:3]==[34533,23022,42] and samples[guide][3]==[348000,750000,5000],"guidance")
    return dict(catalog=s.stamp,links=len(s.links),hidden=len(s.hidden),groups=groups,
                branches=len(spans),branch_digest=fingerprint(report["branches"]),probes=report["probes"],
                commands=len(samples),visits=len(events),gates=report["gates"],guidance=samples[guide],
                events=fingerprint(events),trace=fingerprint(samples),routes=cases,
                detour=[samples[x][0] for x in (prefix,partial,complete)])


def order(program,root,tables,file,folder):
    def run(*extra):
        args=[program,"--data",root,"--goods",tables/"merchandise.txt","--offer","AUTO_MECCANO","21",
              "--race","--pilot","--navigation","--panel","tab@0","--event","cancel@120",*extra]
        p=subprocess.run(args,capture_output=True,timeout=10)
        require(p.returncode==3 and not p.stderr,("short order failed",p.stderr[:120]))
        return json.loads(p.stdout)
    page=folder/"map.html"
    second=folder/"after.rhtm"
    before=run()
    after=run("--map-load",file,"--map-save",second,"--report",page)
    require(before["panel"]["reveals"]==[] and len(after["panel"]["reveals"])==109 and
            all(t==0 and key!=348 and key==min(links) for t,key,links in after["panel"]["reveals"]) and
            file.read_bytes()==second.read_bytes(),"RHTM handoff")
    html=page.read_text(encoding="utf-8")
    require("appear[i]<=tick" in html and "panel.reveals" in html and "panel.hidden" in html,
            "report lost visibility filter")
    keys=("quote_cents","transaction_micro","race","navigation","progress_mm","priced_m","deadline_tick","tick")
    require(all(before[k]==after[k] for k in keys) and before["tick"]==120 and len(before["race"]["rivals"])==5,
            "map state changed a regular order")
    return dict(quote=before["quote_cents"],forfeit=before["transaction_micro"],tick=before["tick"],
                rank=before["race"]["place"],rivals=[[c["slot"],c["driven_mm"]] for c in before["race"]["rivals"]],
                cost=before["navigation"]["cost_mm"],reveals=len(after["panel"]["reveals"]))


def panel(program,root):
    script=["0 tab","1 goal 664","2 pose 302 750 3 0","3 driver 2","4 pose 346 750 5 0",
            "5 driver 1","6 pose 324 750 4 0","7 pose 302 750 3 0","8 pose 324 750 4 0","9 pose 346 750 5 0",
            "10 pose 302 750 3 0","11 pose 348 750 25 0","12 pose 348 750 5 0","13 clear"]
    buf=("\n".join([str(len(script)),*script])+"\n").encode()
    raw=subprocess.run([program,"--map-scan","--data",root],input=buf,capture_output=True,timeout=10)
    require(not raw.returncode and not raw.stderr,"map probe failed")
    row=json.loads(raw.stdout)
    frames=row["frames"]
    require(len(frames)==len(script) and len(row["hidden"])==930 and
            row["reveals"]==[[9,299,[299]]] and frames[2]["cut_mm"]==frames[7]["cut_mm"]==frames[10]["cut_mm"] and
            frames[4]["cut_mm"]==frames[9]["cut_mm"] and frames[9]["cut_mm"][0]<frames[6]["cut_mm"][0] and
            all("cut_mm" not in frames[j] for j in (0,1,3,5,11,13)) and frames[13]["target"] is None,
            "projection, map state or driver handover")
    return dict(steps=len(script),opened=row["reveals"][0][0],guide=frames[9]["cut_mm"],
                trace=fingerprint([[f["tick"],f.get("cut_mm"),f["target"]] for f in frames]))


def scenes(program,tables,root,ed,source):
    def query(commands,*args):
        buf=("\n".join([str(len(commands)),*commands])+"\n").encode()
        raw=subprocess.run([program,"--cut-scan","--data",root,*args],input=buf,capture_output=True,timeout=15)
        require(raw.returncode==0 and not raw.stderr,(ed,raw.stderr[:200]))
        return json.loads(raw.stdout)
    survey=Survey(root/"ENV")
    with TemporaryDirectory() as temp:
        path=Path(temp)/"world.rhtm"
        data=batch(survey,query,path)
        data["source"]=rules(source or root,ed)
        data["panel"]=panel(program,root)
        data["order"]=order(program,root,tables,path,path.parent)
        resumed=query(["pose 2 302 1250 3","walk 3 348 -1"],"--resume",path.parent/"after.rhtm")
        require(resumed["samples"]==[[348,0,[348],110],[348,-1,[],110]],"lost partial or repeat discovery")
        data["snapshot"]=fingerprint(path.read_bytes().hex())
    return data


def audit(data,matrix=False):
    import re
    from compare_race import TARGETS,ref
    require(data["run"]==RUN and set(data["programs"])==TARGETS and len(set(data["programs"].values()))==3
            and data["atomic"]>=49 and set(data["results"])=={"steam","gog"},"incomplete shortcut batch")
    stamps=[data["goods"],*data["programs"].values()]
    for ed,d in data["results"].items():
        c=d["cuts"]
        src=c["source"]
        require(src["binary"]==ref.load(ref.EVIDENCE/f"freight-{ed}.json")["inputs"]["king.exe"] and
                src["multiplier"]==1.2 and [src["map"],src["trigger"]]==
                ([0x1296c6,0x2d24c] if ed=="steam" else [0x128e06,0x2d32c]),"wrong reveal rule")
        stamps.extend(c[k] for k in ("catalog","branch_digest","events","trace","snapshot"))
        require([c[k] for k in ("links","hidden","branches","commands","probes","visits")]==
                [2259,930,110,1934,79180,220] and c["guidance"][:3]==[34533,23022,42],"incomplete observations")
        require([(g["first"],g["links"],len(g["mouths"])) for g in c["groups"]]==
                [(18,297,3),(299,24,2),(348,24,2),(394,12,2),(687,19,4),(1395,6,4),(1512,12,2),
                 (1542,7,2),(1550,7,2)] and sum(p[3] for g in c["groups"] for p in g["mouths"])==1,
                "changed portal census")
        require(c["gates"]==[[1,46],[2,65],[3,118],[4,100],[5,122],[6,181],[7,193],[8,204],
                             [15,1898],[16,1954],[17,1995]] and c["detour"]==[29978080,29978080,1565110],
                "missing slide tests")
        routes={(a,b,gate):[ai,cut,anyway] for a,b,gate,ai,cut,anyway in c["routes"]}
        keys={(a[0],b[0],gate) for g in c["groups"] for a,b in permutations(g["mouths"],2)
              for gate in ([0,*dict(c["gates"])] if g["first"]==18 else [0])}
        require(len(c["routes"])==108 and set(routes)==keys and all(r[2] for r in routes.values()) and
                {k for k,r in routes.items() if not r[1]}=={(165,176,7),(165,176,8),(165,21,8),(176,165,7),
                (176,165,8),(176,21,7),(21,165,8),(21,176,7)} and
                all(routes[b,a,g][1]==r[1] for (a,b,g),r in routes.items()),"missing reverse or closed road")
        require(routes[165,176,0][0][0]==942760 and routes[165,176,6][2][0]==1565110 and
                routes[403,1244,0][:2]==[None,[1742743,1809349]] and
                routes[532,299,0][1]==routes[466,348,0][1]==[1250091,1875136] and
                routes[1081,696,0][1][0]==1090175,"unexpected bypass")
        stamps.append(c["panel"]["trace"])
        require(c["panel"]["steps"]==14 and c["panel"]["opened"]==9 and
                c["panel"]["guide"]==[10643402,[348000,750000,5000],[348000,700000,5000]],"shortcut overlay")
        require(c["order"]==dict(quote=988581,forfeit=-4469993705,tick=120,rank=4,
                rivals=[[18,3519],[19,3204],[23,3418],[22,0],[25,0]],cost=17353377,reveals=109),
                "order discrepancy")
    require(all(re.fullmatch(r"[a-f0-9]{64}",v) for v in stamps),"invalid evidence digest")
    a,b=[data["results"][ed]["cuts"] for ed in ("steam","gog")]
    require({k for k in a if a[k]!=b[k]}=={"snapshot","source"},"unrecorded edition difference")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        expected={(case,ed,target) for case in CASES for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(expected) and {(r["id"],r["edition"],r["platform"]) for r in rows}==expected and
                all(r["mode"]=="sim" and r["verdict"]=="internal" and r["actual"]=="evidence/shortcuts-reht2.md"
                    and r["original"]=="evidence/shortcuts-original.md" for r in rows),"stale CUT cells")
