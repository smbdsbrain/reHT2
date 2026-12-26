"""Verify the clock, each weather zone, physical surfaces, timed controls and outdoor sound."""
from compare_orders import TARGETS,digest,ref,require
from probe_incidents import image
from probe_wheels import profile
from tempfile import TemporaryDirectory
from pathlib import Path
import argparse
import configparser
import hashlib
import json
import re
import struct
import subprocess

RUN="weather-20261225"
ATOMIC=183
CASES=(*(f"WEATHER-{i:02}" for i in range(1,9)),"SHELL-07","CLOCK-01","CLOCK-02","ART-06",
       "FLEET-11","CAM-06","SOUND-07","DETAIL-02",*(f"WX.WEATHER{i}" for i in range(1,9)))
MODES={"sim":CASES}
SKY_HASH="9d299800a14e2d59f8ed873b38183ad91095b8739f626b694646d4e08949c623"
FIELDS={"fog":"fog","sun":"sunenv","sky":"sunsky","cloud":"suncld",
        "ambient":"skyamb","env":"envamb","moon":"moon"}
LITERALS=[
    (0x172147,"dc0d",.01),(0x17217b,"dc0d",.01),(0x172187,"dc0d",.25),
    (0x1721ba,"dc0d",.5),(0x1721c0,"dc05",.02),(0x1a9df7,"dc0d",1/24),
    (0x1a95e2,"dc1d",.05000000074505806),(0x1aa13c,"dc0d",.17543859649122806),
    (0x1a9e06,"dc0d",6.2831852),(0x1a9e0c,"dc25",1.5707963),(0x1a9d53,"dc0d",.3),
    (0x1a5931,"dc0d",2.3561944500000003),(0x1a596e,"dc0d",2.3561944500000003),
    (0x1a597a,"dc1d",1.5707963),(0x1a959f,"dc1d",.8),(0x1a9d84,"dc0d",.5),
    (0x1aa1fe,"dc1d",.7),(0x1a8da7,"dd05",-.2),(0x1a8dad,"dd05",.2),
    (0x1a89fb,"dc25",.7),(0x1a8a01,"dc0d",3.333333333333333),
    (0x1a9dd1,"dc25",2.),(0x1a9de7,"dc05",24.),(0x1aa114,"dc0d",3600.)]


