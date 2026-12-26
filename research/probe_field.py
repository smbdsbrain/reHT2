"""Race clocks, reserves and radio after cab exchanges on external data."""
import re

import probe_handover as handover
from probe_continuity import compare
from probe_depots import TARGETS,digest,fingerprint,ref,require

RUN="field-20261226"
ATOMIC=185
CASES=("HIRE-45","HIRE-46","HIRE-47","FIRM-24","FIRM-25","ORDER-44","ORDER-45","ORDER-46",
       "FLOW-29","FLOW-30","FLOW-31","HUD-37","CB-19","CB-20","CLOCK-10","SAVE-44","SAVE-45")


def verdict(case):
    return "internal"


def inspect(run,folder,partial,whole,lost):
    one=partial["career"]["workers"][0]
    resumed=whole["job"]
    drop=lost["career"]["workers"][0]
    require(one["field"]==resumed["field"]==drop["field"]==2 and
            drop["race_tick"]==65 and one["race_tick"]==90 and resumed["race_tick"]==350 and resumed["tick"]==191 and
            one["winner"]==resumed["winner"]==drop["winner"]==-1 and
            resumed["place"]==2 and not resumed["ahead"] and "P 2/2" in partial["crew_page"][3],
            "anonymous rival or bonus lost")
    solo=[r["rivals"][0]["mm"] for r in (drop,one,resumed)]
    require(0<solo[0]<solo[1]<solo[2] and all(not r["rivals"][0]["carrier"] for r in (one,drop,resumed)),
            "wrong cab or duplicate rival")
    # Use the same paid hire as the single-rival branch. Advance a field
    # until both reserves have entered, then replay just the last 300 ticks.
    leave="--business 17 exchange 2"
    back="--business 14220 exchange 2 --business 14330 exchange 2 --business 14380 exchange 2"
    cut=folder/"field.rhtk"
    direct=folder/"direct-field.rhtk"
    replay=folder/"replay-field.rhtk"
    start=run(90,leave,auto=True)
    later=run(14200,leave,auto=True,save=cut)
    tail=run(300,back,auto=True,load=cut,save=replay)
    full=run(14500,leave+" "+back,auto=True,save=direct)
    compare(tail,full,replay,direct)
    require(tail["resumed"]==14200 and tail["crew_page"]==full["crew_page"] and
            tail["warehouse_page"]==full["warehouse_page"],"page or seek")
    first=start["career"]["workers"][0]
    last=later["career"]["workers"][0]
    job=tail["job"]
    staff=tail["career"]["workers"][0]
    events=full["career"]["log"]
    shots=(first,last,job)
    grid=[r["rivals"] for r in shots]
    require([a["field"] for a in shots]==[4,6,6] and [a["race_tick"] for a in shots]==[90,14200,14500] and
            all(a["winner"]==-1 for a in shots) and job["tick"]==121 and job["place"]==4 and not job["ahead"]
            and not staff["rivals"] and not staff["field"] and first["ticket"]==last["ticket"]==
            tail["career"]["ticket"]==one["ticket"] and staff["ticket"]==27,
            "changed race, driver or ticket")
    require(all([r["carrier"] for r in row]==[29,12,22,14,28] for row in grid) and
            all([r["slot"] for r in row]==[25,17,22,21,25] for row in grid) and
            all(not (r["finish"] or r["retired"] or r["credit_micro"]) for row in grid for r in row),
            "changed competitors")
    require([r["start"] for r in grid[0]]==[1,1,1,0,0] and
            all([r["start"] for r in row]==[1,1,1,10620,14160] for row in grid[1:]) and
            all(a["mm"]<b["mm"]<c["mm"] for a,b,c in zip(*grid)),"reserve schedule")
    require("P 4/4" in start["crew_page"][3] and "P 4/6" in later["crew_page"][3] and
            "PLACE  4" in tail["warehouse_page"][-2] and " P " not in tail["crew_page"][3],
            "stale field on screen")
    switches=[e for e in events if e["action"]=="exchange"]
    require([e["tick"] for e in switches]==[16,14219,14329,14379] and
            all(e["result"]=="switched" and e["tick"]==e["road"] for e in switches) and
            all(e["cash"]==p["cash"] and not e["delta"] for e,p in zip(switches,events[1::2])),
            "extra settlement or lost time")
    return dict(solo=solo,slots=[r["slot"] for r in grid[0]],drivers=[r["carrier"] for r in grid[0]],
                start=[[r["start"] for r in row] for row in grid],
                position=[[r["mm"] for r in row] for row in grid],count=[a["field"] for a in shots],
                clocks=[a["race_tick"] for a in shots]+[job["tick"],tail["career"]["road_tick"]],
                switches=[[e["tick"],e["slot"],e["ticket"],e["due"]] for e in switches],
                claim=[job["place"],job["winner"],job["gross_micro"],tail["company"]["cash"]],
                pages=fingerprint([start["crew_page"],later["crew_page"],tail["warehouse_page"]]),
                resume=tail["resumed"],equal=direct.read_bytes()==replay.read_bytes(),journal=digest(replay))


