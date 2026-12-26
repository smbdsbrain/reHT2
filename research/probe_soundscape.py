"""Short probes of the actual trip audio path. No audio device or installed game is needed for CTest."""
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory
import wave

from atomic_build import probe_program
from probe_depots import TARGETS,digest,fingerprint,ref,require
from probe_shift import tools

RUN="soundscape-20261226"
ATOMIC=217
CASES=("INPUT-06",*(f"SOUND-{n:02}" for n in (1,2,3,4,5,6,8)))
MODES={"sim":CASES,"arcade":("SOUND-07",)}
BANK=("idle full jidle jfull gear start0 stop_eng break squeak stones hit_suspension hit crash9 hitgrnd "
      "explos burning0 horn carhorn hornupgr extcar police helicopt pager photo antiradar sea driver1_m "
      "police1_m mafia1_m oponent1_m refuel repair").split()
ORIGINAL={"steam":"a156ffea72d8d92cc6a34ff9d794192d3520a1bab4869a3d4b2ed1e9d6030b63",
          "gog":"8cf49a00563896b14bdac03ad030a5a17bb42b2853ba3105e742a22c346c1412"}


RATES={"steam":"75733a18a6cacb4dcb7d3756541364596ac3e3d3740eda76890acac023e9f9e3",
       "gog":"8cd2cc0fb49f4588c54bbdb2181ebd45aa52ed2373b48669a671b25829d87d81"}
ROAD=[[600,1,0,1,463,3,3,0,0,1,0,0],[480,0,1,1,192,1,1,0,0,0,1,0],[1760,0,0,0,0,4,5,1,1,0,0,1]]
PROFILE=["a3c4fecff990178e12d2819f8d5cb58029c4d0eff3e6f9b0c9f1f8e1c1af5e4d",4800000,9600000,771]


def expected_storm(ed):
    # The pager is already active when CB answers at tick 16. The channel is
    # ducked until the end of the voice sample (8-bit mono, 22050 Hz).
    frames={"steam":33472,"gog":38900}[ed]
    last=15+(frames*120+22049)//22050
    return [[183,last,1,1,1,320,3,1000000,7000000000,33000000000,18861]]*2


def fleet_program(program):
    return probe_program(program,"soundscape")


def verdict(case):
    return "internal"


def bank(path,labels=BANK):
    # Independent record walk, including sizes of unselected records.
    with path.open("rb") as f:
        data=f.read(8*1024*1024)
    at=0
    catalog={}
    for section in ("PALETTEFILES","SOUNDFILES"):
        end=data.index(0,at)
        key,n=data[at:end].decode("ascii").split()
        require(key==section and 0<int(n)<=4096,"unexpected sound table")
        at=end+1
        for _ in range(int(n)):
            end=data.index(0,at)
            name=data[at:end].decode("ascii")
            size,=struct.unpack_from("<I",data,end+1)
            at=end+5
            require(0<size<=len(data)-at and name not in catalog,"invalid RES entry")
            if section=="SOUNDFILES":
                require(data[at:at+4]==b"RIFF" and data[at+8:at+16]==b"WAVEfmt ","invalid WAVE header")
                catalog[name]=struct.unpack_from("<I",data,at+24)[0]
            at+=size
    return dict(records=len(catalog),size=at,key=hashlib.sha256(data[:at]).hexdigest(),
                rates=[catalog["snd\\"+name+".wav"] for name in labels])


