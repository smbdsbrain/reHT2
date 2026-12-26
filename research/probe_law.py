"""Police reports and interactions between independent carriers and race traffic."""
from compare_orders import TARGETS,digest,ref,require
from probe_incidents import image
import json
import re
import subprocess

RUN="law-20261225"
ATOMIC=132
CASES=("LAW-03","LAW-04","LAW-05","LAW-06","LAW-07","LAW-08","LAW-09","LAW-10","LAW-16",
       "HIT-16","HIT-17","TRAFFIC-14","TRAFFIC-15","RIVAL-34","RIVAL-35","HIRE-35","HUD-30")
MODES={"sim":CASES}


def verdict(case):
    return "internal"


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"law")

REASONS=["WRONG_SIDE","REVERSE_GEAR","ILLEGAL_PARKING","CROSSING_FULL_LINE","CHANGING_LANE","NEGLIGENCE"]
KEYS=["VIOLATION_"+suffix for suffix in REASONS]+["FINE_ACCIDENT","FINE_RED_LIGHT"]


def rules(game,ed):
    # All offsets refer to one of the two identified files. No native
    # program uses this probe or reads an executable.
    sha,u,match,ptr,real,target=image(game,ed)
    delta,signal,physics,text_shift={
        "steam":(0,0,0,0),"gog":(0x20,-0x930,-0x8f0,0xe0)}[ed]
    match(0xcfd97+delta,"d81d")
    match(0xcfde2+delta,"83f80574")
    require(target(0xd0053+delta)==target(0x1715b9+signal)==0xcfd10+delta,"witness routine")
    for p,ins in [(0x17154e,"33cf"),(0x171568,"83ea02"),(0x171571,"4a"),
                  (0x1715c1,"85c07447"),(0x1715d4,"dd80f8000000dc05"),(0x1715e0,"dd98f8000000")]:
        match(p+signal,ins)
    require(len({u(k+signal) for k in (0x171579,0x1715e8,0x17160e,0x17162e)})==1,"signal latch")
    match(0xcfe2a+delta,"ff2485")
    masks=[]
    for i in range(6):
        at=u(ptr(0xcfe2d+delta)+4*i)-0x400000
        match(at,"b8")
        match(at+5,"c3")
        masks.append(u(at+1))
        match(0x3094c+i*50+text_shift,f"f64510{1<<i:02x}742c")
    for i,p in enumerate([*(0x30953+i*50 for i in range(6)),0x30caf,0x30e35]):
        match(ptr(p+text_shift),(KEYS[i]+"\0").encode("ascii").hex())
    for p,ins in [(0x30c98,"6a0e"),(0x30e1e,"6a0c"),(0x31049,"6a0f")]:
        match(p+text_shift,ins)
    require(target(0x30c8e+text_shift)==0x30940+text_shift,"receipt reason")
    require(target(0xcfef1+delta)==0x14f000+physics and
            target(0xd0001+delta)==target(0xd008d+delta)==0xcfe20+delta,"impact to mask")
    for p,ins in [(0xcff28,"ff5254dc0d"),(0xcff40,"dc05"),(0xcffd0,"83f805"),
                  (0xcfff2,"dcc052dc86d0000000"),(0xd007c,"dc86d0000000"),(0xd032b,"dc05")]:
        match(p+delta,ins)
    limits=[]
    for p,ins in [(0x14fb04,"dc1d"),(0x14fb36,"dc1d"),(0x14fb68,"dc1d"),
                  (0x14fb82,"d81d"),(0x14fb9e,"dc1d"),(0x14fc00,"dc1d"),
                  (0x14fe88,"d815"),(0x14fecb,"dc0d")]:
        match(p+physics,ins)
        limits.append(real(p+physics+2,"<f" if ins.startswith("d8") else "<d"))
    return sha,dict(radius=real(0xcfd99+delta,"<f"),red=real(0x1715dc+signal),
                    base=real(0xcff42+delta),factor=real(0xcff2d+delta),expiry_ms=real(0xd032d+delta),
                    masks=masks,limits=limits,keys=KEYS)


