"""Independent freight contracts on one road, in-flight saves and driver profiles."""
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from compare_orders import TARGETS,digest,ref,require
from probe_incidents import image

RUN="encounter-20261225"
ATOMIC=216
CASES=("SHELL-10","SAVE-01","SAVE-02","SAVE-03","SAVE-04","FLOW-07",
       "HIT-12","HIT-13","HIT-14","HIT-15","ORDER-37","ORDER-38","ORDER-39",
       "RIVAL-31","RIVAL-32","RIVAL-33","FIRM-19","FIRM-20","MAP-12","HIRE-34",
       "HUD-29","SAVE-27","SAVE-28","FLOW-12")
MODES={"sim":CASES}


def verdict(case):
    return "internal"


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"encounter")


def profile_roundtrip(run,work):
    book=work/"drivers.rhtb"
    def menu(*options,error=None):
        return run("--profiles",book,*options,error=error)
    a=menu("--register","Иван","--settings",2,3,100,70,50,0,"--company-load",work/"before.rhtc",
           "--save-slot","склад")
    menu("--quick-load",error=b"missing_slot")
    b=menu("--load-slot","склад","--quick-save")
    c=menu("--company-load",work/"hit.rhtc","--quick-save")
    require(c["quick"]==3 and c["slots"]==a["slots"] and c["encounters"]["active"]==1,"quick slot")
    saved=digest(book)
    menu("--company-load",work/"hit.rhtc","--save-slot","склад",error=b"slot_occupied")
    cancelled=menu("--quick-load","--exit-to","menu","cancel")
    discard=menu("--quick-load","--exit-to","desktop","discard")
    require(digest(book)==saved,"abandoned exit published data")
    # Simulate another writer in the adapter's private staging directory.
    stage=work/"drivers.rhtb.writing"
    stage.mkdir()
    menu("--load-slot","склад","--quick-save",error=b"writer_busy")
    require(digest(book)==saved,"lost previous slot")
    stage.rmdir()
    d=menu("--quick-load","--exit-to","menu","save","--save-slot","удар")
    e=menu("--register","Лена")
    menu("--quick-load",error=b"missing_slot")
    menu("--load-slot","удар",error=b"missing_slot")
    menu("--delete-driver","Лена",error=b"incompatible_options")
    f=menu("--delete-driver","Лена","--confirm")
    require(d["slots"]==f["slots"] and f["active"]=="Иван" and f["settings"]==a["settings"] and
            e["active"]=="Лена" and e["settings"]==[0,0,100,100,100,100] and not e["slots"],"profile separation")
    menu("--load-slot","склад","--company-save",work/"earlier.rhtc")
    menu("--quick-load","--company-save",work/"resume.rhtc")
    menu("--load-slot","удар","--company-save",work/"named.rhtc")
    require(digest(work/"resume.rhtc")==digest(work/"hit.rhtc")==digest(work/"named.rhtc") and
            digest(work/"earlier.rhtc")==digest(work/"before.rhtc"),"slot contents")
    return dict(driver=f["active"],options=f["settings"],order=f["slots"],
                quick=[x["quick"] for x in (a,b,c,d,e,f)],exits=[x["screen"] for x in (cancelled,discard,d)],
                clock=[x["tick"] for x in (a,b,c,d)],unchanged=True)


def frame(doc):
    f=doc["firm"]
    driver,employee=f["map"]
    h,=f["haulers"]
    cab=f["cab"]
    require([driver["driver"],driver["carrier"],employee["driver"],employee["carrier"]]==[1,1,2,18] and
            driver["controlled"] and not employee["controlled"] and f["cash_micro"]==doc["balance_micro"],
            "driver map")
    def vehicle(m,b):
        return [m["variant"],m["xyz_mm"][0],m["speed_mm_s"],b["code"],b["ticket"],m["due"],
                b["quantity_micro"],b["integrity_ppb"],b["travel"]]
    return dict(tick=doc["tick"],owner=vehicle(driver,cab),staff=vehicle(employee,h),
                contact=f.get("encounters"),cash=doc["balance_micro"],credit=f["staff"][0]["remaining_mm"])


