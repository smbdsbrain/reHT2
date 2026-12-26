"""Verify the ZIP allow-list, run in a clean directory, optionally exercise local data."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import statistics
import subprocess
from tempfile import TemporaryDirectory
import time
from zipfile import ZipFile

from check_delivery import check, snapshot, stable

PROJECT = Path(__file__).resolve().parents[1]
TOOLS = ("inspect", "replay", "view", "trip", "delivery")
EXE = ".exe" if os.name == "nt" else ""


def extract(archive, dest):
    folder = archive.stem
    check(folder.startswith("reHT2-cli-") and "\\" not in folder, "archive name")
    files = {f"bin/reht2_{name}{EXE}": None for name in TOOLS}
    files.update({"README.txt": "packaging/README.txt", "NOTICE.txt": "packaging/NOTICE.txt",
                  "LICENSE": "LICENSE", "import_game.py": "tools/import_game.py",
                  "examples/flat.drive": "examples/flat.drive"})
    with ZipFile(archive) as handle:
        allowed = {folder+"/"+name for name in files}
        actual = set(handle.namelist())
        check(len(actual) == len(handle.infolist()), "duplicate archive entries")
        check(allowed <= actual <= allowed | {folder+"/bin/", folder+"/examples/"}, "unexpected archive entries")
        for name, source in files.items():
            entry = handle.getinfo(folder+"/"+name)
            check(0 < entry.file_size < 20000000, "file size")
            contents = handle.read(entry)
            if source:
                check(contents == (PROJECT/source).read_bytes(), "changed notice or replay")
            else:
                check(contents[:2] == (b"MZ" if EXE else b"\x7fE"), "binary format")
                if not EXE:
                    check(entry.external_attr >> 16 & 0o111, "missing executable permission")
                for forbidden in (b"vcruntime140", b"msvcp140", b"sdl2.dll", b"libSDL2", b"libasan.so",
                                  b"libubsan.so", b"libGLESv2.dll", b"libegl.dll"):
                    check(forbidden.lower() not in contents.lower(), "unexpected library: "+str(forbidden))
            path = dest/name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(contents)
            if not source:
                path.chmod(0o755)
    return sorted(files)


def test_garage(run, root, tables, save):
    goods, vehicles, vd = (tables/n for n in ("merchandise.txt", "evehicles.txt", "vd.txt"))
    catalog = run("inspect", root, "--vehicles", vehicles, "--dealers", vd)
    check(len(catalog["rows"]) == 160 and len(catalog["models"]) == 28, "dealer tables")
    profile = ["--data", root, "--goods", goods, "--vehicles", vehicles]
    garage = ["--garage", vd, *profile]
    state = ["--company-load", save, "--company-save", save]
    order = run("delivery", *garage, "--owned", 63, "--opening-micro", 40000000000,
                "--reserve", 72, 120000000, "--company-save", save)
    check(order["reserved"]["id"] == 72 and order["balance_micro"] == 39880000000, "booking")
    trade = run("delivery", *garage, *state, "--collect")
    check(trade["owned"] == order["reserved"] and trade["balance_micro"] == 29880000000, "trade")
    trip = run("delivery", *profile, *state, "--solo", "--pilot", "--offer", "AUTO_MECCANO", 19)
    check(trip["delivered"] and trip["company"]["owned"] == 72 and
          trip["company"]["balance_micro"] == 39786794979, "order in the new truck")
    refund = run("delivery", *garage, *state, "--trade", 63)
    check(refund["owned"]["id"] == 63 and refund["balance_micro"] == 49786794979, "refund")
    seeded = run("delivery", *garage, *state, "--populate", 42)
    slots = seeded["market"]
    check(len(slots) == 55 and sum(r[2] == "hire" for r in slots) == 20, "parking inventory")
    seller = next(r for r in slots if r[2] == "sale")
    focus = run("delivery", *garage, "--company-load", save, "--near", *seller[3:6])
    check(focus["status"] == "seller" and focus["node"] == seller[0] and
          focus["selected"]["id"] == seller[1], "reloaded dealer")
    order = run("delivery", *garage, *state, "--near", *seller[3:6], "--call-dealer",
                "--reserve", 72, 120000000)
    check(order["node"] == seller[0] and order["status"] == "reserved" and
          order["transaction_micro"] == -120000000, "radio order")
    repeat = run("delivery", *garage, *state, "--near", *seller[3:6], "--call-dealer",
                 "--reserve", 72, 120000000)
    check(repeat["status"] == "pending" and not repeat["transaction_micro"], "radio double payment")
    # Separate company. The pay slip, the radio debit and the rival's
    # withdrawal must survive an actual packaged run and account reload.
    after = save + ".race"
    trip = run("delivery", *profile, "--offer", "AUTO_MECCANO", 21, "--race", "--pilot", "--hud",
               "--cb", "toggle@1", "--cb", "next@39000", "--cb", "call@39000",
               "--cb", "dump@39000", "--cb", "confirm@39012", "--cb", "confirm@39012",
               "--company-save", after)
    check(trip["delivered"] and trip["cb_spent_micro"] == 1700000000 and
          trip["race"]["rivals"][4]["retired"] == 39012 and trip["race"]["place"] == 5 and
          trip["company"]["balance_micro"] == 44890540896, "rival withdrawal")
    check(trip["hud"]["cash_micro"] == trip["balance_micro"] and trip["hud"]["order"] is None and
          trip["hud"]["time"] == "00:00" and trip["hud"]["tick"] == trip["tick"], "dashboard at receipt")
    next_trip = run("delivery", *profile, "--company-load", after, "--offer", "AUTO_MECCANO", 21,
                    "--solo", "--pilot")
    check(next_trip["delivered"] and next_trip["opening_micro"] == trip["balance_micro"] and
          "cb_spent_micro" not in next_trip, "rival payment after restart")
    recovered=save+".rescue"
    road=run("delivery",*profile,"--offer","AUTO_MECCANO",21,"--race","--pilot","--hud",
             "--fuel-ppm",350000,"--auto-rescue","--cb","toggle@1","--cb","next@39000",
             "--cb","call@39000","--cb","dump@39000","--cb","confirm@39012","--company-save",recovered)
    check(road["delivered"] and road["cb_spent_micro"]==1700000000 and
          road["service_spent_micro"]==3*1153000009 and len(road["road_calls"])==3 and
          all(c["placed"] and c["after_ppm"]==300000 and c["paid_micro"]==1153000009
              for c in road["road_calls"]) and road["company"]["balance_micro"]==41431540869 and
          road["hud"]["service"]["fuel_ppm"]==road["fuel_ppm"]>0,
          "911 after rival withdrawal")
    next_road=run("delivery",*profile,"--company-load",recovered,"--offer","AUTO_MECCANO",21,
                  "--solo","--pilot","--auto-rescue")
    check(next_road["delivered"] and next_road["opening_micro"]==road["balance_micro"] and
          next_road["odometer_mm"]==road["odometer_mm"]+next_road["trip_mm"] and
          len(next_road["road_calls"])==4 and next_road["service_spent_micro"]==4*1153000009 and
          next_road["company"]["balance_micro"]==46705352177,
          "911 settlement after restart")
    roadside=save+".motorist"
    help_run=run("delivery",*profile,"--offer","AUTO_MECCANO",21,"--race","--pilot","--hud",
                 "--fuel-ppm",350000,"--auto-rescue","--cb","toggle@39000","--cb","call@39000",
                 "--cb","help@39000","--cb","confirm@39012","--cb","confirm@39012","--company-save",roadside)
    calls=help_run["road_calls"]
    check(help_run["delivered"] and len(calls)==3 and calls[0]["helper"]==129 and
          calls[0]["paid_micro"]==help_run["cb"][2]["offer"]["price_micro"]==618295138 and
          help_run["cb"][4]["result"]=="unavailable" and "service_micro" not in help_run["cb"][4] and
          "cb_spent_micro" not in help_run and help_run["service_spent_micro"]==2924295156 and
          help_run["hud"]["cash_micro"]==help_run["company"]["balance_micro"]==43666245740,
          "motorist confirmation or duplicate payment")
    resumed=run("delivery",*profile,"--company-load",roadside,"--offer","AUTO_MECCANO",21,
                "--solo","--pilot","--auto-rescue")
    check(resumed["delivered"] and resumed["opening_micro"]==help_run["balance_micro"] and
          resumed["odometer_mm"]==help_run["odometer_mm"]+resumed["trip_mm"],
          "motorist ledger after reload")
    full=run("delivery","--data",root,"--goods",goods,"--offer","AUTO_MECCANO",21,
             "--race","--pilot","--radars","--auto-rescue","--navigation")
    check(full["navigation"]["direct"] and 0<full["navigation"]["remaining_mm"]<10000,
          "road guidance on arrival")
    close=[r for r in full["race"]["rivals"] if r["activations"]]
    check(close and all(r["local_ticks"]>0 and r["handoffs"]<=r["activations"] and
                        r["finish"]>r["last_switch"] for r in close),"physical rivals")
    check(full["delivered"] and len(full["tickets"])==1 and full["tickets"][0]["camera"]==3201 and
          full["fines_micro"]==250000000 and full["service_spent_micro"]==1153000009 and
          full["balance_micro"]==45187540887, "speed camera and service charges")
    stream=run("delivery",*profile,"--offer","AUTO_MECCANO",21,"--race","--pilot","--radars",
               "--auto-rescue","--traffic")
    count=stream["race"]["traffic"]
    check(stream["delivered"] and stream["integrity_ppb"]==1000000000 and not stream["traffic"]
          and not stream["race"]["collisions"] and all(r["finish"] for r in stream["race"]["rivals"])
          and 0<count["oncoming"]<count["created"]==sum(count["classes"]) and min(count["classes"])>0
          and count["created"]==count["removed"]+len(count["active"]) and 3<=count["peak"]<=12
          and count["braking"]>0 and count["following"]>0 and count["profile"]=="traffic-way-v3"
          and count["pass_blocked"]==sum(count["pass_rejected"])>0 and len(count["pass_rejected"])==7
          and count["pass_started"]==count["pass_completed"]+count["pass_cancelled"]+len(count["passes"])
          and len(set(count["targets"]))==len(count["targets"])==7
          and 0<=count["contacts"]<=count["contact_ticks"] and count["max_rooms"]>=3
          and min(count["departures"],count["joins"],count["renewed"])>0
          and all(len(r)==15 and r[6] in count["targets"] and 0<=r[7]<2259 for r in count["active"]),
          "traffic routes")
    check(count["congestion"]["samples"]==stream["race"]["world_tick"]//1104,"congestion cadence")
    incidents=count["incidents"]
    check(incidents["pairs"]+incidents["barriers"]==count["contacts"],"traffic impact classification")
    water=run("delivery","--water-scan","--data",root,
              keys=b"3 room_aa_000 0 0 447 0 0 room_aa_000 0 0 446.9 0 0 room_aa_000 0 0 446.9 0 1\n")
    check(water==dict(profile="water-v1",rooms=156,zones=163,samples=[0,1,0]),"water threshold")
    panel=run("delivery","--map-scan","--data",root,
              keys=b"6 0 tab 1 goal 664 60 site 6 120 p 700 site 0 701 clear\n")
    views=panel["frames"]
    check(panel["profile"]=="map-v1" and views[0]["pins"]==183 and views[1]["target"]=="node_store_0900"
          and views[2]["visible"] and views[3]["current"][4] and views[3]["signals"]==1
          and not views[4]["visible"] and views[5]["target"] is None,"road map and pager")
    event=save+".road"
    rocks=run("delivery","--rock-scan","--data",root,"--save",event,
              keys=b"10 2 0 -1 6 1 0 18000 500 72000 -1 6 1 0 18000 500\n")
    again=run("delivery","--rock-scan","--data",root,"--resume",event,
              keys=b"0 2 72000 -1 6 1 0 18000 500 72000 0 6 -1 0 18000 500\n")
    clear,hit=rocks["samples"]
    check(rocks["profile"]=="rock-scan-v1" and len(rocks["atlas"])==11 and not clear["hit"]
          and hit["hit"] and hit["closed"] and hit["integrity_ppb"]<1000000000
          and again["samples"][0]==hit and not again["samples"][1]["hit"],"rockfall reload")
    fork=run("delivery","--works-scan","--data",root,"--vehicles",vehicles,
             keys=b"6 1450 0 1 28 158 33529 0 6000 24\n")
    check(fork["detours"]==1 and not fork["contacts"] and fork["samples"][-1][2][1]==157,"detour at fork")
    atlas=run("delivery","--works-map","--data",root,keys=b"42 12 1 0 0 0 0\n")
    works=atlas["samples"][0]["roadworks"]
    check(atlas["profile"]=="works-map-v1" and atlas["walls"]==22767 and len(atlas["sites"])==17 and
          works["rollers"]==[759,760,511,512] and works["workers"]==works["welds"]==works["signs"]==2
          and works["barriers"]==19 and works["next"]==72000,"roadwork assets")
    for closure in (13,14):
        test=run("delivery","--works-scan","--data",root,"--vehicles",vehicles,
                 keys=f"{closure} 10800 0 2 28 1468 70000 0 12000 28 1516 67000 1 12000\n".encode())
        bridge_end=test["samples"][-1]
        check(test["profile"]=="works-scan-v1" and test["roadworks"]["barriers"]==32
              and not test["contact_ticks"] and not test["contacts"] and bridge_end[1]==closure
              and all(c[3]>1050000 and c[8] for c in bridge_end[2:]),"bridge diversion")
    for issue in (0,1):
        keys=f"223 1 10000 45 0 14000 {issue} 0 1350 0 1000 0 1800\n".encode()
        scene=run("delivery","--patrol-scan","--data",root,"--vehicles",vehicles,keys=keys)
        response=scene["patrols"]
        check(scene["profile"]=="patrol-v1" and scene["lights"]==54 and scene["variant"]==54 and
              scene["mass_g"]==1950000 and not scene["contacts"] and not scene["player_hits"] and
              not scene["forbidden"] and response["calls"]==response["crossed_red"]==issue and
              scene["stops"]==1-issue and bool(scene["samples"][-1][6])==bool(issue),"priority signal")
        if not issue:
            patrol_stops=scene["stops"]
    case=run("delivery","--incident-scan","--data",root,"--vehicles",vehicles,
             keys=b"734 1 28 28 0 20000 1800 300 480 1440 3600\n")
    incident=case["incidents"]
    check(case["profile"]=="incident-v1" and not case["observer_hits"] and not case["obstacle_hits"] and
          case["contact_ticks"]==incident["pairs"]==incident["episodes"]==incident["backouts"]==1 and
          not incident["barriers"] and not incident["withdrawn"] and not incident["submerged"] and
          incident["stops"]==incident["resumed"]==2 and incident["last"][1:3]==[1,2] and
          any(s[-1][4]<0 and s[-1][5]==3 for s in case["samples"]) and
          all(c[:2]==[i+1,1] and c[3]>150000 for i,c in enumerate(case["samples"][-1][-2:])),
          "traffic did not recover from a collision")
    jam=run("delivery","--jam-scan","--data",root,"--vehicles",vehicles,keys=b"734 1 28 4200 10800 10800\n")
    held,end=jam["samples"][350],jam["samples"][-1]
    check(jam["profile"]=="queue-v1" and jam["goal"]==208 and jam["walls"]==22786 and
          held[:8]==[4200,3,5,1,3,0,0,0] and end[:8]==[10800,9,0,1,6,3,3,0] and
          all(c[:2]==[i+1,1] and c[2]>150000 and c[6]==0 for i,c in enumerate(end[8:])),
          "traffic did not clear the obstruction")
    parking=run("delivery","--parking-scan","--data",root,"--vehicles",vehicles,
                keys=b"0 1 4 333 76 100 0 100 2499 2500\n")
    rows=[frame[0] for frame in parking["samples"]]
    check(parking["profile"]=="parking-v1" and (parking["stands"],parking["stores"])==(61,58) and
          [r[3] for r in rows]==["offer","preparing","preparing","driving"] and
          [r[5] for r in rows]==[0,0,0,2500] and rows[-1][7]>0,"release after parking delay")
    probe=run("delivery","--traffic-route-scan","--data",root,
              keys=f'1 {count["targets"][0]} 0 0 99999 0 0 0\n'.encode())
    check(probe==dict(profile="traffic-path-v1",links=2259,targets=count["targets"],samples=[None]),
          "traffic path selection")
    lane=run("delivery","--traffic-lane-scan","--data",root,
             keys=f'1 {count["targets"][0]} 0 0 99999\n'.encode())
    check(lane==dict(profile="traffic-lane-v1",links=2259,targets=count["targets"],samples=[None]),
          "traffic lane selection")
    lights=run("delivery","--signal-scan","--data",root,
               keys=b"3 room_ap_048 -2980 -4650 0 0 600 room_ap_048 -2980 -4650 0 0 1800 room_ap_048 -2950 -4650 0 0 1800\n")
    check(lights==dict(profile="signal-v1",rooms=54,samples=[[2,0,3,20,20000,20000,0],
          [6,3,0,20,20000,20000,1],[6,3,0]]),"stop line and phase")
    return {"rock_sites":len(rocks["atlas"]),"rock_detours":fork["detours"],
            "works_sites":len(atlas["sites"]),"works_barriers":works["barriers"],
            "works_workers":works["workers"],"works_distance_mm":[c[3] for c in bridge_end[2:]],
            "patrol_stops":patrol_stops,"patrol_calls":response["calls"],"patrol_red":response["crossed_red"],
            "water_zones":water["zones"],"incident_tick":incident["last"][0],
            "incident_backouts":incident["backouts"],"incident_resumed":incident["resumed"],
            "traffic_started":count["pass_started"],"traffic_completed":count["pass_completed"],
            "traffic_blocked":count["pass_blocked"],"traffic_created":count["created"],"traffic_oncoming":count["oncoming"],
            "traffic_departures":count["departures"],"traffic_joins":count["joins"],
            "traffic_renewed":count["renewed"],"traffic_rooms":count["max_rooms"],
            "motorist_balance_micro":help_run["balance_micro"],
            "radar_balance_micro":full["balance_micro"],"continued_odometer_mm":next_road["odometer_mm"],
            "continued_balance_micro":next_road["balance_micro"],
            "rescue_balance_micro":road["balance_micro"],"negotiated_balance_micro": trip["balance_micro"], "dealer_orders": 2, "garage_balance_micro": refund["balance_micro"],
            "radio_balance_micro": repeat["balance_micro"], "parked": len(slots)}


def exercise(archive, dest, local, tables=None):
    files = extract(archive, dest)
    env = {k: os.environ[k] for k in ("SystemRoot", "WINDIR", "TEMP", "TMP", "LANG") if k in os.environ}
    env["PATH"] = ""
    summary = {"archive": archive.name, "bytes": archive.stat().st_size,
               "sha256": sha256(archive.read_bytes()).hexdigest(), "files": files, "installs": {}}

    def run(name, *args, error=False, keys=None):
        command = [str(dest/"bin"/("reht2_"+name+EXE)), *map(str, args)]
        p = subprocess.run(command, cwd=dest, env=env, capture_output=True, timeout=60, input=keys)
        if error:
            expected=b"--data ROOT" if error is True else error
            check(p.returncode==2 and expected in p.stderr, (name,p.returncode,expected,p.stderr[:200]))
            return
        check(not p.returncode and not p.stderr, (name, p.returncode, p.stderr[:200]))
        return json.loads(p.stdout)

    run("delivery", error=True)
    sight=run("delivery","--traffic-scan",keys=b"2 0 0 0 0 12 0 0 0 0 0 0 0 12 0 0 3.14159265\n")
    check(sight=={"profile":"traffic-v1","samples":[[12000,0,0,1],[12000,0,1,0]]},"traffic direction")
    run("delivery","--data",".","--parking","--race","--pilot",error=b"parking_requires_traffic")
    groups=run("delivery","--congestion-scan",keys=b"2 0 3 0 0 0 0 1 19999 0 0 0 1 30000 0 0 4999 1")
    check(groups==dict(period=1104,groups=[[0,0],[3,1]]),"traffic queue detector")
    for data,reason in [(b"0",b"invalid_congestion_count"),(b"1 65",b"invalid_congestion_group"),
                        (b"1 1 0 0 0 0 3",b"invalid_congestion_body"),(b"1 0 1",b"unexpected_congestion_tail")]:
        run("delivery","--congestion-scan",keys=data,error=reason)
    run("delivery","--data",".","--roadworks","--race","--pilot",error=b"roadworks_require_traffic")
    run("delivery","--map-scan","--data",".",keys=b"0",error=b"invalid_map_count")
    run("delivery","--rock-scan","--data",".",keys=b"1 257",error=b"invalid_slide_count")
    run("delivery","--rock-scan","--data",".","--load","f",keys=b"1 1",error=b"invalid_slide_file")
    run("delivery","--works-map","--data",".",keys=b"42 0 1025",error=b"invalid_work_count")
    for data,reason in [(b"1",b"invalid_work_sample"),(b"0 1 0 0",b"invalid_work_setup"),
                        (b"0 100 101 1",b"invalid_work_setup"),(b"1 5 0 1 28 1 1 0 0 6",b"invalid_work_window")]:
        run("delivery","--works-scan","--data",".","--vehicles","none",keys=data,error=reason)
    run("delivery","--data",".","--patrols","--race","--pilot",error=b"patrols_require_traffic")
    controls=run("delivery","--patrol-rules",keys=b"1 2 1000 39999 1 1300 0 0 0")
    check(controls==dict(profile="patrol-rules-v1",samples=[[1,1,0,0,0,18056]]),"patrol rules")
    for data,reason in [(b"4097",b"invalid_patrol_count"),(b"1 2",b"invalid_patrol_sample"),
                        (b"1 1 1001 15 0 10 0 0 0",b"invalid_patrol_state"),
                        (b"1 1 0 0 0 0 0 0 0 x",b"unexpected_patrol_tail")]:
        run("delivery","--patrol-rules",keys=data,error=reason)
    for data in [b"223 1 0 45 0 14000 1 1 1350 0 1000 0 0",b"223 1 10 45 0 0 0 0 20 60 1000 0 0"]:
        run("delivery","--patrol-scan","--data",".","--vehicles","none",keys=data,error=b"invalid_patrol_setup")
    run("delivery","--water-scan","--data",".",keys=b"0",error=b"invalid_sample_count")
    for data in [b"0 1 1 1 0 28001 1 0 0 0 100",b"0 1 1 1 0 0 0 1 10 5 100",
                 b"0 1 1 1 1 1 0 0 0 0 10801",b"0 1 1 1 1 1 0 0 0 0 500 1"]:
        run("delivery","--incident-scan","--data",".","--vehicles","none",keys=data,error=b"invalid_incident_setup")
    for data,reason in [(b"1",b"invalid_jam_sample"),(b"0 1 22 10 5 9",b"invalid_jam_time"),
                        (b"0 1 22 1 1 21601",b"invalid_jam_time"),(b"0 1 22 1 1 1 1",b"invalid_jam_time")]:
        run("delivery","--jam-scan","--data",".","--vehicles","none",keys=data,error=reason)
    # TrafficStream has 20 stands. An allowed but truncated sample must reach the row parser.
    for data,reason in [(b"0 20 1", b"invalid_parking_sample"),(b"0 21 1", b"invalid_parking_count"),
                        (b"0 1 1 1 0 0", b"invalid_hire_until"),
                        (b"10 1 1 1 0 4 1", b"invalid_parking_time"),(b"0 1 1 1 0 4 5 6", b"unexpected_parking_tail")]:
        run("delivery","--parking-scan","--data",".","--vehicles","none",keys=data,error=reason)
    run("delivery","--data",".","--signals","--race","--pilot",error=b"incompatible_signals")
    run("delivery","--data",".","--signals","--traffic","--signal-offset","3600","--solo","--pilot",
        error=b"incompatible_signals")
    run("delivery","--signal-scan","--data",".",keys=b"0\n",error=b"invalid_sample_count")
    run("trip", error=True)
    run("view", error=True)
    check(run("replay", "--drive", "examples/flat.drive")["ticks"] == 10000, "synthetic replay")
    states=run("delivery","--activity-scan",
               keys=b"7 1 80001 1 80000 2 110000 1 110000 1 249999 1 250000 1 110000")
    check(states=={"profile":"activity-v1","samples":[0,1,0,1,1,0,0]},"independent rival motion")
    if not local:
        return summary
    for edition in ("gog", "steam"):
        root = Path(os.environ["HT2_"+edition.upper()]).resolve()
        before = snapshot(root)
        data = ["--data", root]
        ranks=run("delivery","--rank-scan","0900",*data,
                  keys=b"5 0 1 348 720 5 352 720 5 0 1 352 720 5 348 720 5 "
                       b"0 1 352 720 5 352 726 5 0 1 352 720 5 352 739 5 1 0 352 720 5")
        check(ranks=={"profile":"road-rank-v1","samples":[[2,2],[2,1],[2,1],[2,2],[2,2]]},
              "divided road and rank changes")
        paths=run("delivery","--rejoin-scan","0900",*data,
                  keys=b"3 373 720 5 -0.56 373 720 5 1.57 373 720 110 0")
        south,north,missing=paths["samples"]
        check(paths["profile"]=="rejoin-v1" and south["guide"]["exit"]==[348,700,5]
              and north["guide"]["exit"]==[365,750,5] and missing is None
              and south["drive_mm"]-north["drive_mm"]>3300000,"return from shoulder")
        stats = run("inspect", root)
        check(stats["totals"]["RSEG"] == 2259 and stats["totals"]["GROM"] == 941, "road inventory")
        view = run("view", *data, "--headless")
        check(view["triangles"] == 4569 and view["batches"] == 17, "BF")
        bridge = run("trip", *data, "--headless", "--route", "shuttle", "--mix")
        check(bridge["crossings"] == 20 and bridge["min_contacts"] == 4 and bridge["mixed_blocks"], "passage")
        timings, rss = [], []
        for _ in range(7):
            tic = time.perf_counter_ns()
            row = run("delivery", *data)
            timings.append(round((time.perf_counter_ns()-tic)/1e6, 3))
            rss.append(row["peak_rss_bytes"])
            check(row["tick"] == 43327 and row["balance_cents"] == 131120 and row["delivered"], "delivery")
        state = edition+".rht"
        html = edition+".html"
        partial = run("delivery", *data, "--save", state, "--at", 21000)
        check(not partial["delivered"], "premature delivery")
        final = run("delivery", *data, "--resume", state, "--report", html)
        check(stable(final) == stable(row) and (dest/html).is_file(), "package round trip")
        garage = test_garage(run, root, tables, edition+".rhtc") if tables else {}
        check(snapshot(root) == before, "installation changed")
        summary["installs"][edition] = {**garage,
            "segments": stats["totals"]["RSEG"], "triangles": view["triangles"], "crossings": bridge["crossings"],
            "receipt_tick": final["tick"], "paid_cents": final["paid_cents"], "resumed": True,
            "delivery_ms": timings, "median_ms": statistics.median(timings), "peak_rss_bytes": max(rss)}
    return summary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--local", action="store_true")
    parser.add_argument("--tables", type=Path, help="also test trading with external text tables")
    args = parser.parse_args()
    if args.tables and not args.local:
        parser.error("--tables requires --local")
    packages = list(args.directory.glob("reHT2-cli-*.zip"))
    check(len(packages) == 1, "expected exactly one package")
    with TemporaryDirectory(prefix="reHT2 unpack ") as folder:
        print(json.dumps(exercise(packages[0], Path(folder), args.local, args.tables.resolve() if args.tables else None), indent=2))