def scenes(program,tables,root,ed,source=None,accept=False):
    original=source or root
    result=dict(game=digest(original/"king.exe"),tech=digest(original/"vehicle.tech"),
                bank=bank(original/"COMMON"/"COMMON.RES"))
    require(result["bank"]["key"]==ORIGINAL[ed],"unexpected effect bank")
    args=[tools(program)["trip"],"--data",root,"--headless","--lite"]
    def run(*extra,mute=False,missing=False,error=b""):
        p=subprocess.run([*args,"--mute" if mute else "--mix",*map(str,extra)],capture_output=True,timeout=40)
        if error:
            require(p.returncode==2 and error in p.stderr and not p.stdout,"invalid input accepted")
            return
        expected=b"Skipping unavailable PCM track 1" if missing else b""
        require(not p.returncode and p.stderr.strip()==expected,(ed,p.returncode,p.stderr[:200]))
        d=json.loads(p.stdout)
        if not mute:
            require(d["sound"]["frames"]==d["ticks"] and d["sound"]["rates"][:len(BANK)]==result["bank"]["rates"]
                    and d["audio"]=="mix" and not d["queue_drops"],"missed tick or wrong sample rate")
        return d

    road=[]
    for route in ("wall","drop","drive"):
        d=run("--route",route)
        s=d["sound"]
        require(d["mixed_blocks"]==d["ticks"],"silent trip")
        road.append([d["ticks"],d["impacts"],d["landings"],s["pulses"],s["peak_force"],
                     *[s["starts"][i] for i in (2,4,7,8,12,13,17)]])
    result["road"]=road
    job="--world --vehicle 21 --quality 2 --job 0302 0900 AUTO_MECCANO --rival 21 --traffic 10 --patrols --gang --radars".split()
    job+=["--goods",tables/"merchandise.txt","--fleet",tables/"evehicles.txt"]
    job+="--weather --climate 1 --clock-second 73000 --fair 0 --sky wiper@90 --sky low@100".split()
    job+="--at 15 cb-toggle --at 16 cb-call --at 17 cb-truce --at 18 cb-confirm --ticks 320".split()
    wet=[]
    for mode in ("manual","arcade"):
        d=run(*job,"--stations",mode)
        s=d["sound"]
        require(d["job"]["events"][-1]==[18,"radio_paid"] and d["road"]["commands"][1]["result"]=="ok"
                and d["weather"]["lights"] and d["weather"]["wiping"] and d["ticks"]==d["mixed_blocks"]==320,
                "load, radio, rain or engine missing")
        wet.append([s["spatial"],s["ducked"],s["starts"][19],s["starts"][22],s["starts"][28],
                    d["ambient_blocks"],d["swipes"],d["weather"]["rain_ppm"],
                    d["road"]["radio_micro"],d["job"]["balance_micro"],d["job"]["progress_mm"]])
    result["wet"]=wet
    require(road==ROAD and wet==expected_storm(ed) and fingerprint(result["bank"]["rates"])==RATES[ed],
            "sound, radio or haptic regression")
    if not accept:
        return result

    # Compare the exact contract, ledger and coordinates within one executable.
    silent=run(*job,"--stations","arcade",mute=True)
    require(not silent["mixed_blocks"] and silent["audio"]=="off" and all(d[k]==silent[k] for k in
            ("ticks","x","y","z","yaw","speed","job","road","company","weather")),"sound changed physics")
    with TemporaryDirectory(prefix="reht2-audio-") as tmp:
        folder=Path(tmp)
        mark=folder/"pulse.wav"
        with wave.open(str(mark),"wb") as w:
            w.setparams((1,2,24000,0,"NONE","not compressed"))
            w.writeframes(struct.pack("<h",123)+bytes(2046))
        profile=folder/"levels.rhta"
        paths=("--sound-profile",profile,"--track",folder/"missing.wav","--track",mark)
        control="--sound-at 1 play --sound-at 2 pause".split()
        draft="--sound-at 1 open --sound-at 1 master=0 --sound-at 1 force=0 --sound-at 1 apply".split()
        a=run("--route","wall",*paths,*draft,*control,missing=True)
        require(not a["mixed_blocks"] and not a["sound"]["pulses"] and a["impacts"]==1 and
                profile.read_bytes()[:5]==b"RHTA\x01" and profile.stat().st_size==52,"all channels muted")
        first=digest(profile)
        b=run("--route","wall",*paths,"--sound-at",1,"open","--sound-at",1,"master=90",
              "--sound-at",1,"cancel",*control,missing=True)
        require(not b["mixed_blocks"] and b["sound"]["levels"]==[0,75,60,55,0] and b["sound"]["available"]==1
                and not b["sound"]["playing"] and b["sound"]["track"]==2,"cancel or skip missing marker")
        c=run("--route","wall","--sound-profile",profile,"--sound-at",1,"master=50","--sound-at",1,"force=100")
        require(c["mixed_blocks"]==600 and c["sound"]["levels"]==[50,75,60,55,100] and not c["sound"]["track"],
                "reset playlist, retain sliders")
        result["profile"]=[first,a["sound"]["phase"],b["sound"]["phase"],c["sound"]["peak_force"]]
        require(result["profile"]==PROFILE,"unexpected persistence")
        invalid=bytearray(profile.read_bytes())
        invalid[8]^=1
        profile.write_bytes(invalid)
        run("--route","drop","--sound-profile",profile,error=b"invalid RHTA")
        require(profile.read_bytes()==invalid,"changed rejected settings")
        run("--route","drop","--sound-at",1,"skid=101",error=b"invalid sound")
    return result