def scenes(program,tables,root,ed,source=None,accept=True):
    ev,vd,goods=[tables/name for name in ("evehicles.txt","vd.txt","merchandise.txt")]
    game=image((source or root)/"king.exe",ed)[0]
    with TemporaryDirectory() as temp:
        work=Path(temp)
        def file(name):
            return work/(name+".rhtc")
        p=subprocess.run([fleet_program(program),"--fleet",root,goods,ev,work],capture_output=True,timeout=12)
        require(not p.returncode and not p.stderr,(ed,p.stderr[:200]))
        physical=list(map(int,p.stdout.split()))
        def run(*options,error=None,status=0):
            args=[program,*map(str,options),"--data",root,"--goods",goods,"--vehicles",ev]
            p=subprocess.run(args,capture_output=True,timeout=12)
            if error:
                require(p.returncode and error in p.stderr,("expected rejection",error,p.stderr[:200]))
                return
            require(p.returncode==status and not p.stderr,(options[0],p.returncode,p.stderr[:200]))
            return json.loads(p.stdout)
        def play(name,prior,*options):
            return run("--garage",vd,"--firm","--company-load",file(prior),"--company-save",file(name),*options)
        def drive(name,prior,ticks):
            return frame(play(name,prior,"--drive",ticks,"N",0,0,"C"))
        before=drive("before","pair",4)
        hit=drive("hit","before",1)
        drive("single","pair",5)
        flip=frame(play("flip","hit","--exchange",2))
        play("back","flip","--exchange",2)
        slots=profile_roundtrip(run,work)
        rebound=drive("rebound","resume",2)
        drive("continuous","pair",7)
        same=[digest(file(x))==digest(file(y)) for x,y in
              (("hit","single"),("hit","back"),("rebound","continuous"))]
        def wait(name,start,ticks):
            row=play(name,start,"--wait-ticks",ticks)
            h,=row["firm"]["haulers"]
            require(h["delivered"]==1 and h["expired"]==0 and "cargo" not in h and h["town"]==10 and
                    not row["firm"].get("encounters",{}).get("active"),"receiver state")
            return row["balance_micro"]
        pay=[wait("done","hit",3000),wait("again","done",3000),wait("clean","pair",3005)]
        trip=("--offer","AUTO_MECCANO","21","--solo","--pilot","--event","cancel@1720","--panel","tab@0")
        run(*trip,"--company-load",file("pair"),error=b"finish_active_haul")
        z=run(*trip,"--company-load",file("staff"),"--company-save",file("aborted"),status=3)
        require(z["events"][-1]==[1720,"forfeited"] and not file("aborted").exists(),"cancelled trip")
        pins=[]
        for row in z["panel"]["frames"]:
            if row["tick"]%240==0:
                marker,=row["fleet"]
                require(marker[:3]==[2,72,1],"wrong employee pin")
                pins.append([row["tick"],round(marker[3]*1000),round(marker[4]*1000)])
        result=dict(game=game,ev=digest(ev),vd=digest(vd),tech=digest(root/"vehicle.tech"),
                    physical=physical,frames=[before,hit,flip,rebound],pay=pay,pins=pins,slots=slots,same=same)
        check_trace(result)
        return result


