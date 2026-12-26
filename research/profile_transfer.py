"""Pass one in-flight driver book to another build. Keep raw saves out of evidence."""
import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from compare_race import ARCHIVE,ref,digest,require
from probe_encounter import fleet_program,frame

PATH=("win64","linux64","win32","win64")
REPORT=ref.EVIDENCE/"encounter-transfer.json"


def audit(data,baseline):
    require(set(data)=={"steam","gog"},"transfer coverage")
    for ed,chain in data.items():
        require(len(chain)==4,"transfer chain")
        previous=None
        frames=baseline["results"][ed]["encounter"]["frames"]
        for i,row in enumerate(chain):
            require(row["program"]==baseline["programs"][PATH[i]] and row["from"]==previous and
                    row["tick"]==2658+min(i,2) and row["sequence"]==i+1 and
                    row["contact"]==frames[1]["contact"] and len(row["book"])==64,"transfer mismatch")
            previous=row["book"]
        require(chain[0]["state"]==frames[1] and chain[2]["state"]==chain[3]["state"]==frames[3],
                "resumed a different cab, contract or clock")
        require(chain[1]["state"]["owner"][7]==frames[1]["owner"][7] and
                chain[1]["state"]["staff"][7]==frames[1]["staff"][7],"repeated impact")
        require(len({x["book"] for x in chain})==4,"stale save revision")


def run(program,tables,dest,index):
    baseline=ref.load(ref.EVIDENCE/"encounter-reht2.json")
    target=ref.platform_of(program)
    require(target==PATH[index] and digest(program)==baseline["programs"][target],"wrong transfer executable")
    dest.mkdir(parents=True,exist_ok=True)
    data=ref.load(dest/f"{index-1}.json") if index else {"steam":[],"gog":[]}
    for ed,chain in data.items():
        root=ARCHIVE/ed/"lab13/game"
        goods=tables/"merchandise.txt"
        ev=tables/"evehicles.txt"
        vd=tables/"vd.txt"
        with TemporaryDirectory() as td:
            work=Path(td)
            book=work/"book.rhtb"
            def invoke(*args):
                p=subprocess.run([program,*args,"--data",root,"--goods",goods,"--vehicles",ev],
                                 capture_output=True,timeout=12)
                require(not p.returncode and not p.stderr,(ed,p.stderr[:150]))
                return json.loads(p.stdout)
            previous=None
            if index:
                prior=dest/f"{ed}-{index-1}.rhtb"
                previous=digest(prior)
                require(chain[-1]["book"]==previous,"broken transfer")
                book.write_bytes(prior.read_bytes())
                initial=work/"resume.rhtc"
                state=invoke("--profiles",book,"--quick-load","--company-save",initial)
                require(state["tick"]==chain[-1]["tick"] and state["active"]=="Иван" and
                        state["quick"]==index and state["encounters"]==chain[-1]["contact"],"invalid checkpoint")
            else:
                test=fleet_program(program)
                require(digest(test)==baseline["fleet_programs"][target],"wrong test executable")
                subprocess.run([test,"--fleet",root,goods,ev,work],capture_output=True,check=True,timeout=12)
                initial=work/"pair.rhtc"
            cmd=["--drive",str(5 if not index else 1),"N","0","0","C"] if index<3 else []
            current=work/"new.rhtc"
            f=frame(invoke("--garage",vd,"--firm","--company-load",initial,"--company-save",current,*cmd))
            add=[] if index else ["--register","Иван"]
            meta=invoke("--profiles",book,*add,"--company-load",current,"--quick-save")
            require(meta["active"]=="Иван" and meta["encounters"]==f["contact"] and
                    meta["balance_micro"]==f["cash"] and meta["tick"]==f["tick"],"profile state drift")
            output=dest/f"{ed}-{index}.rhtb"
            with output.open("xb") as file:
                file.write(book.read_bytes())
            chain.append(dict(program=digest(program),tick=f["tick"],sequence=meta["quick"],state=f,
                              contact=meta["encounters"],book=digest(output),**{"from":previous}))
    with (dest/f"{index}.json").open("x",encoding="utf-8") as file:
        json.dump(data,file)
    if index==3:
        audit(data,baseline)
        REPORT.write_bytes((json.dumps(data,indent=1)+"\n").encode())
    print(target,index,"both editions passed")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("program",type=Path)
    p.add_argument("tables",type=Path)
    p.add_argument("dest",type=Path)
    p.add_argument("index",type=int,choices=range(4))
    a=p.parse_args()
    run(a.program,a.tables,a.dest,a.index)
