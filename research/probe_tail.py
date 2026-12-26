"""Short articulated impacts using the physical road and the user's TECH and B3D."""
import json
import math
import re
import struct
import subprocess as sp
from pathlib import Path
from tempfile import TemporaryDirectory

from atomic_build import probe_program
from probe_depots import TARGETS, archived, digest, fingerprint, ref, require, supply
from probe_hitch import reference

RUN="tail-20261226"
ATOMIC=245
NAMES="41568c620c0934d58dc39a662db25e46109cc18a1930f756949073dfa1427efa"
CASES=tuple(f"{tag}-{i}" for tag,start,end in [
    ("HITCH",18,19),("HIT",19,25),("TRAFFIC",16,17),("OIL",12,14),
    ("HIRE",57,58),("ORDER",53,53),("SAVE",60,63),("FLOW",53,55)
] for i in range(start,end+1))
MODES={"sim":CASES}


def verdict(case):
    return "internal"


def fleet_program(program):
    return probe_program(program,"tail")


def tools(program):
    return {"trip":program.with_name("reht2_trip"+program.suffix)}


def geometry(program,root,ev):
    links,rigs=reference(root,ev)
    p=sp.run([fleet_program(program),"--catalogue",root],capture_output=True,timeout=30)
    require(not p.returncode and not p.stderr,("articulated contacts",p.returncode,p.stderr[:200]))
    rows=[list(map(int,line.split())) for line in p.stdout.splitlines()]
    require(len(rows)==len(rigs)==52,"incomplete TECH scan")
    zil=struct.unpack_from("<f",(root/"vehicle.tech").read_bytes(),57+21*2416+96)[0]
    for key,row in zip(rigs,rows):
        v=rigs[key]
        require(row[:3]==v[:3],("height",key))
        if v[2]!=8:
            require(len(row)==3,("inactive rear",key))
            continue
        # Independently calculated from wheel node locations, TECH
        # attachment points and the inelastic straight-line solution.
        span=(v[4]-v[5])*1.e-6
        offset=span-v[3]*1.e-6
        mass=v[11]*1.e-6+math.floor(v[10]*.85e-6+.5)
        impulse=24/(1/zil+1/mass)
        end=impulse/mass
        expected=[offset*1e6,span*1e6,mass,-(offset+1.23)*1e6,impulse*1e6,end*1e6,end*1e6,
                  12*mass*1e6,impulse*1e6,24*mass*1e6,v[8]]
        require(len(row)==14 and all(abs(x-y)<=.501 for x,y in zip(row[3:],expected)),
                ("axle, contact, speed or impulse",key,row,expected))
    require(all((rigs[a,b][2]==8)==bool(allowed) for _,_,a,b,allowed in links),"coupling restrictions")
    return rows,fingerprint(links)


# Gate, first contact, final contact, driver, body. No event or trajectory
# after the opening tick is passed to the executable.
STARTS={"0803":([158],43,39),"0103":([316,328,333],32,40),"0003":([165],30,39)}
END=575


def trip(program,root,tables,stock,gate,ticks,*options):
    args=[program,"--data",root,"--tables",tables,"--supply",stock,"--lite","--mute","--quality",2,
          "--world","--career",gate,"--seed",38,"--headless","--vehicle",21,"--free","--ticks",ticks,*options]
    p=sp.run(list(map(str,args)),capture_output=True,timeout=70)
    require(not p.returncode and not p.stderr,(gate,p.returncode,p.stderr[:200]))
    d=json.loads(p.stdout)
    require(d["career"]["board"]==d["company"]["clock"]==d["roadside"]["clock"],"desynchronised road")
    return d


def state(d):
    r=d["rig_contacts"]
    tail,=r["moving"]
    hits=[at for at,event in d["job"]["events"] if event=="fleet_contact"]
    return dict(last=r["last"],moves=tail,hits=hits,clock=d["company"]["clock"],
                position=[round(d[k]*1000) for k in ("x","y","speed")],
                gear=d["career"]["gear"],travelled=d["road"]["initial_mm"]+d["job"]["odometer_mm"])