def check_trace(result):
    require(result["same"]==[True,True,True],"RHTC diverged across restarts or exchange")
    a,b,c,d=result["frames"]
    require([r["tick"] for r in (a,b,c,d)]==[2657,2658,2658,2660] and a["contact"] is None and
            b["contact"]==c["contact"]==d["contact"],"clock or repeated contact")
    t,u,force,first,second,m1,m2,resistance,product=result["physical"]
    require([t,u,m1,m2,resistance,product]==[2653,2658,6813,6993,750000000,26],"wrong mass or shipment")
    # Independent constant-speed solution on a level road. The employee
    # already moved one tick before the player took the other order.
    speed=50/3.6
    impulse=speed/(1/m1+1/m2)
    dv=[impulse/m for m in (m1,m2)]
    at=(3.116-2*1.23)*120/speed-5
    require(force==round(impulse*1000) and [first,second]==
            [round((1-v*.02*(1-resistance/1.e9))*1.e9) for v in dv],"loaded impulse or cargo loss")
    require(b["contact"]==dict(count=1,lost=0,active=1,tick=u,drivers=[1,18],
                               dv_mm_s=[round(v*1000) for v in dv],impulse_mNs=force,
                               normal_ppm=[-1000000,0],point_mm=[1230,0],time_ppm=round(at*1.e6)),
            "wrong contact details")
    require(a["owner"]==[64,0,0,301,25,14653,285440625,10**9,0] and
            a["staff"]==[72,2537,13889,102,11,14652,298828125,10**9,625000],"wrong loads")
    for role,damage in (("owner",first),("staff",second)):
        x,y,z=[f[role] for f in (a,b,d)]
        require(len(y)==len(z)==9 and x[0]==y[0]==z[0] and x[3:7]==y[3:7]==z[3:7] and
                x[8]<y[8]<z[8] and y[7]==z[7]==damage and x[1]>y[1]>z[1],"shipment drift or damage")
    for f in (b,d):
        require(f["staff"][1]-f["owner"][1]==2460 and f["owner"][2]==-f["staff"][2]<0,"interpenetration")
    require(b["owner"][2]==-round(dv[0]*1000) and b["owner"][1]==-round(dv[0]*(1-at)*1000/120) and
            b["owner"]==c["staff"] and b["staff"]==c["owner"],"wrong rebound or F4 transfer")
    for field in ("credit","cash"):
        require(a[field]>b[field]==c[field]>d[field],"wrong cost or credit")
    require(result["pay"]==[1969898441145,1969898441145,1970055176791] and result["pay"][0]>d["cash"],
            "missing or repeated damaged freight receipt")
    require(result["pins"]==[[i*240,x,274924] for i,x in
            enumerate((394464,392937,391410,389882,388355,386828,385300,383886))],"stale employee pin")
    require(result["slots"]==dict(driver="Иван",options=[2,3,100,70,50,0],order=[["удар",4],["склад",1]],
            quick=[0,2,3,3,0,3],exits=["road","desktop","menu"],clock=[2657,2657,2658,2658],
            unchanged=True),"profile or slot drift")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"pair_time","pair_momentum","pair_tie","cab_gap","cab_resume","cab_gate","cab_cut","cab_after",
             "cab_foreign","cab_bill","live_first","live_common","save_unit","loss_two","end_carry","end_relay",
             "end_cash","end_changed","book_sequence","book_rhtc","user_split","slot_fast","exit_once"}
            <=set(data["cases"]),"incomplete encounter checks")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    require(len(set(hashes))==6 and all(re.fullmatch("[0-9a-f]{64}",v) for v in hashes),"binaries")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    require(data["encounter"]==prior["firm"],"merchandise catalogue changed")
    for ed,result in data["results"].items():
        s=result["encounter"]
        baseline=prior["results"][ed]["firm"]
        require(all(s[k]==baseline[k] for k in ("ev","tech","vd","game")),"wrong edition")
        check_trace(s)
    a,b=[data["results"][ed]["encounter"] for ed in ("steam","gog")]
    require(all(a[k]==b[k] for k in ("physical","frames","pay","slots","pins")),"edition drift")
    if matrix:
        import profile_transfer
        profile_transfer.audit(ref.load(profile_transfer.REPORT),data)
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/encounter-reht2.md"
                        and r["original"]=="evidence/encounter-original.md" for r in rows),"stale encounter cells")
