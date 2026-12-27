"""Select related atomic tests and optional short data-driven scenes by coverage ID."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
import math
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory
import time

from compare_radio import fingerprint
from compare_race import ARCHIVE,TARGETS,digest,ref,require
from probe_atlas import SLIDES,roads,surfaces,switches,templates
import probe_shortcuts as cuts
import probe_circuit as ring
import probe_stations as stations
import probe_devices as devices
import probe_wheels as wheels
import probe_depots as depots
import probe_manifest as manifest
import probe_hitch as hitch
import probe_oil as oil
import probe_streak as streak
import probe_firm as firm
import probe_economy as economy
import probe_haulage as haulage
import probe_swap as swap
import probe_encounter as encounter
import probe_law as law
import probe_intervention as intervention
import probe_commerce as commerce
import probe_weather as weather
import probe_visual as atlas
import probe_roam as roam
import probe_journey as journey
import probe_shift as shift
import probe_dispatch as dispatch
import probe_continuity as continuity
import probe_waybill as waybill
import probe_handover as handover
import probe_field as field
import probe_lamps as lamps
import probe_menu as menu
import probe_soundscape as soundscape
import probe_pursuit as pursuit
import probe_roadside as roadside
import probe_access as access
import probe_video as video
import probe_sport as sport
import probe_display as display
import probe_population as population
import probe_relay as relay
import probe_tail as tail
import probe_crossing as crossing
import probe_onboard as onboard
import probe_competition as competition

REPORT=ref.EVIDENCE/"travel-reht2.json"
EDITIONS=("steam","gog")
CASES=["TRAFFIC-13",*(f"MAP-{i:02}" for i in range(1,10)),"HUD-23"]
LABELS={"TRAFFIC-13":"rockfall","MAP-06":"rockfall|travel","HUD-23":"travel"}
LABELS.update({key:"travel" for key in CASES if key not in LABELS})
RUN="travel-20261225"
FLEET_PROBES=dict(devices=devices,wheels=wheels,depots=depots,manifest=manifest,hitch=hitch,oil=oil,streak=streak,firm=firm,economy=economy,haulage=haulage,swap=swap,encounter=encounter,law=law,intervention=intervention,commerce=commerce,weather=weather,atlas=atlas,roam=roam,journey=journey,shift=shift,dispatch=dispatch,continuity=continuity,menu=menu,soundscape=soundscape,pursuit=pursuit,roadside=roadside,access=access,video=video,sport=sport,display=display,population=population,relay=relay,tail=tail,crossing=crossing,onboard=onboard,competition=competition)
REPORTS={RUN:"travel",cuts.RUN:"shortcuts",ring.RUN:"ring",stations.RUN:"stations",
         **{probe.RUN:name for name,probe in FLEET_PROBES.items()}}
# The historical race study already uses dispatch-reht2.json.
REPORTS[dispatch.RUN]="road-fleet"
REPORTS[waybill.RUN]="waybill"
REPORTS[handover.RUN]="handover"
REPORTS[field.RUN]="field"
REPORTS[lamps.RUN]="lamps"
LABELS.update({key:"shortcuts" for key in cuts.CASES})
LABELS["CUT"]="shortcuts"
LABELS.update({key:"circuit" for key in [*ring.CASES,"RING"]})
LABELS.update({key:"stations" for key in [*stations.CASES,"FUEL","SERVICE"]})
LABELS.update(POWER="fuel",COMPANY="company")
for name,probe in FLEET_PROBES.items():
    identifiers=probe.SCENARIOS if name in {"atlas","roam"} else probe.CASES
    LABELS.update({key:name for key in [*identifiers,name.upper()]})
LABELS.update(ROOM="roam",SEG="roam",WORLD="roam")
LABELS.update(MAT="atlas",PACK="atlas",TRUCK="atlas",CAB="atlas",MAP3="atlas",TECH="atlas")
LABELS["NET"]="sport"
LABELS["WX"]="weather"
LABELS['SOUND']='soundscape'
LABELS['SOUND-07']='weather|soundscape'
LABELS['SERVICE-08']='wheels|onboard'
LABELS.update(DUO="manifest",BULK="oil",LINK="hitch",RIG="hitch")
LABELS["VEHICLE"]="devices|fuel|stations|company|circuit|patrol|radar|hud"
LABELS["PATROL"]="patrol"
LABELS["RADAR"]="radar"
LABELS["HUD"]="hud"
MINIMUM={**{name:probe.ATOMIC for name,probe in FLEET_PROBES.items()},"hud":38,"radar":14,"patrol":47,"fuel":76,"company":30,"stations":stations.ATOMIC,"rockfall":52,"travel":34,"shortcuts":49,"circuit":ring.ATOMIC}


# These legacy binaries share broad CTest labels (race, traffic, radio).
# Use the narrow batch labels for --isolate so no extra tests are selected.
NATIVE={
    "warehouse":8,"steering":33,"freight":65,"race":99,"roadworks":43,"incident":48,"congestion":41,
    "departure":31,"signals":23,"traffic_path":73,"traffic":29,"rival_motion":19,
    "dealer":18,"market":14,"radio":19,"navigation":31,"handover":handover.ATOMIC,"field":field.ATOMIC,"lamps":lamps.ATOMIC,
}
MINIMUM.update(NATIVE)
LABELS.update({name.upper():name for name in NATIVE})
LABELS.update({key:"handover" for key in handover.CASES})
LABELS.update({key:"field" for key in field.CASES})
LABELS["HUD-05"]="lamps"
for key in menu.MODES["arcade"]:
    if key not in menu.CASES:
        LABELS[key]=(LABELS[key]+"|" if key in LABELS else "")+"menu"
LABELS["ORDER"]="manifest|depots|warehouse|steering|freight"
for n in (5,7,8,12,13,14):
    LABELS[f"ORDER-{n:02}"]="freight"
LABELS["CAREER"]=LABELS["ORDER"]+"|field|handover|continuity|dispatch|race|rival_motion|streak|firm|economy|haulage|swap|encounter|law|intervention|pursuit|roadside|access|commerce|company|dealer|market|hud|circuit|population|relay|tail|crossing|competition"
LABELS["ROADS"]="traffic|traffic_path|signals|departure|congestion|incident|roadworks|rockfall|patrol"
LABELS["VISUAL"]="population|display|menu|video|atlas|roam|journey|weather|access|sport"
LABELS["ATOMIC"]="|".join(sorted(MINIMUM))


def validate_slides(gates,result,requests):
    require(result["profile"]=="rock-scan-v1" and result["walls"]==22767 and
            [{k:v for k,v in row.items() if k!="length_mm"} for row in result["atlas"]]==gates,
            "B3D frames, WAY or signs differ")
    lengths={g["site"]:g["length_mm"] for g in result["atlas"]}
    samples=result["samples"]
    require(len(samples)==len(requests),"truncated scan")
    for row,(tick,action,i,d,side,speed,_) in zip(samples,requests):
        hit=action==i
        through=i==6 and not hit
        require([row[k] for k in ("tick","active","site","direction","lateral_mm","frame","hit","closed","legal")]==
                [tick,action,i,d,side,int(hit),int(hit),int(hit and i==6),[int(through)]*2],"wrong portal")
        if hit:
            require(0<row["travel_mm"]<lengths[i]+24000 and 0<row["delta_mm_s"]<=speed and
                    0<=row["integrity_ppb"]<10**9,"no impact")
        else:
            require(row["travel_mm"]==lengths[i]+24000 and row["delta_mm_s"]==0 and
                    row["integrity_ppb"]==10**9,"ghost contact")
    return [dict(site=r["site"],direction=r["direction"],mm=r["travel_mm"],loss=r["delta_mm_s"],
                 integrity=r["integrity_ppb"]) for r in samples if r["hit"]]


def scan_rocks(query,gates):
    def rock(rows,*args,seed=10):
        flat=[x for r in rows for x in r]
        return query("--rock-scan",[seed,len(rows),*flat],*args)
    requests=[(0,a,i,d,0,18000,500) for i in SLIDES for d in (1,-1) for a in (0,i,0)]
    result=rock(requests)
    hits=validate_slides(gates,result,requests)
    choices=result["alternatives"]
    require(len(choices)==208 and all(c[0]==181 and c[5]!=c[6] and c[7]>0 for c in choices),"missing detour costs")
    path=[(t,-1,6,d,0,18000,500) for t,d in [(71999,1),(72000,1),(72001,-1),(173999,-1),(174000,-1),(240000,1)]]
    long=rock(path)["samples"]
    require([r["hit"] for r in long]==[0,1,1,1,0,0] and long[1]["next"]==174000,"clock did not switch")
    with TemporaryDirectory() as temp:
        file=Path(temp)/"world.rhtw"
        early=rock(path[:2],"--save",file)["samples"]
        late=rock(path[2:],"--resume",file,seed=73)["samples"]
        require(early+late==long and file.stat().st_size==296,"restart drift")
        snapshot=digest(file)
    return dict(atlas=gates,tests=len(result["samples"]),hits=hits,trace=fingerprint(result["samples"]),
                snapshot=snapshot,clock=fingerprint(long),alternatives=len(choices))


def drives(query,vehicles):
    def drive(site,setup,stop=1450,lift=0,activate=24):
        r=query("--works-scan",[site,stop,lift,len(setup),*(v for row in setup for v in row),activate if site else 0],
                "--vehicles",vehicles)
        require(not r["contacts"] and not r["contact_ticks"] and all(
            c[8] for f in r["samples"] for c in f[2:]),"collision or despawn")
        return r
    forks=[]
    for link,at,goal,normal,diversion in [(158,33529,0,162,157),(171,30000,2,175,170)]:
        for active,target in ((0,normal),(6,diversion)):
            r=drive(active,[[28,link,at,goal,6000]])
            path=list(dict.fromkeys(frame[2][1] for frame in r["samples"]))
            require(path[:2]==[link,target] and r["detours"]==int(bool(active)),"missed fork")
            forks.append(path[:2])
    paired=drive(6,[[28,180,13000,2,12000],[28,169,50000,0,12000]],4300,2050,120)
    samples={v[0]:v[1:] for v in paired["samples"]}
    require(not paired["detours"] and samples[1908][0]==6 and samples[2050][0]==0 and
            [(c[1],c[4]) for c in samples[1908][1:]]==[(180,0),(169,0)] and
            [(c[1],c[2]) for c in samples[3000][1:]]==[(181,1),(181,-1)] and
            all(c[4]>0 and c[1]!=181 for c in samples[4300][1:]),"queue or reopening")
    return dict(forks=forks,halt=[c[3] for c in samples[1908][1:]],trace=fingerprint(paired["samples"]))


def substitutions(rows):
    for key,text in rows:
        value="-"
        if "%s" in text:
            value="sIvan"
            text=text.replace("%s","Ivan")
        elif "%g" in text:
            value="g42.5"
            text=text.replace("%g","42.5")
        elif "%d" in text:
            value="d3"
            text=text.replace("%d","3")
        yield key,value,text.replace("%%","%")


def probe_map(query,points,counts,bounds,file):
    expected=list(substitutions(templates(file)))
    commands=[f"{i*480} msg {k} {v}" for i,(k,v,_) in enumerate(expected)]
    script=["30000 tab","30000 pose -2992.5 -4615 20 0","30001 goal 664","30060 wait",
            "30120 goal 33","30121 clear","30122 filter 1","30123 filter 255","30124 tab",
            "30125 pose 445 -1550 150 1.57079633","30126 pose 445 -1550 180 -1.57079633",
            "30127 car 9 10 5 445 -1550 150","30128 car 11 77 3 -2992 -4615 20","30129 follow 11",
            "30130 dismiss 11","30131 tab","30132 tab","71999 pose -2992 -4615 20 0",
            "72000 wait","72001 p","72002 p","72003 tab","72004 pose 50 -1850 170 0",
            "72600 volume 0","72601 site 0","72602 pause","72603 wait"]
    result=query("--map-scan",[len(commands)+len(script),*commands,*script],"--messages",file)
    require(result["profile"]=="map-v1" and result["bounds_mm"]==bounds and result["places"]==points
            and result["messages"]==len(expected),"WAY anchor mismatch")
    frames=result["frames"]
    require(len(frames)==len(commands)+len(script),"truncated panel trace")
    texts={}
    for i,(key,_,text) in enumerate(expected):
        frame=frames[i]
        require(frame["current"]==[i+1,480*i,key,text,0] and frame["signals"]==i+1 and
                frame["unread"]==min(8,i+1) and not frame["pending"] and not frame["dropped"],key)
        texts[key]=fingerprint(frame["current"])
    f=frames[len(commands):]
    require(f[0]["pins"]==183 and f[6]["pins"]==34 and [f[i]["mode"] for i in [0,8,15,16]]==[1,2,0,1] and
            abs(f[8]["zoom"]-2*f[0]["zoom"])<1e-10,"map cycle / filter")
    for j in (1,9,10,17,22):
        _,_,x,y,z,_=script[j].split()
        x,y,z=map(float,(x,y,z))
        expected_xy=[400,300]
        if f[j]["mode"]==1:
            for a,pos in enumerate((x,y)):
                expected_xy[a]+=(1-2*a)*(pos-(bounds[0][a]+bounds[1][a])/2000)*f[j]["zoom"]
        # The independent WAY bounds are rounded to the nearest millimetre.
        tolerance=math.sqrt(2)*.0005*f[j]["zoom"]+1e-7
        require(math.dist(f[j]["player"][:3],[*expected_xy,z])<=tolerance and f[j]["player"][4],("projection",j,expected_xy,f[j]["player"]))
    require(f[9]["player"][3]==12 and f[10]["player"][3]==4 and f[2]["target"]=="node_store_0900" and
            f[4]["target"]=="mapBenzo_ac" and not f[5]["target"] and [f[i]["blink"] for i in (2,3,4,5)]==
            [1,0,1,0],"target or heading")
    require([r[:3] for r in f[13]["fleet"]]==[[9,10,5],[11,77,3]] and f[13]["focus"]==11 and
            f[13]["fleet"][1][3:]==[400,300,1] and len(f[14]["fleet"])==1 and not f[14]["focus"],"fleet handover")
    require(not f[17]["event"] and f[18]["event"]=="OBST_AC_1" and f[18]["visible"] and
            f[18]["current"][2]=="ROCKFALL" and not f[21]["visible"] and f[22]["visible"] and
            not f[24]["event"] and not f[24]["visible"] and f[24]["current"][2]=="ROAD_OPEN","road alert")
    require(f[19]["current"][4] and f[20]["current"][0]==56 and not f[23]["current"] and
            f[-1]["signals"]==f[18]["signals"]==57 and f[-1]["tick"]==72602 and
            len(result["history"])==8 and not f[-1]["dropped"],"pager read/expiry/mute")
    return dict(bounds=bounds,counts=counts,nodes=fingerprint(points),steps=len(script),signals=f[-1]["signals"],
                messages=texts,trace=fingerprint(f))

def short_order(program,root,tables):
    # The world clock is already close to the test boundary. Do not fast
    # forward the truck or supply the selected obstacle, place or debit.
    args=[program,"--data",root,"--goods",tables/"merchandise.txt","--vehicles",tables/"evehicles.txt",
          "--offer","AUTO_MECCANO","21","--race","--traffic","--roadworks","--pilot","--seed","10",
          "--messages",tables/"Ms.txt","--panel","tab@0","--panel","p@650",
          "--world-tick","71880","--event","cancel@1250"]
    p=subprocess.run(args,capture_output=True,timeout=20)
    require(p.returncode==3 and not p.stderr,("unexpected order status",p.stderr[:150]))
    row=json.loads(p.stdout)
    frames={r["tick"]:r for r in row["panel"]["frames"]}
    require(row["tick"]==1250 and row["events"][-1]==[1250,"forfeited"] and
            frames[1]["target"]=="0900" and not frames[1]["event"] and
            frames[120]["event"]=="OBST_AC_1" and frames[120]["current"][2]=="ROCKFALL" and
            frames[120]["signals"]==2 and frames[600]["current"] is None and
            frames[650]["current"][4] and frames[650]["signals"]==2 and frames[1130]["current"] is None and
            frames[1250]["current"][2]=="FORFEIT" and frames[1250]["target"] is None,
            "world, hazard, pause or forfeit mismatch")
    return dict(ticks=1250,alert=120,expiry=600,read=650,reason="FORFEIT",signals=frames[1250]["signals"],
                history=fingerprint(row["panel"]["history"]))


def scenes(program,tables,root,ed,groups,source=None,accept=False):
    def query(mode,fields,*options):
        request=(" ".join(map(str,fields))+"\n").encode()
        raw=subprocess.run([program,mode,"--data",root,*options],input=request,capture_output=True,timeout=20)
        require(not raw.returncode and not raw.stderr,(ed,mode,raw.stderr[:250]))
        return json.loads(raw.stdout)
    evidence={}
    if "competition" in groups:
        evidence["competition"]=competition.scenes(program,tables,root,ed,source,accept)
    if "onboard" in groups:
        evidence["onboard"]=onboard.scenes(program,tables,root,ed,source,accept)
    if "crossing" in groups:
        evidence["crossing"]=crossing.scenes(program,tables,root,ed,source,accept)
    if "tail" in groups:
        evidence["tail"]=tail.scenes(program,tables,root,ed,source,accept)
    if "relay" in groups:
        evidence["relay"]=relay.scenes(program,tables,root,ed,source,accept)
    if "population" in groups:
        evidence["population"]=population.scenes(program,tables,root,ed,source,accept)
    if "display" in groups:
        evidence["display"]=display.scenes(program,tables,root,ed,source,accept)
    if "sport" in groups:
        evidence["sport"]=sport.scenes(program,tables,root,ed,source,accept)
    if "video" in groups:
        evidence["video"]=video.scenes(program,tables,root,ed,source,accept)
    if "access" in groups:
        evidence["access"]=access.scenes(program,tables,root,ed,source,accept)
    if "roadside" in groups:
        evidence["roadside"]=roadside.scenes(program,tables,root,ed,source,accept)
    if "pursuit" in groups:
        evidence["pursuit"]=pursuit.scenes(program,tables,root,ed,source,accept)
    if "soundscape" in groups:
        evidence["soundscape"]=soundscape.scenes(program,tables,root,ed,source,accept)
    if "menu" in groups:
        evidence["menu"]=menu.scenes(program,tables,root,ed,source,accept)
    if "continuity" in groups:
        evidence["continuity"]=continuity.scenes(program,tables,root,ed,source,accept)
    if "dispatch" in groups:
        evidence["dispatch"]=dispatch.scenes(program,tables,root,ed,source,accept)
    if "shift" in groups:
        evidence["shift"]=shift.scenes(program,tables,root,ed,source,accept)
    if "journey" in groups:
        evidence["journey"]=journey.scenes(program,tables,root,ed,source,accept)
    if "roam" in groups:
        evidence["roam"]=roam.scenes(program,tables,root,ed,source,accept)
    if "atlas" in groups:
        evidence["atlas"]=atlas.scenes(program,tables,root,ed,source,accept)
    if "swap" in groups:
        evidence["swap"]=swap.scenes(program,tables,root,ed,source,accept)
    if "weather" in groups:
        evidence["weather"]=weather.scenes(program,tables,root,ed,source,accept)
    if "commerce" in groups:
        evidence["commerce"]=commerce.scenes(program,tables,root,ed,source,accept)
    if "intervention" in groups:
        evidence["intervention"]=intervention.scenes(program,tables,root,ed,source,accept)
    if "law" in groups:
        evidence["law"]=law.scenes(program,tables,root,ed,source,accept)
    if "encounter" in groups:
        evidence["encounter"]=encounter.scenes(program,tables,root,ed,source,accept)
    if "haulage" in groups:
        evidence["haulage"]=haulage.scenes(program,tables,root,ed,source,accept)
    if "economy" in groups:
        evidence["economy"]=economy.scenes(program,tables,root,ed,source,accept)
    if "firm" in groups:
        evidence["firm"]=firm.scenes(program,tables,root,ed,source,accept)
    if "streak" in groups:
        evidence["streak"]=streak.scenes(program,tables,root,ed,source,accept)
    if "oil" in groups:
        evidence["oil"]=oil.scenes(program,tables,root,ed,source,accept)
    if "hitch" in groups:
        evidence["hitch"]=hitch.scenes(program,tables,root,ed,source,accept)
    if "manifest" in groups:
        evidence["manifest"]=manifest.scenes(program,tables,root,ed,source,accept)
    if "depots" in groups:
        evidence["depots"]=depots.scenes(program,tables,root,ed,source,accept)
    if "wheels" in groups:
        evidence["wheels"]=wheels.scenes(program,tables,root,ed,source)
    if "devices" in groups:
        evidence["devices"]=devices.scenes(program,tables,root,ed,source)
    if "stations" in groups:
        evidence["stations"]=stations.scenes(program,tables,root,ed,source,accept)
    if "circuit" in groups:
        evidence["ring"]=ring.scenes(program,tables,root,ed,source,accept)
    if "shortcuts" in groups:
        evidence["cuts"]=cuts.scenes(program,tables,root,ed,source)
    if set(groups)<={*FLEET_PROBES,'circuit','shortcuts','stations','fuel','company','radar','hud','patrol'}:
        return evidence
    points,counts,region,gates=roads(root/"ENV")
    if "travel" in groups:
        evidence["map"]=probe_map(query,points,counts,region,tables/"Ms.txt")
    if "rockfall" in groups:
        surfaces(root/"ENV",gates)
        evidence["source"]=switches(source or root,ed)
        evidence["rocks"]=scan_rocks(query,gates)
        evidence["driving"]=drives(query,tables/"evehicles.txt")
        if "travel" in groups:
            evidence["order"]=short_order(program,root,tables)
    return evidence


def narrow(group):
    return "batch_"+group if group in NATIVE else group


def batch_runner(build,config):
    path=build/f"quick-{config}.runner"
    if not path.is_file():
        return []
    args=path.read_text(encoding="utf8").splitlines()
    require(args and all(args),"empty CTest emulator argument")
    return args


def check_index(build,config):
    """Check all commands and emulator arguments without running any test again."""
    runner=batch_runner(build,config)
    index=build/f"quick-{config}.tsv"
    require(index.is_file(),"missing native batch index")
    paths={}
    def canonical(path):
        # CTest repeats the same executable for every scenario. Avoid walking
        # each path thousands of times on a mounted checkout.
        if path not in paths:
            paths[path]=Path(path).resolve()
        return paths[path]
    mapped={g:set() for g in MINIMUM}
    for line in index.read_text(encoding="utf8").splitlines():
        group,path,case=line.split("\t")
        require(group in mapped,("unknown group",group))
        key=(canonical(path),case)
        require(key not in mapped[group],("duplicate",group,case))
        mapped[group].add(key)
    raw=subprocess.check_output(["ctest","--test-dir",build,"-C",config,"--show-only=json-v1","-L","^atomic$"],
                                timeout=30)
    labels={narrow(g):set() for g in mapped}
    registered=set()
    for test in json.loads(raw)["tests"]:
        command=test.get("command",[])
        require(len(command)==len(runner)+2 and command[:-2]==runner,
                ("missing atomic target or mismatched emulator",test["name"]))
        key=canonical(command[-2]),command[-1]
        require(key not in registered,("duplicate CTest registration",test["name"]))
        registered.add(key)
        for prop in test["properties"]:
            if prop["name"]=="LABELS":
                for label in prop["value"]:
                    if label in labels:
                        labels[label].add(key)
    def compare(a,b,name):
        diff=a^b
        require(not diff,(name,"index drift",sorted((p.name,k) for p,k in diff)[:4]))
    compare(registered,set().union(*mapped.values()),"atomic")
    for g,cases in mapped.items():
        compare(cases,labels[narrow(g)],g)
        require(len(cases)>=MINIMUM[g],("incomplete group",g))
    print("Index",len(registered),"atomic cases in",len(mapped),"groups, identical to CTest")


def grouped(build,config,groups,jobs,report_groups=None):
    index=build/f"quick-{config}.tsv"
    if not index.is_file():
        return None  # Older trees without a batch index still work through CTest.
    runner=batch_runner(build,config)
    programs={}
    owners={}
    reported=set()
    resolved={}
    counts={group:0 for group in groups}
    for line in index.read_text(encoding="utf-8").splitlines():
        group,path,name=line.split("\t")
        if group not in counts:
            continue
        if path not in resolved:
            resolved[path]=Path(path).resolve()
        program=resolved[path]
        require(build in program.parents and (program.stem=="test_"+group or (group=="travel" and program.stem=="test_company")
                or (group=="fuel" and program.stem=="test_transmission")) and
                re.fullmatch(r"[a-z0-9_.]+",name),"invalid native test index")
        cases=programs.setdefault(program,[])
        key=program,name
        labels=owners.setdefault(key,set())
        require(group not in labels,"duplicate test")
        if not labels:
            cases.append(name)
        labels.add(group)
        if report_groups and group in report_groups:
            reported.add(key)
        counts[group]+=1
    for group,n in counts.items():
        require(n>=MINIMUM[group],f"reconfigure incomplete test index for {group}")
    def run(program):
        remaining=programs[program]
        errors=[]
        deadline=time.monotonic()+30
        # A CHECK may terminate a fixture early. Run only the unstarted
        # tail, never repeat a passed case or turn a failure into success.
        while remaining:
            left=deadline-time.monotonic()
            if left<=0:
                errors.append(f"{program.name}: batch time limit")
                break
            try:
                p=subprocess.run([*runner,program,"--batch",*remaining],capture_output=True,timeout=left)
            except (OSError,subprocess.TimeoutExpired) as exc:
                errors.append(f"{program.name}: {exc}")
                break
            output=p.stderr.splitlines()
            ran=[row[8:].decode("ascii","replace") for row in output if row.startswith(b"running ")]
            valid=ran==remaining and p.stdout.strip()==f"passed {len(remaining)}".encode()
            if not p.returncode and valid:
                break
            last=ran[-1] if ran else "(startup)"
            details=b"\n".join(row for row in output if not row.startswith(b"running "))
            errors.append(f"{program.name} at {last}, exit {p.returncode}\n{details.decode('utf8','replace')[-500:]}")
            if p.returncode!=1 or not ran or ran!=remaining[:len(ran)]:
                break
            remaining=remaining[len(ran):]
            if remaining and len(errors)>=12:
                errors.append(f"{program.name}: {len(remaining)} unstarted after 12 failures")
                break
        return "\n".join(errors)
    # A single failed binary must not hide independent failures. Preserve
    # index order for diagnostics even when worker completion order differs.
    if len(programs)==1 or jobs==1:
        failures=list(filter(None,map(run,programs)))
    else:
        with ThreadPoolExecutor(max_workers=min(jobs,len(programs))) as pool:
            failures=list(filter(None,pool.map(run,programs)))
    if failures:
        raise RuntimeError("Failed atomic programs:\n"+"\n".join(failures))
    total=len(owners)
    print("Atomic",",".join(groups),total,"passed in",len(programs),"process" if len(programs)==1 else "processes")
    if report_groups:
        require(set(report_groups)<=set(groups) and reported,"empty or unknown report group")
        print("Selected",",".join(report_groups),len(reported),"of",total,"for external checks")
        return len(reported)
    return total


def atomic(build,config,groups,jobs,compile_targets,with_data,isolate=False,*,with_atomic=False):
    report_groups=groups if with_atomic else None
    if with_atomic:
        require(with_data and not isolate,"--with-atomic requires native batch execution")
        groups=sorted(MINIMUM)
    if compile_targets:
        selected=set(groups)
        targets=[]
        if with_atomic:
            targets.append("quick_atomic_data")
            selected.clear()
        if not with_data:
            for label,target in (("ATOMIC","quick_atomic"),("CAREER","quick_career"),
                                 ("ORDER","quick_orders"),("ROADS","quick_roads")):
                batch=set(LABELS[label].split("|"))
                if batch<=selected:
                    selected-=batch
                    targets.append(target)
        for group in sorted(selected.intersection(NATIVE)):
            selected.remove(group)
            targets.append("test_"+group)
        vehicle=set(LABELS["VEHICLE"].split("|"))
        if vehicle<=selected and not with_data:
            selected-=vehicle
            targets.append("quick_vehicle")
        for name in ("patrol","radar","hud"):
            if name in selected:
                selected.remove(name)
                targets.append("test_"+name)
        for name in sorted(selected.intersection(FLEET_PROBES)):
            selected.remove(name)
            targets.append(f"quick_{name}_data" if with_data else "test_"+name)
        if "fuel" in selected:
            selected.remove("fuel")
            targets.append("quick_power")
        if "company" in selected:
            selected.remove("company")
            if "travel" not in selected:
                targets.append("test_company")
        if "stations" in selected:
            selected.remove("stations")
            targets.append("quick_stations_data" if with_data else "test_stations")
        if "circuit" in selected:
            selected.remove("circuit")
            targets.append("quick_ring_data" if with_data else "test_circuit")
        if "shortcuts" in selected:
            selected.remove("shortcuts")
            targets.append("quick_cuts_data" if with_data else "test_shortcuts")
        if len(selected)>1:
            targets.append("quick_travel_data" if with_data else "quick_travel")
        elif "travel" in selected:
            targets.append("quick_map_data" if with_data else "quick_map")
        elif "rockfall" in selected:
            targets.append("quick_slide_data" if with_data else "test_rockfall")
        # Old CMake trees may not know a new aggregate target, even if
        # individual test names have not changed. Refresh them just once.
        index=build/f"quick-{config}.tsv"
        if (build/"CMakeCache.txt").is_file() and index.is_file():
            known=Counter(row.partition("\t")[0] for row in index.read_text(encoding="utf8").splitlines())
            directory=build/"CMakeFiles"/"TargetDirectories.txt"
            missing=False
            if directory.is_file():
                names={Path(p).stem for p in directory.read_text(encoding="utf8").splitlines()}
                missing=not set(targets)<=names
            if missing or any(known[g]<MINIMUM[g] for g in groups):
                subprocess.run(["cmake","-S",Path(__file__).resolve().parents[1],"-B",build,"-DREHT2_ENHANCED=OFF"],check=True)
        started=time.monotonic()
        subprocess.run(["cmake","--build",build,"--config",config,"--parallel",str(jobs),"--target",*targets],check=True)
        print(f"Build {time.monotonic()-started:.2f} seconds")
    if not isolate:
        count=grouped(build,config,groups,jobs,report_groups)
        require(not with_atomic or count is not None,"--with-atomic needs a native CMake index")
        if count is not None:
            return count
    label="^("+"|".join(map(narrow,groups))+")$"
    p=subprocess.run(["ctest","--test-dir",build,"-C",config,"-L",label,"-j",str(jobs),
                      "--no-tests=error","--output-on-failure"],capture_output=True,timeout=60)
    if p.returncode:
        print(p.stdout.decode("utf8","replace")[-2000:],p.stderr.decode("utf8","replace")[-500:])
        raise RuntimeError("CTest failed")
    summary=re.search(rb'100% tests passed, 0 tests failed out of (\d+)',p.stdout)
    require(summary,"missing CTest results")
    count=int(summary[1])
    overlap=int("travel" in groups and "company" in groups)
    require(count>=sum(MINIMUM[g] for g in groups)-overlap,"incomplete build")
    print("CTest",label,count,"passed")
    return count


def split_reports(program,index,tables,groups,results,count):
    """Split a single verified batch into independently mergeable platform files."""
    require(set(results)==set(EDITIONS) and all(set(results[ed])==set(groups) for ed in EDITIONS),
            "incomplete external groups")
    names={label:[] for label in groups}
    for line in index.read_text(encoding="utf-8").splitlines():
        label,_,case=line.split("\t")
        if label in names:
            names[label].append(case)
    require(count==sum(map(len,names.values())),"wrong number of selected atomic tests")
    shared=dict(platform=ref.platform_of(program),program=digest(program))
    goods=digest(tables/"merchandise.txt")
    reports={}
    for label,cases in names.items():
        probe=FLEET_PROBES[label]
        require(len(set(cases))==len(cases)==probe.ATOMIC,f"incomplete batch for {label}")
        reports[label]=dict(**shared,atomic=len(cases),cases=cases,
                            results={ed:{label:results[ed][label]} for ed in EDITIONS},
                            fleet_program=digest(probe.fleet_program(program)),**{label:goods})
        if label in ("atlas","roam","journey","shift","dispatch","continuity","menu","soundscape","pursuit","roadside","access","video","sport","display","population","relay","tail","crossing","onboard","competition"):
            reports[label]["visual_program"]={k:digest(path) for k,path in probe.tools(program).items()}
    return reports


def record(args):
    groups=sorted(set("|".join(LABELS[k] for k in (args.case or CASES)).split("|")))
    build=args.build.resolve()
    start=time.monotonic()
    reuse=build==Path(__file__).resolve().parents[1]/"build"/"Windows"/"atomic-ninja"
    if reuse and not args.dev and args.compile:
        from atomic_build import developer_environment
        developer_environment(build)
    only_cuts=groups==["shortcuts"]
    only_ring=groups==["circuit"]
    only_stations=groups==["stations"]
    fleet_probe=FLEET_PROBES.get(groups[0]) if len(groups)==1 else None
    external=bool(args.tables or (only_ring and (args.data or args.both or args.scenes)))
    require(not external or set(groups)-{"fuel","company","hud","patrol","radar",*NATIVE},"this selection only uses atomic fixtures")
    require(not args.scenes or external,"other batches need --tables")
    if args.out_dir:
        require(args.tables and args.both and set(groups)<=set(FLEET_PROBES),
                "--out-dir requires --tables --both and only groups with separate fleet reports")
    if args.out:
        require(args.tables and args.both and (only_cuts or only_ring or only_stations or fleet_probe or set(groups)=={"rockfall","travel"}),
                "record one full batch with --tables and --both")
    if args.with_atomic:
        require(external,"--with-atomic needs a short external scenario")
        count=atomic(build,args.config,groups,args.jobs,args.compile,True,with_atomic=True)
    else:
        count=atomic(build,args.config,groups,args.jobs,args.compile,external,args.isolate)
    if args.check_index:
        check_index(build,args.config)
    if external:
        scene_start=time.monotonic()
        from atomic_build import delivery_program,check_dependencies,stage_trip_files
        if reuse:
            require(args.config=="Release","the development tree contains only Release binaries")
            check_dependencies(build)
        program=delivery_program(build,args.config)
        require(program.is_file(),"missing reht2_delivery in build tree")
        results={}
        for ed in (EDITIONS if args.both else (args.edition,)):
            scene_groups=[g for g in groups if g not in NATIVE]
            root=args.data or ARCHIVE/ed/args.stage/"game"
            if args.local_copy and scene_groups not in (["atlas"],["roam"]):
                # A cross-filesystem mount can make many short CLI invocations
                # much slower than simulation. Stage only data used by this batch.
                with TemporaryDirectory(prefix="reht2-check-") as folder:
                    dest=Path(folder)
                    env=dest/"ENV"
                    env.mkdir()
                    for name in ("vehicle.tech","merchandise.sch"):
                        shutil.copyfile(root/name,dest/name)
                    driving={"hitch","oil","streak","firm","economy","haulage","swap","encounter","law","intervention","commerce","weather"}
                    if (driving|{"stations","wheels","journey","shift","dispatch","continuity","menu","soundscape","pursuit","roadside","access","video","sport","display","population","relay","tail","crossing","onboard","competition"}) & set(groups):
                        (dest/"COMMON").mkdir()
                    if "weather" in groups:
                        for name in ("WEATHER.INI","TRUCK.INI"):
                            shutil.copyfile(root/name,dest/name)
                        with (root/"COMMON"/"COMMON.RES").open("rb") as f:
                            (dest/"COMMON"/"COMMON.RES").write_bytes(f.read(3*1024*1024))
                    if (driving|{"wheels"}) & set(groups):
                        shutil.copyfile(root/"COMMON"/"TRUCKS.B3D",dest/"COMMON"/"TRUCKS.B3D")
                    if (driving-{"hitch"}|{"stations"}) & set(groups):
                        shutil.copyfile(root/"COMMON"/"COMMON.B3D",dest/"COMMON"/"COMMON.B3D")
                    if {"shift","continuity","menu","soundscape","pursuit","roadside","access","video","sport","display","population","relay","tail","crossing","onboard","competition"}.intersection(scene_groups) and "weather" not in groups:
                        for name in ("WEATHER.INI","TRUCK.INI"):
                            shutil.copyfile(root/name,dest/name)
                    travel_scene=bool({"journey","shift","dispatch","continuity","menu","soundscape","pursuit","roadside","access","video","sport","display","population","relay","tail","crossing","onboard","competition"}.intersection(scene_groups))
                    if travel_scene:
                        stage_trip_files(root,dest)
                        if "display" in scene_groups:
                            for name in display.FONTS:
                                shutil.copyfile(root/name,dest/name)
                            if "sport" not in scene_groups:
                                (dest/"MTR").mkdir()
                                for i in range(3):
                                    name=f"terrain{i}.raw"
                                    shutil.copyfile(root/"MTR"/name,dest/"MTR"/name)
                        if "sport" in scene_groups:
                            for pack in ("MTR","MTB","MENV"):
                                shutil.copytree(root/pack,dest/pack)
                    else:
                        for path in (root/"ENV").iterdir():
                            if path.suffix.lower()==".way" or (path.suffix.lower()==".b3d" and
                                    (not only_ring or path.name.lower()=="dr.b3d")):
                                shutil.copyfile(path,env/path.name)
                    results[ed]=scenes(program,args.tables,dest,ed,scene_groups,root,bool(args.out or args.out_dir))
            else:
                results[ed]=scenes(program,args.tables,root,ed,scene_groups,accept=bool(args.out or args.out_dir))
            print(ed,"+".join(groups),"passed")
        if args.out_dir or (args.out and fleet_probe):
            reports=split_reports(program,build/f"quick-{args.config}.tsv",args.tables,groups,results,count)
            if args.out_dir:
                args.out_dir.mkdir(parents=True,exist_ok=True)
            for label,summary in reports.items():
                target=args.out or args.out_dir/f"{label}-{summary['platform']}.json"
                target.write_bytes((json.dumps(summary,indent=1)+"\n").encode())
                print("Recorded",target)
        elif args.out:
            summary=dict(platform=ref.platform_of(program),program=digest(program),results=results,atomic=count)
            if only_stations:
                summary.update(stations=digest(args.tables/"restable.txt"))
            elif only_ring:
                summary.update(ring={k:digest(args.tables/k) for k in ("Ms.txt","evehicles.txt","merchandise.txt","vd.txt")})
            elif only_cuts:
                summary.update(goods=digest(args.tables/"merchandise.txt"))
            else:
                summary.update(messages=digest(args.tables/"Ms.txt"),vehicles=digest(args.tables/"evehicles.txt"))
            args.out.write_bytes((json.dumps(summary,indent=1)+"\n").encode())
        print(f"Scenes {time.monotonic()-scene_start:.2f} seconds")
    else:
        require(not args.out,"recording also requires --tables")
    print(f"{time.monotonic()-start:.2f} seconds")


def signature(data):
    return fingerprint({k:v for k,v in data.items() if k!="signature"})


def audit(data,matrix=False):
    if data["run"]==lamps.RUN:
        require(data["signature"]==signature(data),"lamps signature mismatch")
        lamps.audit(data,matrix)
        return
    if data["run"]==field.RUN:
        require(data["signature"]==signature(data),"field signature mismatch")
        field.audit(data,matrix)
        return
    if data["run"]==handover.RUN:
        require(data["signature"]==signature(data),"handover signature mismatch")
        handover.audit(data,matrix)
        return
    if data["run"]==waybill.RUN:
        require(data["signature"]==signature(data),"waybill signature mismatch")
        waybill.audit(data,matrix)
        return
    for label,probe in FLEET_PROBES.items():
        if data["run"]==probe.RUN or data["run"]==getattr(probe,"LEGACY",False):
            require(data["signature"]==signature(data),label+" signature mismatch")
            probe.audit(data,matrix)
            return
    if data["run"]==stations.RUN:
        require(data["signature"]==signature(data),"station signature mismatch")
        stations.audit(data,matrix)
        return
    if data["run"]==ring.RUN:
        require(data["signature"]==signature(data),"circuit signature mismatch")
        ring.audit(data,matrix)
        return
    if data["run"]==cuts.RUN:
        require(data["signature"]==signature(data),"shortcut signature mismatch")
        cuts.audit(data,matrix)
        return
    require(data["run"]==RUN and set(data["programs"])==TARGETS and len(set(data["programs"].values()))==3 and
            data["signature"]==signature(data) and data["atomic"]>=86 and set(data["results"])==set(EDITIONS),
            "different batch")
    require(all(re.fullmatch("[a-f0-9]{64}",v) for v in [*data["programs"].values(),data["messages"],data["vehicles"]]),
            "invalid build hashes")
    keys=[key for key, in ref.load(ref.EVIDENCE.parent/"inventory.json")["kb"]["messages"]]
    for ed,d in data["results"].items():
        m,r=d["map"],d["rocks"]
        order=d["order"]
        require([order[k] for k in ("ticks","alert","expiry","read","reason","signals")]==
                [1250,120,600,650,"FORFEIT",3],"lost integrated order")
        require(m["counts"]==[34,22,17,26,8,16,58,2] and set(m["messages"])==set(keys) and
                m["steps"]==27 and m["signals"]==57 and len(set(m["messages"].values()))==56,"map checks")
        require(r["tests"]==66 and r["alternatives"]==208 and
                [(v["site"],v["direction"]) for v in r["hits"]]==[(i,d) for i in SLIDES for d in (1,-1)] and
                all(x["loss"]>0 and x["mm"]>0 and 0<=x["integrity"]<10**9 for x in r["hits"]) and
                [row["site"] for row in r["atlas"]]==list(SLIDES) and
                sum(f["rock"]+f["road"] for g in r["atlas"] for f in g["frames"])==1712 and
                sum(d["source"]["observed"].values())=={"steam":47,"gog":35}[ed],"slide evidence")
        require(d["source"]["source"]==digest(ref.EVIDENCE/"roadworks-original.json") and
                d["driving"]["forks"]==[[158,162],[158,157],[171,175],[171,170]] and
                len(d["driving"]["halt"])==2 and all(x>0 for x in d["driving"]["halt"]),"wrong detours")
    a,b=(data["results"][ed] for ed in EDITIONS)
    require(a["map"]==b["map"] and a["driving"]==b["driving"] and
            a["rocks"]["snapshot"]!=b["rocks"]["snapshot"] and
            all(a["rocks"][k]==b["rocks"][k] for k in ("hits","trace","atlas","clock")),
            "unrecorded edition difference")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        expected={(key,ed,platform) for key in [*CASES,*("MSG."+k for k in keys)]
                  for ed in EDITIONS for platform in TARGETS}
        require(len(rows)==len(expected) and {(r["id"],r["edition"],r["platform"]) for r in rows}==expected and
                all(r["mode"]=="sim" and r["verdict"]==("blocked" if r["id"]=="MAP-04" else "internal") and
                    r["actual"]=="evidence/travel-reht2.md" and
                    r["original"]==("evidence/ref0-original.md" if r["id"]=="MAP-04" else "evidence/travel-original.md")
                    for r in rows),"stale coverage")


def audit_all(matrix=False):
    """Validate all short reports without starting games, builds or test executables."""
    evidence=ref.read_matrix(REPORTS) if matrix else False
    for run,name in REPORTS.items():
        path=REPORT.with_name(name+"-reht2.json")
        data=ref.load(path)
        require(data.get("run")==run,f"{path.name}: expected {run}")
        try:
            audit(data,evidence)
        except (KeyError,ValueError,TypeError,IndexError) as error:
            raise ValueError(f"{path.name}: {error}") from error
    return len(REPORTS)


def merge(paths):
    rows=[ref.load(p) for p in paths]
    require(len(rows)==3 and {row["platform"] for row in rows}==TARGETS,"missing build")
    visual={row["platform"]:row.pop("visual_program") for row in rows if "visual_program" in row}
    fleet={row["platform"]:row.pop("fleet_program") for row in rows if "fleet_program" in row}
    programs={row.pop("platform"):row.pop("program") for row in rows}
    for other in rows[1:]:
        require(other==rows[0],"platform drift in short scenarios")
    batch=next((p.RUN for name,p in FLEET_PROBES.items() if name in rows[0]),
               stations.RUN if "stations" in rows[0] else ring.RUN if "ring" in rows[0] else
               cuts.RUN if "goods" in rows[0] else RUN)
    data=dict(run=batch,programs=programs,**rows[0])
    if visual:
        data["visual_programs"]=visual
    if fleet:
        data["fleet_programs"]=fleet
    data["signature"]=signature(data)
    audit(data)
    return data


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    action=parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--build",type=Path)
    action.add_argument("--dev",action="store_true",help="incremental native Ninja build and atomic tests")
    action.add_argument("--merge",type=Path,nargs=3)
    action.add_argument("--audit",type=Path)
    action.add_argument("--audit-all",action="store_true",help="verify every stored short report in one pass")
    parser.add_argument("--compile",action="store_true",help="build just the selected targets in a configured tree")
    parser.add_argument("--with-atomic",action="store_true",
                        help="include all native atomic groups once while recording only the selected short scenes")
    parser.add_argument("--check-index",action="store_true",help="compare native index with the full CTest atomic list")
    parser.add_argument("--isolate",action="store_true",help="run each test separately via CTest, including when recording evidence")
    parser.add_argument("--config",default="Release")
    parser.add_argument("--jobs",type=int,default=4,choices=range(1,33),
                        help="parallel builds and independent native test programs (default 4)")
    parser.add_argument("--case",action="append",choices=sorted(LABELS),metavar="GROUP_OR_ID",
                        help="combine e.g. DEPOTS, MANIFEST, HITCH, OIL, STREAK, FIRM, ECONOMY, HAULAGE, SWAP, ENCOUNTER, LAW, INTERVENTION, PURSUIT, ROADSIDE, ACCESS, VIDEO, SPORT, DISPLAY, POPULATION, RELAY, TAIL, CROSSING, ONBOARD, COMPETITION, VISUAL, COMMERCE, WEATHER, ATLAS, ROAM, JOURNEY, SHIFT, DISPATCH, CONTINUITY, HANDOVER, FIELD, LAMPS, MENU, CAREER, ORDER, VEHICLE, WHEELS, RACE, RADIO, ROADS or ATOMIC")
    parser.add_argument("--scenes",action="store_true",help="probe DR with external data, without full races")
    parser.add_argument("--tables",type=Path,help="include short external data probes")
    parser.add_argument("--data",type=Path,help="single edition game root, defaults to the local observation archive")
    parser.add_argument("--edition",choices=EDITIONS,default="steam")
    parser.add_argument("--both",action="store_true")
    parser.add_argument("--local-copy",action="store_true",help="stage WAY, B3D, TECH and edition marker in a temporary directory per edition")
    parser.add_argument("--stage",default="lab13")
    output=parser.add_mutually_exclusive_group()
    output.add_argument("--out",type=Path)
    output.add_argument("--out-dir",type=Path,
                        help="record several fleet groups in one run, one <group>-<platform>.json per group")
    parser.add_argument("--matrix",action="store_true")
    args=parser.parse_args()
    if args.out_dir and not args.build:
        parser.error("--out-dir needs --build and one or more fleet groups")
    if args.with_atomic and (not args.build or args.isolate):
        parser.error("--with-atomic needs --build and a native batch index, without --isolate")
    if args.audit_all:
        if any((args.case,args.out,args.compile,args.isolate,args.check_index,args.data,
                args.both,args.scenes,args.tables,args.local_copy)):
            parser.error("--audit-all checks existing reports only. Add --matrix to verify their cells")
        print(audit_all(args.matrix),"short scenario reports OK")
        return
    if args.dev:
        if args.config!="Release" or any((args.tables,args.data,args.both,args.out,args.matrix,args.scenes,args.local_copy)):
            parser.error("--dev runs native Release atomic tests. Use --build for external data or evidence")
        from atomic_build import build_tree
        args.build=build_tree()
        args.compile=True
        args.case=args.case or ["ATOMIC"]
    if args.check_index and not args.build:
        parser.error("--check-index needs --build")
    if args.check_index and not args.case:
        args.case=["ATOMIC"]
    if args.data and args.both:
        parser.error("--data accepts one edition")
    if args.build:
        record(args)
        if args.dev:
            from atomic_build import check_dependencies
            check_dependencies(args.build)
    elif args.merge:
        data=merge(args.merge)
        default=REPORT.with_name(REPORTS[data["run"]]+"-reht2.json")
        if not args.out and default.exists():
            require(ref.load(default).get("run")==data["run"],f"{default.name}: belongs to another study")
        (args.out or default).write_bytes((json.dumps(data,indent=1)+"\n").encode())
        print("3 targets, 2 editions, identical short scenarios")
    else:
        audit(ref.load(args.audit),args.matrix)
        print("short scenario evidence OK")


if __name__=="__main__":
    main()
