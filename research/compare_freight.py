"""Cross-check waybill-v1 and keys-v1 with independent original evidence."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile

import ref_compare as ref
from ref_freight import check
from ref_inputs import digest, require
from check_delivery import EDITIONS
from tolerances import route_check

# Check the independent WAY metric first. F8 length is diagnostic only.
FIELDS = ("profile", "status", "dataset", "edition", "from", "to", "cargo", "truck",
          "way_metres", "kg", "on_board_kg", "received_kg", "length_mm", "duration_s", "deadline_tick",
          "maximum", "rate", "tick", "events", "paid_cents", "balance_cents", "contract_mm",
          "speed_m_s", "progress_mm", "opening_micro", "transaction_micro", "balance_micro")


def settlement(r, start, panel, branch, credit, loss, closing):
    isolated = branch == "invoice"
    cancel = branch == "drop"
    require(r["length_mm"] == round(start["metres"]*1000)
            and abs(r["way_metres"]-start["metres"]) < 1e-6
            and r["contract_mm"] == (r["length_mm"] if isolated else 0)
            and abs(r["duration_s"]-start["duration"]) < (5.1e-5 if isolated else 1e-6)
            and abs(r["rate"]-start["rate"]) < (.00018 if isolated else 1e-6)
            and r["maximum"] == panel["maximum"], "contract regression")
    delta = r["paid_cents"] - (loss if cancel else credit)
    require(delta == 0 and round(closing*100)==r["balance_cents"], "payment regression")
    if not cancel:
        require(r["receipt"]==panel["receipt"] and r["status"]=="paid","receipt mismatch")
    return delta


def play_again(args, reference, cancel):
    """Re-enter the pilot's keyboard stream through the external player port."""
    commands=reference["commands"]
    require(commands[0]=="Num+" and ("Num-" in commands)==cancel, "bad order keys")
    data=("\n".join(commands)+"\n").encode("ascii")
    replay=["--player" if arg=="--pilot" else arg for arg in args]
    run=subprocess.run(replay,input=data,capture_output=True,timeout=30)
    require(run.returncode==(3 if cancel else 0) and not run.stderr,"external driver failed")
    actual=json.loads(run.stdout)
    for k in (*FIELDS,"delivered","xyz","commands","trajectory","steering","key_ticks","warehouse"):
        require(actual[k]==reference[k],f"player replay diverged at {k}")
    return dict(packets=len(commands),sha256=hashlib.sha256(data).hexdigest())


def money(program, root, record, *, pilot=False):
    ed = record["edition"]
    saves = record["saves"]
    check(saves)
    start, prior, panel = saves["load"], saves["before"], record["panel"]
    credit = round((saves["paid"]["cash"]-saves["idle"]["cash"])*100)
    loss = round((saves["minus-paid"]["cash"]-saves["minus-idle"]["cash"])*100)
    args = [program, "--data", root, "--from", "0302", "--to", "0900", "--waybill",
            "AUTO_MECCANO", "21", str(round(start["quantity"]*1e6)),
            str(round(prior["integrity"]*1e9)), str(round(prior["cash"]*1e6)),
            str(panel["rival_arrived"])]
    if pilot:
        args.extend(["--pilot", "--trajectory"])
    # No final balance, payout or advertised price in the model inputs.
    report = {}
    for branch, tail in (("way", []), ("invoice", ["--contract-mm", str(round(start["metres"]*1000))]),
                         ("drop", ["--event", "cancel@600"])):
        p = subprocess.run(args+tail, capture_output=True, timeout=30)
        cancel = branch == "drop"
        require(p.returncode == (3 if cancel else 0) and not p.stderr, f"{branch} failed: {p.stderr[:120]}")
        r = json.loads(p.stdout)
        require(r["profile"] == "waybill-v1" and r["edition"] == EDITIONS[ed][1] and
                (r["from"], r["to"], r["truck"], r["cargo"]) == ("0302", "0900", 21, "AUTO_MECCANO")
                and r["dataset"] == "e43c1a10ae7e5ac", "wrong profile")
        require(r["kg"] == round(start["quantity"]*6) and r["on_board_kg"] == 0 and
                r["received_kg"] == (0 if cancel else r["kg"]) and r["delivered"] != cancel,
                "mass conservation")
        expected = ["offered", "accepted", "loaded"] + (
            ["forfeited"] if cancel else ["arrived", "delivered", "paid"])
        require([e[1] for e in r["events"]] == expected and
                r["balance_micro"] == r["opening_micro"]+r["transaction_micro"], "events or accounting")
        closing = saves["minus-paid" if cancel else "paid"]["cash"]
        delta = settlement(r,start,panel,branch,credit,loss,closing)
        if pilot:
            keys = r["key_ticks"]
            require(set(keys)=={"up", "down", "kickdown", "release"}
                    and sum(keys.values())==r["tick"] and (cancel or min(keys.values())>0),
                    "no player input")
        report[branch] = dict({k: r[k] for k in FIELDS}, receipt=r.get("receipt"), delta_cents=delta)
        if pilot:
            report[branch]["key_ticks"] = keys
            if branch!="invoice":
                report[branch]["replay"] = play_again(args,r,cancel)
            if not cancel:
                report[branch]["motion"] = route_check(r)
    # Mutate only the requested cargo in a temporary process. Leave both installations intact.
    absent = args.copy()
    absent[8] = "MISSING"
    p = subprocess.run(absent, capture_output=True, timeout=30)
    require(p.returncode == 1 and b"invalid_waybill" in p.stderr and not p.stdout, "accepted absent cargo")
    report.update(missing="invalid_waybill", net_cents=credit, forfeited_cents=loss)
    return report