def device_check(program,root,panel):
    """Accelerated, no live speakers, no interaction with the original game."""
    base=[program,"--data",root,"--lite","--check-graphics","--mix"]
    def run(driver,*args):
        env=dict(os.environ,SDL_AUDIODRIVER=driver)
        if os.name!="nt":
            env.update(SDL_VIDEODRIVER="offscreen",LIBGL_ALWAYS_SOFTWARE="1")
        proc=subprocess.run([*base,*args],env=env,capture_output=True,timeout=60)
        require(not proc.returncode,proc.stderr[:300])
        return json.loads(proc.stdout)
    page=run("dummy","--audio-panel","--capture",panel)
    require(page["frames"]==1 and not page["ticks"] and panel.read_bytes()[:2]==b"BM","sound page ran physics")
    road=["--world","--vehicle","21","--quality","2","--ticks","95"]
    a=run("dummy",*road)
    b=run("reht2_missing_audio",*road)
    require(a["audio"]=="dummy" and not a["queue_drops"] and a["mixed_blocks"]==95 and
            b["audio"]=="unavailable" and not b["mixed_blocks"] and all(a[k]==b[k] for k in
            ("ticks","x","y","z","speed","contacts","world")),"SDL sound or fallback")
    return [a["graphics"],a["mixed_blocks"],a["queue_drops"],a["underruns"],b["audio"]]


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==set(data["visual_programs"])==TARGETS
            and set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            fingerprint(data["cases"])=="cb05b6e6bd54e8196d279eabd49ae012c68ed4ee57b16c86aaffdf4cb244c894",
            "wrong sound cases")
    binaries=[*data["programs"].values(),*data["fleet_programs"].values()]
    for group in data["visual_programs"].values():
        require(set(group)=={"trip"},"missing trip")
        binaries.extend(group.values())
    require(len(set(binaries))==9 and all(re.fullmatch("[0-9a-f]{64}",v) for v in binaries),"sound binaries")
    require(data["soundscape"]==ref.load(ref.EVIDENCE/"firm-reht2.json")["firm"],"batch catalogue")
    sources=ref.load(ref.EVIDENCE/"continuity-reht2.json")["results"]
    for ed,result in data["results"].items():
        d=result["soundscape"]
        require(all(d[k]==sources[ed]["continuity"][k] for k in ("game","tech")),"wrong edition")
        require(d["bank"] and d["bank"]["records"]==151 and d["bank"]["key"]==ORIGINAL[ed] and
                d["bank"]["size"]==(7332550 if ed=="steam" else 8240521) and
                fingerprint(d["bank"]["rates"])==RATES[ed],"sound table drift")
        require(d["road"]==ROAD,"wall, drop, brake or drive drift")
        require(d["wet"]==expected_storm(ed),"wet journey, radio or fee drift")
        require(d["profile"]==PROFILE,"profile or cursor drift")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/soundscape-reht2.md"
                        and r["original"]=="evidence/soundscape-original.md" for r in rows),"stale sound cells")