def clock_at(start,days,ticks):
    require(0<=start<86400 and 0<=days<=100 and ticks>=0,"clock parameters")
    return divmod(start+(ticks*40)//(days+4),86400)


def verdict(case):
    return "internal"


def fleet_program(program):
    from atomic_build import probe_program
    return probe_program(program,"weather")


def rules(game,ed):
    sha,_,match,_,real,_=image(game,ed)
    found=[]
    for pos,pattern,value in LITERALS:
        delta=0 if ed=="steam" else -0x910 if 0x1a5900<=pos<0x1a5a00 else -0x930
        match(pos+delta,pattern)
        v=real(pos+delta+2)
        require(abs(v-value)<1e-12,(ed,hex(pos),v,value))
        found.append(v)
    return sha,found


def read_ini(path):
    ini=configparser.ConfigParser(interpolation=None,inline_comment_prefixes=(";",),strict=False)
    ini.read_string(path.read_text(encoding="cp1251"))
    return {section.lower():row for section,row in ini.items()}


def palettes(root,rows):
    # Check keys directly from the supplied data. 02/06/14/22 are the four
    # colour anchors, 10 and 18 also exercise the distance interpolation.
    ini=read_ini(root/"WEATHER.INI")
    expected=set()
    for zone in range(1,9):
        for fair in (0,100):
            for hour in (2,6,10,14,18,22):
                expected.add((zone,fair,hour))
    verified=[]
    for raw in rows:
        rec=json.loads(raw)
        f,h,fair=rec["weather"],rec["hour"],rec["fair"]
        z=f["zone"]
        require((z,fair,h) in expected,"duplicate or unexpected sky")
        expected.remove((z,fair,h))
        s=ini[f"weather{z}"]
        closed=s.get("rain","on")=="off"
        require(closed==(z in (5,8))==(s.get("sun","on")=="off")==(s.get("thund","on")=="off"),"roof")
        require(f["shelter"]==closed and f["second"]==h*3600 and not f["day"] and not f["tick"]
                and f["overcast_ppm"]==1000000*(not fair) and f["rain_ppm"]==1000000*(not fair and not closed),
                (z,fair,h,"clock or shelter"))
        suffix="_good" if fair else "_bad"
        phase={2:"night",6:"srise",22:"sset"}.get(h,"day")
        for field,prefix in FIELDS.items():
            rgb=s.get(prefix+suffix+phase,"0 0 0")
            key=[round(1e6*int(c)/255) for c in rgb.split()]
            if closed and field=="sun":
                key=[0,0,0]
            require(len(f[field])==len(key)==3 and max(abs(a-b) for a,b in zip(f[field],key))<=1,
                    (z,fair,h,field,f[field],key))
        for field,v,scale in (("fogn",f["fog_mm"][0],1000),("fogf",f["fog_mm"][1],1000),
                              ("frpl",f["plane_ppm"],1000000)):
            fraction=(12-abs(h-14))/12
            lower,upper=[float(s.get(field+suffix+part,"1") if closed and field=="frpl" else s[field+suffix+part]) for part in ("night","day")]
            target=scale*(lower*(1-fraction)+upper*fraction)
            require(abs(v-target)<=.51,(z,fair,h,field,v,target))
        verified.append([z,fair,h,*f["fog_mm"],f["plane_ppm"],*[f[k] for k in FIELDS]])
    require(not expected,"incomplete sky samples")
    packed=json.dumps(sorted(verified),separators=(",",":")).encode()
    return [len(verified),hashlib.sha256(packed).hexdigest()]


def effects(root,rows):
    with (root/"COMMON"/"COMMON.RES").open("rb") as f:
        data=f.read(3*1024*1024)
    result={}
    for name,row in zip(("rain","wind","thunder","wipers"),rows):
        tag=("snd\\"+name+".wav\0").encode()
        at=data.index(tag)+len(tag)
        size=struct.unpack_from("<I",data,at)[0]
        wave=data[at+4:at+4+size]
        channels,rate=struct.unpack_from("<HI",wave,22)
        length=struct.unpack_from("<I",wave,40)[0]
        require(wave[:4]==b"RIFF" and wave[36:40]==b"data" and wave[34:36]==b"\x08\0"
                and channels in (1,2) and len(wave)==44+length+(length&1),"external wave layout")
        pcm=wave[44:44+length]
        if channels==1:
            energy=256*sum(abs(x-128) for x in pcm)
        else:
            energy=128*sum(abs(a+b-256) for a,b in zip(pcm[::2],pcm[1::2]))
        require(row==[rate,len(pcm)//channels,energy],(name,row,"invalid resampling input"))
        result[name]=[channels,*row]
    return result


def chain(program,root,goods,ed,grip):
    base=[program,"--data",root,"--goods",goods,"--offer","AUTO_MECCANO","21","--solo","--hud","--pilot"]
    def play(n,*args):
        p=subprocess.run([*base,"--event",f"cancel@{n}",*args],capture_output=True,timeout=18)
        require(p.returncode==3 and not p.stderr,(ed,n,p.returncode,p.stderr[:150]))
        d=json.loads(p.stdout)
        require(d["tick"]==d["hud"]["tick"]==n and d["hud"]["weather"]==d["weather"] and
                d["events"][-1]==[n,"forfeited"],"cancel or dashboard")
        return d
    with TemporaryDirectory(prefix="reht2-sky-") as tmp:
        path=Path(tmp)/"grip.rhtg"
        path.write_bytes(grip)
        traction=[]
        for fair,zone,n in [(100,1,630),(0,1,300),(0,1,630),(0,5,630)]:
            d=play(n,"--grip",path,"--fair",str(fair),"--climate",str(zone),"--sky","wiper@1")
            w,f=d["wheels"],d["weather"]
            require(w["touch"]==63 and len(w["contacts"])==6 and f["tick"]==n and f["wiping"] and
                    w["wet"]==(f["wet_ppm"]==1000000),"wet contact")
            traction.append([f["wet_ppm"],f["shelter"],d["progress_mm"],*w["contacts"][0][1:3]])
        # The yard uses the fallback plane. Continue until all six wheels
        # stand on real pavement and vary the water in the very same turn.
        asphalt=[]
        for fair,event in ((100,None),(100,"fair.0@1701"),(0,None),(0,"fair.100@1401"),(0,"zone.5@1801")):
            extra=["--sky",event] if event else []
            d=play(2000,"--grip",path,"--fair",str(fair),"--climate","1","--sky","wiper@1",*extra)
            w=d["wheels"]
            require(w["touch"]==63 and not w["fallback"] and len(w["contacts"])==6 and
                    all(c[0]==1 and c[1]>0 for c in w["contacts"]),"all wheels must be on asphalt")
            asphalt.append([d["weather"]["wet_ppm"],d["progress_mm"],*w["contacts"][0][1:3],w["lateral_mm_s2"]])
        save=Path(tmp)/"saved.rhtw"
        initial=["--clock-second","86399","--day-length","0","--fair","0","--climate","2",
                 "--sky","high@1","--sky","wiper@1","--sky","bolt.340@1","--sky","zone.8@3"]
        first=play(47,*initial,"--weather-save",save)["weather"]
        again=play(73,"--weather-load",save)["weather"]
        whole=play(120,*initial)["weather"]
        require(save.stat().st_size==104 and save.read_bytes()[:4]==b"RHTW" and again==whole,
                "discontinuous storm")
        stamp=digest(save)
        def summary(f):
            return [f[k] for k in ("tick","day","second","zone","lights","wiper_ppm","thunder","shelter")]
        # Exercise the shared clock and headless mix in a second executable.
        trip=program.with_name("reht2_trip"+program.suffix)
        p=subprocess.run([trip,"--data",root,"--headless","--mix","--bonnet","--fair","0",
                          "--sky","high@1","--sky","wiper@1"],capture_output=True,timeout=20)
        require(not p.returncode and not p.stderr,(ed,"trip",p.stderr[:220]))
        t=json.loads(p.stdout)
        require(t["weather"]["tick"]==t["ticks"] and t["weather"]["lights"]==2 and t["weather"]["wet_ppm"]==1000000,
                "trip weather")
        mix=[t[k] for k in ("ticks","ambient_blocks","swipes","thunder_count","queue_drops")]
        return dict(traction=traction,asphalt=asphalt,save=stamp,split=[summary(first),summary(whole)],mix=mix)


def scenes(program,tables,root,ed,source=None,accept=True):
    original=source or root
    game,constants=rules(original/"king.exe",ed)
    p=subprocess.run([fleet_program(program),"--climate",root],capture_output=True,timeout=15)
    require(not p.returncode and not p.stderr,(ed,"climate",p.stderr[:150]))
    lines=p.stdout.splitlines()
    settings,*pcm=[list(map(int,line.split())) for line in lines[:5]]
    user=read_ini(root/"TRUCK.INI")["effects"]
    require(settings==[round(3600*float(user["timestart"])),int(user["days"]),int(user["weats"]),
                       round(3600000*float(user["wtemp"]))],"settings")
    sounds=effects(root,pcm)
    sky=palettes(root,lines[5:])
    _,grip=profile(original,ed)
    result=dict(game=game,tech=digest(root/"vehicle.tech"),ev=digest(tables/"evehicles.txt"),vd=digest(tables/"vd.txt"),
                constants=constants,settings=settings,climate=digest(root/"WEATHER.INI"),sky=sky,sounds=sounds,
                flow=chain(program,root,tables/"merchandise.txt",ed,grip))
    check_trace(result,ed,reference=accept)
    return result


def check_trace(result,ed,*,reference=True):
    require(result["climate"]==SKY_HASH,"wrong climate")
    if reference:
        require(result["settings"]==[36000,50,60,468000],"archive weather settings drift")
    require(result["sky"]==[96,"eea397d82294198818d52d48b306b358496127ecccf4515584177fef7af3d8ab"],"palette mismatch")
    v=result["constants"]
    require(len(v)==len(LITERALS) and all(abs(x-k)<1e-12 for x,(_,_,k) in zip(v,LITERALS)),"climate constants")
    rain=[1,22050,50317,216584704] if ed=="steam" else [2,22050,50317,116795648]
    require(result["sounds"]==dict(rain=rain,wind=[1,22050,178694,809877248],
            thunder=[1,11025,142294,629624576],wipers=[1,22050,35630,19171584]),"wrong edition or PCM")
    f=result["flow"]
    require(f["traction"]==[[0,0,35733,12727,8905],[500000,0,13280,11743,6580],
                            [1000000,0,35536,12684,5325],[0,1,35733,12727,8905]],"road film")
    require(f["asphalt"]==[[0,135082,9999,8385,9292],[500000,135082,9999,7688,8486],
                           [1000000,136796,10414,7277,7878],[833333,136563,10535,7607,8137],
                           [0,136796,10414,8732,9458]],"asphalt cornering")
    require(f["mix"]==[1760,1760,22,1,0],"ambient trigger")
    require(f["split"]==[[47,1,469,2,2,587500,0,0],[120,1,1199,8,2,500000,1,1]]
            and re.fullmatch("[0-9a-f]{64}",f["save"]),"storm continuity")


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==set(data["fleet_programs"])==TARGETS and
            set(data["results"])=={"steam","gog"} and data["atomic"]==ATOMIC and
            len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"persist.future","calendar.midnight","wet.half","controls.park","scene.cabin","delivery.deadline",
             "storm.delay","tunnel.edge","audio.pad","files.switch","config.nul","cli.same_tick"}<=set(data["cases"]),"missing weather cases")
    hashes=[*data["programs"].values(),*data["fleet_programs"].values()]
    require(len(set(hashes))==6 and all(re.fullmatch("[0-9a-f]{64}",v) for v in hashes),"binaries")
    prior=ref.load(ref.EVIDENCE/"firm-reht2.json")
    require(data["weather"]==prior["firm"],"merchandise catalogue changed")
    for ed,result in data["results"].items():
        s=result["weather"]
        baseline=prior["results"][ed]["firm"]
        require(all(s[k]==baseline[k] for k in ("ev","tech","vd","game")),"wrong edition")
        check_trace(s,ed)
    a,b=[data["results"][ed]["weather"]["flow"] for ed in ("steam","gog")]
    require(a["save"]!=b["save"],"edition identity missing")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,mode,target) for mode,cases in MODES.items() for case in cases
               for ed in data["results"] for target in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]==verdict(r["id"]) and r["actual"]=="evidence/weather-reht2.md"
                        and r["original"]=="evidence/weather-original.md" for r in rows),"stale weather cells")


