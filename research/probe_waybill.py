"""Verify the warehouse page and quote projections on one installed data set per edition."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from atomic_build import delivery_program,probe_program
from probe_depots import SOURCE,TARGETS,ARCHIVE,digest,fingerprint,ref,require,archived,supply

RUN="waybill-20261226"
CASES=[f"ORDER-{n:02}" for n in (5,7,8,12,13,14)]


def query(binary,data,goods,stock,commands):
    p=subprocess.run([binary,"--depot-scan","--data",data,"--goods",goods,"--supply",stock],
                     input=("\n".join(commands)+"\n").encode(),capture_output=True,timeout=60)
    require(not p.returncode and not p.stderr,("warehouse",p.returncode,p.stderr[:100]))
    rows=[json.loads(line) for line in p.stdout.splitlines()]
    require(len(rows)==len(commands),"missing response")
    return rows


def exercise(slot,item,gate=104,target=3,force=20000,place=1,finish=0,age=10):
    return f"Sheet 0 {slot} {gate} {target} {item} {force} {place} {finish} {age}"


def verify(sheet,record,resistance,tech,index,leg,impact,place,finish,age):
    first,last=struct.unpack_from("<II",tech,33)
    payload,_,h,w=struct.unpack_from("<4f",tech,57+index*2416+272)
    trailer,=struct.unpack_from("<I",tech,57+index*2416+2376)
    roles=record["carriers"]
    if (index>=last or trailer or ("cars" if index<first else "trucks") not in roles
            or "fuel" in roles or "illegal" in roles):
        require(sheet is None,("unsupported truck or payload",index,record["id"]))
        return "unavailable"
    require(sheet is not None,("rejected product",index,record["id"]))
    qty_mass=payload/record["count"]
    qty_vol=h*w/record["unit_weight_t"]
    qty=.85*min(qty_mass,qty_vol)
    mass=qty*record["count"]
    volume=qty*record["unit_weight_t"]
    price=math.sqrt(float(str(record["max_qty"]).replace("#",""))*qty)
    # The route inspector gives the two distances in mm. Its 0.5 mm resolution
    # permits up to 259 millionths in a first-place truck quote.
    rate=3*(leg[0]*(.040 if index<first else .115)/1000+(1.2-record["sell_factor"])*price)
    duration=leg[1]/10000
    loss=impact/1000*.02*(1-resistance)
    loss=0 if impact<=2000 or loss<.01 else min(1.,loss)
    expired=age>int(duration*120)
    lost=(1-loss)<.01
    bonus=place==1 and not (finish or lost or expired)
    debit=10*price*loss
    expected=-debit if lost else -10*price if expired else rate*(1.5 if bonus else 1)-debit
    terms=sheet["terms"]
    require(len(terms)==7 and all(abs(x-y)<=.501 for x,y in zip(terms[:5],(
        duration*1000,qty*1e6,mass*1000,volume*1000,(1-resistance)*10000))) and
        abs(terms[5]-rate*100)<=.519 and 0<=sheet["maximum"]/1e6-terms[6]<=1,
        ("wrong terms",index,record["id"],terms))
    require(abs(sheet["free"][0]-1000*(payload-mass))<=.501 and
            abs(sheet["free"][1]-1000*(h*w-volume))<=.501 and
            sheet["volume"]==int(qty_mass>qty_vol),("wrong capacity",index,record["id"]))
    require(abs(sheet["rate"]-rate*1e6)<=174 and abs(sheet["maximum"]-rate*1.5e6)<=260 and
            abs(sheet["net"]-expected*1e6)<=260 and abs(sheet["damage"]-debit*1e6)<=.501 and
            abs(sheet["integrity"]-(1-loss)*1e6)<=.501 and sheet["lost"]==lost and
            sheet["bonus"]==bonus and sheet["expired"]==expired and
            abs(sheet["left"]-max(0,int(duration*120)-age))<=1,
            ("wrong payment",index,record["id"],impact,place,age,sheet,expected))
    lines=sheet["page"]
    require(len(lines)==9 and max(map(len,lines))<=44 and lines[0].endswith(record["id"]) and
            lines[3].endswith("VOLUME" if qty_mass>qty_vol else "MASS"),"truncated page")
    return "volume" if qty_mass>qty_vol else "mass"


def scenes(binary,trip,tables,ed):
    root=ARCHIVE/ed/"lab13/game"
    goods=tables/"merchandise.txt"
    products=tables.parent/"cargo.json"
    reference=ref.load(SOURCE)
    require(digest(goods)==reference["inputs"]["goods"] and digest(products)==reference["inputs"]["cargo"],
            "unsupported table")
    model=ref.load(ref.EVIDENCE/"continuity-reht2.json")["results"][ed]["continuity"]
    require(digest(root/"vehicle.tech")==model["tech"] and digest(root/"king.exe")==model["game"],"edition mismatch")
    cargo=ref.load(products)
    tech=(root/"vehicle.tech").read_bytes()
    resistance=list(map(float,re.findall(rb'\)\s+([\d.]+)\s+\d+\s+"',goods.read_bytes())))
    require(len(cargo)==len(resistance)==107,"incomplete goods")
    with TemporaryDirectory() as folder:
        stock=Path(folder)/"supply.rhto"
        stock.write_bytes(supply(list(archived(ed)),goods)[0])
        require(digest(stock)==model["supply"],"wrong assortment")
        def batch(rows):
            return query(binary,root,goods,stock,rows)
        legs={(g,t):(d,b) for g,t,d,b in batch(["Sites 0"])[0]["legs"]}
        require(len(legs)==440,"incomplete depot graph")
        pairs=[(s,i) for s in range(43) for i in range(len(cargo))]
        sheets=batch([exercise(s,i) for s,i in pairs])
        counts=Counter(verify(a,cargo[i],resistance[i],tech,s,legs[104,3],20000,1,0,10)
                       for (s,i),a in zip(pairs,sheets))
        legs_test=[(s,i,g,t) for g,t in sorted(legs) for s,i in [(21,26),(21,38),(0,106)]]
        quotes=batch([exercise(s,i,g,t) for s,i,g,t in legs_test])
        for (s,i,g,t),a in zip(legs_test,quotes):
            verify(a,cargo[i],resistance[i],tech,s,legs[g,t],20000,1,0,10)
        boundary=[(force,pos,win,age) for force in [0,2000,2001,20000,200000,1000000]
                  for pos,win in [(1,0),(2,0),(6,0),(1,1)] for age in [0,50,208606,208607]]
        projection=batch([exercise(21,26,302,9,*b) for b in boundary])
        for b,a in zip(boundary,projection):
            verify(a,cargo[26],resistance[26],tech,21,legs[302,9],*b)
        control=[r for sample in reference["runs"][ed].values() for r in sample["rows"] if r["role"]!="rival"]
        readback=batch([exercise(r["slot"],r["cargo"],int(r["depot"]),r["target"],0,age=0) for r in control])
        for r,a in zip(control,readback):
            require(a and abs(a["rate"]-r["rate"]*1e6)<1 and abs(a["terms"][0]-r["duration"]*1000)<1 and
                    abs(a["terms"][1]-r["quantity"]*1e6)<1 and abs(a["terms"][2]-r["derived_kg"]*1000)<1 and
                    abs(a["terms"][3]-r["derived_m3"]*1000)<1,"archived lot changed")
        test=projection[0]
        require(test["page"][1]=="LOAD  1.71 T    45.67 M3" and
                test["page"][4]=="FRAGILITY 25%   TIME 28:58   LEFT 28:58" and
                test["page"][5].endswith("MAX $9885"),"reference warehouse page")
        def page(*options):
            args=[trip,"--data",root,"--world","--vehicle","21","--career","0104","--seed","274",
                  "--goods",goods,"--fleet",tables/"evehicles.txt","--dealers",tables/"vd.txt","--supply",stock,
                  "--page","5","--headless","--lite","--quality","2","--ticks","50",*options]
            p=subprocess.run(args,capture_output=True,check=True,timeout=90)
            data=json.loads(p.stdout)
            require(data["ticks"]==50 and data["career"]["gate"]==104,"wrong start")
            return data["warehouse_page"]
        before=page("--free","--solo")
        after=page("--rival","21")
        require(len(before)==12 and len(after)==10 and before[5:9]==after[1:5] and
                "MIRROR" in before[5] and before[10]==after[6] and before[-1].startswith("ENTER") and
                after[-2]=="PLACE  2    NO BONUS" and after[-1]=="ESTIMATE  $1769.14","stale order")
        return dict(game=model["game"],archived=len(readback),counts=dict(counts),pairs=len(sheets),
                    legs=len(quotes),boundary=len(projection),reference=test["terms"],estimate=after[-1],
                    digest=fingerprint([sheets,quotes,projection,before,after]))


def record(build,tables):
    cli=delivery_program(build,"Release")
    trip=cli.with_name("reht2_trip"+cli.suffix)
    test=probe_program(cli,"freight")
    target=ref.platform_of(cli)
    require(target==ref.platform_of(trip)==ref.platform_of(test),"mixed toolchain")
    names=[line.split("\t")[2] for line in (build/"quick-Release.tsv").read_text("utf8").splitlines()
           if line.startswith("freight\t")]
    require(len(names)==len(set(names))==65 and sum(x.startswith("sheet.") for x in names)==34,"freight list")
    subprocess.run([test,"--batch",*names],capture_output=True,check=True,timeout=10)
    return dict(target=target,binaries=dict(trip=digest(trip),delivery=digest(cli),test=digest(test)),
                cases=names,results={ed:scenes(cli,trip,tables,ed) for ed in ("steam","gog")})


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==TARGETS and set(data["results"])=={"steam","gog"}
            and len(data["cases"])==len(set(data["cases"]))==65 and
            {f"sheet.{key}" for key in ("late","first","paid","lost","overtake","locked","preview")}<=set(data["cases"])
            and sum(x.startswith("sheet.") for x in data["cases"])==34,"missing freight checks")
    hashes=set()
    for programs in data["programs"].values():
        require(set(programs)=={"trip","delivery","test"},"missing program")
        hashes.update(programs.values())
    require(len(hashes)==9 and all(re.fullmatch(r"[a-f0-9]{64}",v) for v in hashes),"wrong binary")
    source=ref.load(ref.EVIDENCE/"continuity-reht2.json")["results"]
    for ed,d in data["results"].items():
        require(d["game"]==source[ed]["continuity"]["game"] and d["archived"]==dict(steam=16,gog=23)[ed],
                "different original")
        require(d["counts"]==dict(unavailable=3400,mass=654,volume=547) and d["pairs"]==4601 and
                d["legs"]==1320 and d["boundary"]==96,"missing capacity or settlement coverage")
        require(d["reference"]==[1738389,285440625,1712644,45670,2500,659054,9885] and
                d["estimate"]=="ESTIMATE  $1769.14" and
                d["digest"]=="fec90926c912f5c029bdd6419991df4e8ff5a3dda01ba2b3d25bc109186c1739","changed page")
    if matrix:
        # Supplemental tests cannot overwrite prior evidence against the original.
        import matrix as index
        lines=[r for r in index.table("BASELINE.md") if "waybill-reht2.md" in r[-1]]
        covered={key for r in lines for key in r[0].split()}
        require(set(CASES)<=covered,"missing waybill notes")


def merge(rows):
    require(len(rows)==3 and {row["target"] for row in rows}==TARGETS,"missing platform")
    first=rows[0]
    require(all(r["cases"]==first["cases"] and r["results"]==first["results"] for r in rows),
            "different warehouse results")
    result=dict(run=RUN,programs={r["target"]:r["binaries"] for r in rows},cases=first["cases"],results=first["results"])
    audit(result)
    result["signature"]=fingerprint(result)
    return result


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--build",type=Path)
    mode.add_argument("--merge",type=Path,nargs=3)
    parser.add_argument("--tables",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    if args.build and not args.tables:
        parser.error("--build needs --tables")
    report=merge([ref.load(p) for p in args.merge]) if args.merge else record(args.build,args.tables)
    if args.out.exists():
        prior=ref.load(args.out)
        require(prior.get("run")==report.get("run") and prior.get("target")==report.get("target") and
                "cases" in prior and "results" in prior,"output belongs to a different study")
    args.out.write_bytes((json.dumps(report,indent=1)+"\n").encode())
    print(report.get("target","merged"),"warehouse pages and prices verified")
