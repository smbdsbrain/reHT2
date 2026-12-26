"""Reduce private Wine traces to numeric evidence. Never import or run a reHT2 binary."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path

from ref_inputs import digest, require
from reference.waybill import snapshot
from reference.cockpit import CAMERA


def read(path):
    return json.loads(path.read_bytes())


def identity(root, edition):
    profile = read(root/("profile.json" if (root/"profile.json").exists() else "final-profile.json"))
    require(profile.get("edition") == edition and profile.get("mode") == "sim" and profile.get("complete")
            and profile.get("exit") == 0 and profile.get("modified") in ([],{},False), "unclean session")
    require(profile["binaries"]["king.exe"] in CAMERA, "unsupported camera")
    return profile


def controls(root):
    runs, held = [], set()
    counts = Counter()
    for line in (root/"control").read_text().splitlines():
        t, kind, *args = json.loads(line)
        if kind == "command":
            if args[0].startswith("go "):
                runs.append([])
        elif kind == "pose":
            runs[-1].append(args[0])
        elif kind in ("+", "-"):
            key = args[0]
            require((key in held) == (kind == "-"), "unpaired key")
            if kind == "+":
                held.add(key)
            else:
                held.remove(key)
        counts[kind] += 1
    require(not held and runs and all(runs) and runs[0][0] <= 5 and runs[-1][-1] >= 18140,
            "incomplete route")
    require(all(b-a <= 25 for rows in runs for a, b in zip(rows, rows[1:])), "route sample gap")
    require(all(b[0] <= max(a)+30 for a, b in zip(runs, runs[1:])), "uncovered interval")
    return dict(sha256=digest(root/"control"), poses=counts["pose"], saves=counts["save"],
                presses=counts["+"], legs=[[r[0], max(r), r[-1]] for r in runs])


def crossing(path):
    rows = read(path)
    require(rows and rows[0]["remaining"] > 0 and rows[-1]["remaining"] == 0, "no receipt")
    i = next(i for i, r in enumerate(rows) if r["remaining"] == 0)
    require(all(r["remaining"] == 0 for r in rows[i:]) and i > 0, "unstable timer")
    require(all(r["key"] in ("Up", "Down", None) for r in rows), "manual unload")
    start = rows[0]["t"]
    require(rows[-1]["kmh"] == 0 and math.dist(rows[-1]["pose"][:2], (2377.5, -550)) < 5,
            "wrong approach")
    return dict(sha256=digest(path), samples=len(rows), initial=rows[0]["pose"],
                stopped=rows[-1]["pose"],
                last_active=rows[i-1], first_zero=rows[i], elapsed_s=rows[i]["t"]-start,
                keys=[[round(r["t"]-start, 5), r["key"]] for j, r in enumerate(rows)
                      if not j or r["key"] != rows[j-1]["key"]])


def check(branches):
    load = branches["load"]
    require(load["count"] == 1 and (load["source"], load["target"], load["cargo"]) == (3, 9, 26)
            and load["integrity"] == 1 and load["remaining"] > 0, "wrong offer")
    for name in ("before", "idle", "minus-idle"):
        s = branches[name]
        require(s["count"] == 1 and all(load[k] == s[k] for k in
                ("source", "target", "cargo", "quantity", "duration", "metres", "rate"))
                and s["remaining"] > 0 and s["cash"] == branches["before"]["cash"]
                and s["integrity"] == branches["before"]["integrity"], "changed offer")
    for prefix, sign in (("", 1), ("minus-", -1)):
        prior, paid, again = [branches[prefix+k] for k in ("idle", "paid", "again")]
        require(prior["clock"] < paid["clock"] < again["clock"] and
                paid["count"] == again["count"] == 0 and paid["cash"] == again["cash"] and
                sign*(paid["cash"]-prior["cash"]) > 0, "unconfirmed payment or penalty")
    if "first" in branches:
        require(branches["first"]["count"] == 0 and branches["first"]["cash"] == branches["paid"]["cash"],
                "repeat disagrees")


def pedal(path, i):
    data = read(path)
    points = data["samples"]
    require(len(points) >= 100 and points[0]["kmh"] == points[-1]["kmh"] == 0, "incomplete drive")
    commands = data["commands"]
    base = points[0]["before"][0]
    def mid(x):
        return round(((x["before"][0]+x["after"][0])/2-base)*120/1e9)
    edges = [mid(c) for c in commands if c["key"] != "Control_L"]+[mid(points[-1])]
    kick = any(c["key"] == "Control_L" for c in commands)
    require(kick == bool(i%2), "pedal order")
    return dict(sha256=digest(path), role="holdout" if i >= 2 else "fit",
                kick=kick, edges=edges, peak=max(r["kmh"] or 0 for r in points),
                metres=math.dist(points[0]["view"][:2], points[-1]["view"][:2]))


def extract(road, lab, ed, annotation, dock=None):
    # The first experiment kept the launch trace in a separate directory.
    profile = identity(road, ed)
    names = ("load", "before", "idle", "paid", "again", "minus-idle", "minus-paid", "minus-again")
    saves = {k: snapshot(road/(k+".pl1")) for k in names}
    if (road/"first.pl1").exists():
        saves["first"] = snapshot(road/"first.pl1")
    elif snapshot(road/"post.pl1")["count"] == 0:
        saves["first"] = snapshot(road/"post.pl1")
    check(saves)
    view = crossing(road/"gate.json")
    require(abs(view["last_active"]["remaining"]-saves["idle"]["remaining"]) < 9, "timer mismatch")
    require(annotation["receipt_sha256"] == digest(road/"receipt.png"), "check receipt annotation")
    profile2 = identity(lab, ed)
    require(profile2["binaries"] == profile["binaries"], "different controls")
    replay = None
    if dock:
        require(identity(dock, ed)["binaries"] == profile["binaries"], "replay identity")
        repeated = {k: snapshot(dock/(k+".pl1")) for k in names if k != "load"}
        check(dict(load=saves["load"], **repeated))
        require(all(repeated[k]["cash"] == saves[k]["cash"] for k in repeated), "replay cash")
        replay = dict(gate=crossing(dock/"gate.json"), receipt=digest(dock/"receipt.png"),
                      saves={k: v["sha256"] for k, v in repeated.items()},
                      paid=repeated["paid"]["cash"], cancelled=repeated["minus-paid"]["cash"])
    return dict(source="king.exe/wine-sim-0302-0900", edition=ed, inputs=profile["binaries"],
                unchanged=profile["files"], saves=saves, route=controls(road), gate=view,
                panel=annotation, replay=replay, pedals=[pedal(lab/f"pass{i}.json", i) for i in range(4)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("edition", choices=["gog", "steam"])
    parser.add_argument("road", type=Path)
    parser.add_argument("pedals", type=Path)
    parser.add_argument("panel", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--dock", type=Path, help="independent --freight finish output")
    args = parser.parse_args()
    panel = read(args.panel)
    result = extract(args.road, args.pedals, args.edition, panel.get("panel", panel), args.dock)
    args.out.write_bytes((json.dumps(result, indent=1)+"\n").encode())
    print(args.edition, result["route"]["poses"], "samples")


if __name__ == "__main__":
    main()