def profiles(program,steam,gog):
    """Distinguish local slider differences from edition-specific assets, without editing either INI."""
    roots={"steam":steam,"gog":gog}
    before={ed:digest(root/"TRUCK.INI") for ed,root in roots.items()}
    settings={ed:read_ini(root/"TRUCK.INI")["effects"] for ed,root in roots.items()}
    def sliders(ed):
        s=settings[ed]
        return [round(3600*float(s["timestart"]))%86400,int(s["days"]),int(s["weats"])]
    common=sliders("steam")
    def run(ed,override):
        values=common if override else sliders(ed)
        start,days,fair=values
        cmd=[program.with_name("reht2_trip"+program.suffix),"--data",roots[ed],"--headless","--mix",
             "--weather","--sky","wiper@1"]
        if override:
            cmd+=["--clock-second",str(start),"--day-length",str(days),"--fair",str(fair)]
        p=subprocess.run(cmd,capture_output=True,timeout=15)
        require(not p.returncode and not p.stderr,(ed,p.stderr[:150]))
        result=json.loads(p.stdout)
        w=result["weather"]
        require(result["ticks"]==w["tick"]==1760 and (w["day"],w["second"])==clock_at(start,days,w["tick"]),
                (ed,"unexpected calendar"))
        return w
    native={ed:run(ed,False) for ed in roots}
    matched={ed:native[ed] if sliders(ed)==common else run(ed,True) for ed in roots}
    require(all(before[ed]==digest(root/"TRUCK.INI") for ed,root in roots.items()),"profile changed on disk")
    fields=[key for key,v in matched["steam"].items() if v!=matched["gog"].get(key)]
    return dict(ticks=1760,settings={ed:sliders(ed) for ed in roots},
                seconds={ed:w["second"] for ed,w in native.items()},
                aligned={ed:w["second"] for ed,w in matched.items()},differences=fields)


if __name__=="__main__":
    from atomic_build import delivery_program
    parser=argparse.ArgumentParser(description="Compare both installed player profiles using Steam slider values.")
    for key in ("build","steam","gog"):
        parser.add_argument("--"+key,type=Path,required=True)
    args=parser.parse_args()
    result=profiles(delivery_program(args.build.resolve(),"Release"),args.steam,args.gog)
    print(json.dumps(result,indent=2))
    require(not result["differences"],"weather differs with matching sliders")