def keyboard(tech, edges, kick):
    lines = ["REHT2-DRIVE 1", "profile keys-v1 1 120", f"vehicle tech2416-way1 {tech} 21", "speed_mm_s 0"]
    for a, b, key in zip([0]+edges, edges, ["Release", "Ctrl+Up" if kick else "Up", "Release", "Down", "Release"]):
        require(b > a, "empty key run")
        lines.append(f"{b-a} {key}")
    return ("\n".join(lines)+"\n").encode()


def approach(program, root, tech, gate, mass, profile="keys-v1"):
    keys = gate["keys"]
    require([key for _, key in keys] == ["Up", "Down", None], "unexpected gate controls")
    edges = [round(t*120) for t, _ in keys]+[720]
    require(edges[0] == 0 and all(a < b for a, b in zip(edges, edges[1:])), "bad gate timestamps")
    lines = ["REHT2-DRIVE 1", f"profile {profile} 1 120", f"vehicle tech2416-way1 {tech} 21",
             f"speed_mm_s 0 payload_kg {mass}"]
    for (t, key), a, b in zip(keys, edges, edges[1:]):
        lines.append(f"{b-a} {key or 'Release'}")
    with tempfile.TemporaryDirectory() as work:
        path = Path(work)/"gate.drive"
        path.write_text("\n".join(lines)+"\n", encoding="ascii")
        rows = ref.read_rows(ref.run_command([program, "--drive", path, "--data", root, "--trace"]), 720)
    require(rows[-1]["speed_m_s"] == 0, "approach did not stop")
    actual = rows[-1]["position_m"]
    expected = math.dist(gate["initial"][:2], gate["stopped"][:2])
    return dict(ticks=edges, original_m=expected, port_m=actual, error_m=actual-expected)


def controls(program, root, original, freight):
    tech = ref.tech_key((root/"vehicle.tech").read_bytes())
    cache = {}

    def simulate(edges, kick, flat):
        plan = ref.drive(tech, edges) if flat else keyboard(tech, edges, kick)
        if plan not in cache:
            with tempfile.TemporaryDirectory() as work:
                path = Path(work)/"keys.drive"
                path.write_bytes(plan)
                cmd = [program, "--drive", path, "--data", root, "--trace"]
                raw = ref.run_command(cmd)
                require(raw == ref.run_command(cmd+["--frames", "irregular"]), "frame dependence")
                rows = ref.read_rows(raw, edges[-1])
                require(rows[-1]["speed_m_s"] == 0, "did not stop")
                cache[plan] = dict(peak=round(max(r["speed_m_s"] for r in rows)*3.6, 4),
                                   metres=round(rows[-1]["position_m"], 5))
        return cache[plan]

    def pair(edges, kick):
        return dict(flat=simulate(edges, kick, True), keys=simulate(edges, kick, False))

    result = {}
    for kick, mode in enumerate(("up", "kickdown")):
        points = []
        for name, run in ref.passes(original, "sim."+mode):
            points.append(dict(run=name, hud=ref.metrics(run)["peak"], **pair(ref.intervals(run), kick)))
        require(points, "no original controls")
        result[mode] = points
    result["distance"] = [dict(role=a["role"], kmh=a["peak"], metres=a["metres"], kick=a["kick"],
                               **pair(a["edges"], a["kick"])) for a in freight["pedals"]]
    result["loaded"] = [approach(program, root, tech, record["gate"], round(freight["saves"]["load"]["quantity"]*6))
                        for record in (freight, freight["replay"]) if record]
    return result