def scenes(program,tables,root,ed,source=None,accept=True):
    ev,vd,goods,ms=[tables/name for name in ("evehicles.txt","vd.txt","merchandise.txt","Ms.txt")]
    game,constants=rules((source or root)/"king.exe",ed)
    text=ms.read_bytes()
    require(all(key.encode() in text for key in KEYS),"missing fine labels")
    p=subprocess.run([fleet_program(program),"--fleet",root,goods,ev],capture_output=True,timeout=15)
    require(not p.returncode and not p.stderr,(ed,p.stderr[:250]))
    values=list(map(int,p.stdout.split()))
    args=[program,"--data",root,"--goods",goods,"--vehicles",ev,"--offer","AUTO_MECCANO","21",
          "--solo","--pilot","--traffic","--signals","--patrols","--event","cancel@3"]
    p=subprocess.run(args,capture_output=True,timeout=15)
    require(p.returncode==3 and not p.stderr,(ed,p.stderr[:250]))
    trip=json.loads(p.stdout)
    road=trip["race"]["traffic"]
    require(trip["events"]==[[0,"offered"],[1,"accepted"],[1,"loaded"],[3,"forfeited"]],"short trip")
    result=dict(game=game,tech=digest(root/"vehicle.tech"),ev=digest(ev),vd=digest(vd),messages=digest(ms),
                constants=constants,signals=values[:6],series=values[6:16],contact=values[16:],
                start=[road["signals"]["rooms"],road["patrols"]["deployed"],road["law"]])
    check_trace(result)
    return result


def check_trace(result):
    c=result["constants"]
    require(c==dict(radius=200,red=830,base=1000,factor=5000,expiry_ms=180000,masks=[1,16,2,4,8,32],
                    limits=[.8,.8,-.8,1,1.5,.3,3,.000025],keys=KEYS),"original rules changed")
    rooms,police,law=result["start"]
    require([rooms,police]==[54,15] and law==dict(accidents=0,red_lights=0,red_entry=0,pending_micro=0,
            reasons=0,payments=0,spent_micro=0,last_message=0,last_micro=0,last_reasons=0),"initial police log")
    # Two axes on each of two channels. Phases 6..10 reverse the right of way.
    arms=4*rooms
    forbidden=arms//2*12
    red=c["red"]*10**6
    require(result["signals"]==[rooms,2,12*arms,forbidden,forbidden,red*forbidden],"B3D split or phase")
    masks=[]
    bits=0
    for bit in c["masks"]:
        bits|=bit
        masks.append(bits)
    crashes=7*(c["base"]+.25*c["factor"])*10**6
    require(result["series"]==[*masks,crashes,red,15,crashes+red],"wrong combined receipt")
    impulse,first,second,load,grid,remaining,speed,advance,resistance=result["contact"]
    require([load,grid,resistance]==[5218,7115,750000000] and [speed,advance]==[65417000,273000],
            "wrong load or free approach")
    # The first motor tick starts at rest. Its swept distance is shorter
    # than the product of the final speed and the duration of a tick.
    relative=12+min(speed,120*advance)/1e9
    force=relative/(1/load+1/grid)
    integrity=1-.02*(1-resistance/1e9)*force/grid
    require([impulse,first,second,remaining]==
            [round(force*1e3),round(force/load*1e6),round(force/grid*1e6),round(integrity*1e9)],
            "wrong reaction of racer and employee")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"fault.bits","fault.solid_edge","fault.heavy","book.priority","book.boundary","book.partial",
             "book.once","light.phases","pay.hud","pay.once","pay.receipt","patrol.timeout","patrol.police",
             "queue.first","queue.hold","queue.new","meet.stream","meet.driver","meet.police","meet.wall",
             "meet.blame","company.both","company.replay","follow.brake"}<=set(data["cases"]),"missing law cases")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    require(len(set(hashes))==6 and all(re.fullmatch("[0-9a-f]{64}",v) for v in hashes),"binaries")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    require(data["law"]==prior["firm"],"merchandise catalogue changed")
    for ed,result in data["results"].items():
        s=result["law"]
        baseline=prior["results"][ed]["firm"]
        require(all(s[k]==baseline[k] for k in ("ev","tech","vd","game")),"wrong edition")
        require(s["messages"]==ref.load(ref.EVIDENCE/"travel-reht2.json")["messages"],"wrong messages")
        check_trace(s)
    a,b=[data["results"][ed]["law"] for ed in ("steam","gog")]
    require(all(a[k]==b[k] for k in ("constants","signals","series","contact","start")),"edition drift")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/law-reht2.md"
                        and r["original"]=="evidence/law-original.md" for r in rows),"stale law cells")