def check_run(d,gate,accept):
    hits,driver,slot=STARTS[gate]
    r=d["rig_contacts"]
    out=state(d)
    events=hits if accept else hits[:1]
    require(d["impacts"]==r["pairs"]==r["rears"]==len(events) and not r["tanks"] and not r["both"]
            and out["hits"]==events and r["last"][:5]==[events[-1],1,driver,0,1],"wrong contact or part")
    worker,=[a for a in d["career"]["workers"] if a["driver"]==driver]
    t=out["moves"]
    require(t["driver"]==driver and t["slot"]==slot and worker["ticket"] and
            worker["integrity"]==1000000 and t["integrity_ppb"]==1000000000 and not t["lit"] and
            not d["job"]["cargo"] and d["company"]["cash"]==40000000000,"wrong vehicle, damage or balance")
    impulse,a,b=out["last"][5:]
    require(min(impulse,a,b)>0 and abs(impulse*1000/d["job"]["mass_kg"]-a)<.7,"first impulse")
    return out


def reload_state(d,original):
    current=state(d)
    event=d["career"]["log"][0]
    require([event[k] for k in ("x","y","speed")]==original["position"] and
            event["gear"]==original["gear"] and event["mm"]==original["travelled"] and
            current["gear"]==original["gear"],"wrong opening cab")
    require(event["action"]=="resume" and not d["impacts"] and not current["hits"]
            and current["clock"]==original["clock"]+1 and current["last"]==original["last"],"spurious second crash")
    x,y,v=original["position"]
    xx,yy,vv=current["position"]
    require(abs(math.hypot(xx-x,yy-y)-v/120)<2 and abs(vv-v)<100 and
            abs(original["moves"]["angle_urad"]-current["moves"]["angle_urad"])<10000 and
            current["travelled"]>original["travelled"],"lost joint, position, gear or speed")
    return current


def scenes(program,tables,root,ed,source=None,accept=False):
    ev=tables/"evehicles.txt"
    rows,links=geometry(program,root,ev)
    exe=tools(program)["trip"]
    with TemporaryDirectory(prefix="reht2-tail-") as tmp:
        folder=Path(tmp)
        stock=folder/"stock.rhto"
        stock.write_bytes(supply(list(archived(ed)),tables/"merchandise.txt")[0])
        data=dict(rows=rows,links=links,stock=digest(stock),tech=digest(root/"vehicle.tech"),
                  trucks=digest(root/"COMMON"/"TRUCKS.B3D"),ev=digest(ev),visits={})
        for gate,(hits,driver,slot) in STARTS.items():
            first=hits[0]
            cut,full,tail,snapshot=[folder/k for k in ("cut","whole","resume","company")]
            opening=["--population","--keys-at",1,"UP"]
            extra=["--run-save",full,"--company-save",snapshot] if accept else []
            run=lambda ticks,*args:trip(exe,root,tables,stock,gate,ticks,*args)
            whole=run(END if accept else first,*opening,*extra)
            record=check_run(whole,gate,accept)
            if accept:
                require(snapshot.read_bytes()[:8]==b"RHTC\x11\0\0\0","missing RHTC v17")
                before=run(first-1,*opening,"--run-save",cut)
                require(not before["impacts"] and not before["rig_contacts"]["pairs"],"premature contact")
                replay=run(END-first+1,"--run-load",cut,"--run-save",tail)
                require(replay["resumed"]==first-1 and full.read_bytes()==tail.read_bytes() and
                        check_run(replay,gate,True)==record,"RHTK split through collision")
                saved=run(1,"--company-load",snapshot,"--keys-at",1,"UP")
                data["visits"][gate]=[record,reload_state(saved,record)]
            else:
                data["visits"][gate]=[record]
                break
        return data


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and fingerprint(data["cases"])==NAMES,
            "wrong tail cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"tail binaries")
    old=ref.load(ref.EVIDENCE/"hitch-reht2.json")
    require(data["tail"]==old["hitch"],"different goods")
    for ed,result in data["results"].items():
        require(set(result)=={"tail"},"unexpected scene")
        group=result["tail"]
        source=old["results"][ed]["hitch"]
        require(set(group)=={"tech","trucks","stock","ev","links","rows","visits"} and
                all(group[k]==source[k] for k in ("tech","trucks","stock","ev")) and
                group["links"]==source["fleet"]["catalog"],"changed inputs")
        require(fingerprint(group["rows"])=="f556465aee630e3140b39b6f08ac23755750d144a253b84134f47c74dec34033",
                "unexpected geometry, mass or impulse")
        require(fingerprint(group["visits"])=="be4a11d4a6b1ad1a1050bd2b4aa110d81d470ec422e5a50b80c41aa81501f2f0",
                "changed impacts or reload")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/tail-reht2.md"
                        and r["original"]=="evidence/tail-original.md" for r in rows),"stale tail cells")