def record(build,tables,local_copy=False):
    return handover.record(build,tables,local_copy,"field",ATOMIC,inspect)


def audit(data,matrix=False):
    require(data["run"]==RUN and set(data["programs"])==TARGETS and set(data["results"])=={"steam","gog"}
            and len(data["cases"])==len(set(data["cases"]))==ATOMIC and
            {"stage_seed","back_time","paid_charge","remote_charge","victory_valid","loss_valid",
             "previous_once","transfer_return","reject_wrong_driver","abort_same","radio_duplicate",
             "radio_retry","anon_peer","late_launch","orders_out","away_reserve"}<=set(data["cases"]),
            "missing field cases")
    binaries={v for a in data["programs"].values() for v in a.values()}
    require(len(binaries)==6 and all(set(b)=={"trip","test"} for b in data["programs"].values()) and
            all(re.fullmatch(r"[a-f0-9]{64}",v) for v in binaries),"mixed programs")
    sources=ref.load(ref.EVIDENCE/"handover-reht2.json")["results"]
    for ed,d in data["results"].items():
        require(isinstance(d,dict) and set(d)==set(sources[ed])|{"field"} and
                all(d[k]==v for k,v in sources[ed].items() if k not in {"journal","panels"}),
                "different hiring, receipts or cab transfer")
        a=d["field"]
        require(isinstance(a,dict),"missing field")
        require(a["start"]==[[1,1,1,0,0],[1,1,1,10620,14160],[1,1,1,10620,14160]] and
                a["slots"]==[25,17,22,21,25] and a["drivers"]==[29,12,22,14,28] and
                a["count"]==[4,6,6] and a["clocks"]==[90,14200,14500,121,14500],"lost entrants or time")
        require(a["switches"]==[[16,19,27,145580],[14219,21,3379215,226480],[14329,19,27,145580],
                                 [14379,21,3379215,226480]] and a["resume"]==14200 and a["equal"] is True,
                "wrong waybill or resume point")
        require(a["solo"]==[125762,126412,138849] and a["position"]==[
            [1137110,1601786,1941266,0,0],[2846331,3052861,3135097,271252,458],
            [2874830,3096886,3162655,292727,18336]] and a["claim"]==[4,-1,7837561529,10057742735],
            "changed distance, winner or settlement")
        require(d["panels"]==handover.PANEL and d["journal"]==handover.JOURNAL[ed] and
                a["pages"]=="aa3788fe8c62680dbea06250389ce040f0f351d74f1d779a1a46c4c6015e9b8d" and
                a["journal"]=={"steam":"7322f3d86596e5b8791acf52d845a5120d9a5bdcf6a7474b83b94afffc536846",
                               "gog":"3b5e373a95dec0690bba96b3df78ef6526e82002d3d35581e4a6ac75bfd08d4d"}[ed],
                "changed panels or journals")
    if matrix:
        rows=ref.matrix_rows(RUN,matrix)
        cells={(case,ed,"sim",platform) for case in CASES for ed in ("steam","gog") for platform in TARGETS}
        require(len(rows)==len(cells) and {(r["id"],r["edition"],r["mode"],r["platform"]) for r in rows}==cells
                and all(r["verdict"]=="internal" and r["actual"]=="evidence/field-reht2.md"
                        and r["original"]=="evidence/field-original.md" for r in rows),"stale field results")


def merge(rows):
    return handover.merge(rows,RUN,audit)


if __name__=="__main__":
    handover.main(__doc__,record,merge)
