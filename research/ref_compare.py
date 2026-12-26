"""Replay control intervals against stock reht2_replay. No game process required."""
import argparse
import csv
from hashlib import sha256
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from ref_inputs import digest, require

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/"tests"))
from drive_traces import read_rows, tech_key

EVIDENCE = ROOT/"coverage/evidence"
DATA = ("king.exe", "vehicle.tech", "merchandise.sch", "mess.txt")
KEYS = [["keydown", "Up"], ["keyup", "Up"], ["keydown", "Down"], ["keyup", "Down"]]
KICK = [["keydown", "Control_L"], *KEYS[:2], ["keyup", "Control_L"], *KEYS[2:]]
RATE = 120
LIMIT = 1  # one displayed km/h outside the empirical range is a diagnostic margin
MODES = ("sim", "arcade")


def tick(us):
    return (us * RATE + 500000) // 1000000


def load(path):
    return json.loads(path.read_text(encoding="utf8"))


def read_matrix(runs):
    """One current snapshot per audit. Keep duplicate rows for cardinality checks."""
    rows = {run: [] for run in runs}
    with (EVIDENCE.parent / "results.tsv").open(encoding="utf8", newline="") as file:
        for row in csv.DictReader(file, delimiter="\t"):
            if row["run"] in rows:
                rows[row["run"]].append(row)
    return rows


def matrix_rows(run, matrix):
    # A standalone audit passes True. Batch audits share the same parsed rows.
    return (read_matrix([run]) if matrix is True else matrix)[run]


def identify(hashes, expected):
    for name in DATA:
        require(hashes.get(name) and hashes[name] == expected[name], "profile mismatch: "+name)