def compare(program, replay, root, evidence, ed):
    path = evidence/f"freight-{ed}.json"
    record = ref.load(path)
    require(record["source"] == "king.exe/wine-sim-0302-0900" and record["edition"] == ed, "edition")
    ref.identify({k: digest(root/k) for k in ref.DATA}, record["inputs"])
    original = ref.load(ref.EVIDENCE/f"ref0-{ed}.json")
    ref.check_original(original, ed)
    result = money(program, root, record)
    result["keys"] = controls(replay, root, original, record)
    result["reference"] = digest(path)
    ref.identify({k: digest(root/k) for k in ref.DATA}, record["inputs"])
    return result


def merge(files):
    baselines = {}
    common = None
    for path in files:
        report = ref.load(path)
        name = report["platform"]
        require(name not in baselines, "duplicate platform")
        for ed, result in report["results"].items():
            require(result["reference"] == digest(ref.EVIDENCE/f"freight-{ed}.json"), "stale evidence")
        require(set(report["results"]) == set(EDITIONS), "edition coverage")
        if common is None:
            common = report["results"]
        require(common == report["results"], f"platform divergence in {name}")
        baselines[name] = {k: report[k] for k in ("program", "replay")}
    require(set(baselines) == {"win32", "win64", "linux64"}, "platform coverage")
    return dict(source="waybill-v1/keys-v1", binaries=baselines, results=common)


def main():
    if sys.argv[1:2] == ["--merge"]:
        parser = argparse.ArgumentParser(description="Check all three targets and publish shared values.")
        parser.add_argument("--merge", nargs=3, type=Path)
        parser.add_argument("--out", type=Path, required=True)
        args = parser.parse_args()
        args.out.write_bytes((json.dumps(merge(args.merge), indent=1)+"\n").encode())
        return 0
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path, help="reht2_delivery, next to reht2_replay")
    parser.add_argument("stage")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, default=ref.EVIDENCE)
    parser.add_argument("--strict", action="store_true", help="exit 2 on residual payment or peak difference")
    args = parser.parse_args()
    require(args.stage.isalnum(), "stage id")
    program = args.program.resolve()
    replay = program.with_name("reht2_replay"+program.suffix)
    platform = ref.platform_of(program)
    require(platform == ref.platform_of(replay), "mixed builds")
    result = dict(platform=platform, program=digest(program), replay=digest(replay), results={})
    different = False
    for ed in EDITIONS:
        root = ref.ROOT/".local/ref0"/ed/args.stage/"game"
        r = compare(program, replay, root, args.evidence, ed)
        result["results"][ed] = r
        print(platform, ed, "way, invoice, drop (cents)", *(r[k]["paid_cents"] for k in ("way", "invoice", "drop")))
        different |= bool(r["way"]["delta_cents"])
        for condition in ("up", "kickdown"):
            samples = r["keys"][condition]
            errors = [sum(abs(p[k]["peak"]-p["hud"]) for p in samples)/len(samples) for k in ("flat", "keys")]
            print(condition, len(samples), "peak MAE km/h flat, keys", *(round(x, 4) for x in errors))
            require(errors[1] < errors[0], "no improvement over flat input")
            different |= errors[1] > 0
    args.out.write_bytes((json.dumps(result, indent=1)+"\n").encode())
    return 2 if args.strict and different else 0


if __name__ == "__main__":
    sys.exit(main())