def intervals(attempt):
    commands = attempt["commands"]
    require([c[:2] for c in commands] in (KEYS, KICK), "control order")
    require(all(a[4] <= b[2] for a, b in zip(commands, commands[1:])) and
            all(0 < c[2] <= c[4] < attempt["end"][0] for c in commands), "control clock")
    edges = [tick((c[2]+c[4])//2) for c in commands if c[1] != "Control_L"]
    edges.append(tick(attempt["end"][2]))
    require(all(b > a for a, b in zip([0]+edges, edges)), "ambiguous tick")
    return edges


def metrics(attempt):
    changes = attempt["changes"]
    require(len(changes) >= 3 and any(c[5] != "N" for c in changes), "missing shifts")
    require(changes[0][0:2] == [0, 0] and changes[0][3] == changes[-1][3] == 0 and
            changes[0][5] == changes[-1][5] == "N", "start or final HUD")
    end = attempt["end"][2]
    require(7000000 <= end <= 9000000 and 100 <= attempt["samples"] <= 200 and
            0 < attempt["max_gap_us"] < 200000, "incomplete capture")
    prior = -1
    for a, b, c, speed, rpm, gear in changes:
        require(0 <= a <= b <= c <= end and prior < b and
                0 <= speed < 1000 and 0 <= rpm < 100 and gear in ("N", "1", "2", "3"),
                "invalid instrument transition")
        prior = c
    require(max(c[3] for c in changes) > 0, "no movement")
    edges = intervals(attempt)
    down = next(c for c in attempt["commands"] if c[1] == "Up")

    def latency(field, value):
        event = next(c for c in changes if c[field] != value)
        return [event[0]-down[4], event[2]-down[2]]

    return dict(edges=edges, peak=max(c[3] for c in changes),
                gear_us=latency(5, "N"), speed_us=latency(3, 0))


def group(run):
    return run["mode"]+"."+run["control"]


def passes(original, condition):
    for name, run in original["runs"].items():
        if condition == group(run):
            for index, attempt in enumerate(run["passes"]):
                yield f"{name}/{index}", attempt


def check_original(original, ed):
    require(original["edition"] == ed and original["source"] == "king.exe/xvfb-800-v1",
            "expected original")
    require(original["runs"], "empty set of runs")
    reference = next(iter(original["runs"].values()))["binaries"]
    aa = {}
    for condition in sorted(set(map(group, original["runs"].values()))):
        runs = [r for r in original["runs"].values() if group(r) == condition]
        require(len(runs) >= 2 and len(runs[0]["passes"]) >= 2 and all(r["passes"] for r in runs),
                "need two new careers and a reload per mode")
        for r in runs:
            identify(r["binaries"], reference)
            require(r["binaries"] == runs[0]["binaries"] and not r["modified"] and
                    (r["exit"] == 0 or "focus" in r) and len(r["quick"]) == 64, "invalid run")
            require(r["control"] in ("up", "kickdown") and all(
                [c[:2] for c in a["commands"]] == (KEYS if r["control"] == "up" else KICK)
                for a in r["passes"]), "wrong control")
        calibration = [metrics(a)["peak"] for a in runs[0]["passes"]]
        repeat = [metrics(a)["peak"] for r in runs[1:] for a in r["passes"]]
        peaks = calibration + repeat
        aa[condition] = dict(band=[min(peaks), max(peaks)], first=calibration, repeat=repeat,
                             stable=all(min(calibration)-LIMIT <= p <= max(calibration)+LIMIT
                                        for p in repeat))
    require(all(r["mode"] in MODES for r in original["runs"].values()), "mode")
    return aa


def drive(key, edges):
    lines = ["REHT2-DRIVE 1", "profile flat-v1 1 120", f"vehicle tech2416-way1 {key} 21",
             "speed_mm_s 0"]
    for a, b, controls in zip([0]+edges, edges, ["0 0", "1000 0", "0 0", "0 1000", "0 0"]):
        lines.append(f"{b-a} D {controls}")
    return ("\n".join(lines)+"\n").encode("ascii")


def first_difference(left, right):
    require(len(left) == len(right), "trace lengths")
    return next((i for i, (a, b) in enumerate(zip(left, right), 1) if a != b), None)


def run_command(cmd):
    proc = subprocess.run(cmd, capture_output=True, timeout=60)
    require(not proc.returncode and not proc.stderr,
            f"exit {proc.returncode} " + proc.stderr.decode(errors="replace"))
    return proc.stdout.replace(b"\r\n", b"\n")


def replay(program, root, key, edges):
    with tempfile.TemporaryDirectory() as work:
        path = Path(work)/"input.drive"
        cmd = [program, "--drive", path, "--data", root, "--trace"]
        plan = drive(key, edges)
        path.write_bytes(plan)
        stream = run_command(cmd)
        rows = read_rows(stream, edges[-1])
        require(stream == run_command(cmd+["--frames", "irregular"]), "frame dependence")
        # Move only the first rising edge one tick later. Compare actual traces.
        changed = [edges[0]+1, *edges[1:]]
        path.write_bytes(drive(key, changed))
        other = read_rows(run_command(cmd), edges[-1])
        first = first_difference(rows, other)
        require(first == edges[0]+1, "negative control: missed tick")
        require(rows[0]["speed_m_s"] == 0 and rows[-1]["speed_m_s"] == 0, "terminal speed")
        return rows, dict(plan=sha256(plan).hexdigest(), trace=sha256(stream).hexdigest(),
                          edges=edges, irregular_equal=True, shifted_first=first)


def compare(attempt, rows, band):
    original = metrics(attempt)
    speed = [0.0]+[r["speed_m_s"]*3.6 for r in rows]
    peak = max(speed)
    delta = peak-original["peak"]
    lower, upper = band
    over = next((i for i, s in enumerate(speed) if s > upper+LIMIT), None)
    if peak < lower-LIMIT:
        over = len(rows)
    # Also sample at actual HUD refresh observations. This estimates the
    # effect of coarse sampling without interpolating the original readings.
    sample_ticks = [min(len(rows), tick((b+c)//2)) for _, b, c, *_ in attempt["changes"]]
    port_sampled = max(speed[t] for t in sample_ticks)
    return dict(hud_peak=original["peak"], port_peak=round(peak, 4), delta=round(delta, 4),
                port_at_hud_changes=round(port_sampled, 4),
                peak_tick=speed.index(peak), first_outside=over,
                port_moving=next(r["tick"] for r in rows if r["events"] & 2),
                port_stopped=next(r["tick"] for r in rows if r["events"] & 4),
                hud_first_gear_us=original["gear_us"], hud_first_speed_us=original["speed_us"])


def measure(program, root, original, ed):
    aa = check_original(original, ed)
    profile = next(iter(original["runs"].values()))["binaries"]
    hashes = {k: digest(root/k) for k in DATA}
    identify(hashes, profile)
    key = tech_key((root/"vehicle.tech").read_bytes())
    # Preserve the P6 courier control. compare_freight.py covers the real contract.
    delivery = program.with_name("reht2_delivery"+program.suffix)
    control = json.loads(run_command([delivery, "--data", root]))
    summary = {k: control[k] for k in ("profile", "status", "from", "to", "kg", "deadline_tick",
                                       "quote_cents", "paid_cents", "balance_cents")}
    report = dict(edition=ed, inputs=hashes, courier=summary, aa=aa, runs={})
    for condition, calibration in aa.items():
        for name, attempt in passes(original, condition):
            rows, info = replay(program, root, key, intervals(attempt))
            report["runs"][name] = dict(info, condition=condition,
                                        **compare(attempt, rows, calibration["band"]))
    identify({k: digest(root/k) for k in DATA}, profile)
    return report


def platform_of(program):
    data = program.read_bytes()[:4096]
    if data[:2] == b"MZ":
        pos = struct.unpack_from("<I", data, 60)[0]
        require(data[pos:pos+4] == b"PE\0\0", "not PE")
        return {0x14c: "win32", 0x8664: "win64"}[struct.unpack_from("<H", data, pos+4)[0]]
    require(data[:5] == b"\x7fELF\x02" and data[18:20] == b"\x3e\0", "not Linux x64")
    return "linux64"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("stage", help="ref_inputs.py run id")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, default=EVIDENCE)
    parser.add_argument("--strict", action="store_true", help="exit 2 on peak discrepancy")
    args = parser.parse_args()
    require(args.stage.isalnum(), "stage id")
    program = args.program.resolve()
    data = dict(source="reht2_replay/flat-v1", platform=platform_of(program),
                program=digest(program), delivery=digest(program.with_name("reht2_delivery"+program.suffix)),
                margin_kmh=LIMIT, results={})
    differences = 0
    for ed in ("gog", "steam"):
        path = args.evidence/f"ref0-{ed}.json"
        result = measure(program, ROOT/".local/ref0"/ed/args.stage/"game", load(path), ed)
        result["reference"] = digest(path)
        data["results"][ed] = result
        runs = list(result["runs"].values())
        differences += sum(r["first_outside"] is not None for r in runs)
        print(data["platform"], ed, "A/A", {k: v["band"] for k, v in result["aa"].items()}, "port km/h",
              min(r["port_peak"] for r in runs), max(r["port_peak"] for r in runs))
    args.out.write_bytes((json.dumps(data, indent=1)+"\n").encode("utf8"))
    print("Outside empirical band:", differences)
    return 2 if args.strict and differences else 0


if __name__ == "__main__":
    sys.exit(main())
