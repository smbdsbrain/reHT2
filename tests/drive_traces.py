"""Record P3 measurements or compare tick streams across builds. Python 3.9+, stdlib."""
import argparse
import csv
from hashlib import sha256
import io
import json
import math
import os
from pathlib import Path
import subprocess
import sys

EXAMPLE = Path(__file__).resolve().parents[1] / "examples/flat.drive"
FIELDS = "tick selector throttle brake gear events position_m speed_m_s rpm".split()
EXACT = FIELDS[:6]
NUMERIC = FIELDS[6:]
UNITS = {"position_m": "m", "speed_m_s": "m/s", "rpm": "rev/min", "pedals": "permille"}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def read_rows(raw, count=10000, initial_speed=0.):
    reader = csv.DictReader(io.StringIO(raw.decode("ascii")))
    require(reader.fieldnames == FIELDS, "unexpected CSV columns")
    rows = []
    gear, speed = 1, initial_speed
    for tick, row in enumerate(reader, 1):
        require(None not in row and None not in row.values(), f"tick {tick}: incomplete sample")
        for field in NUMERIC:
            row[field] = float(row[field])
            require(math.isfinite(row[field]), f"tick {tick}: nonfinite {field}")
        for field in ("tick", "throttle", "brake", "gear", "events"):
            row[field] = int(row[field])
        end = row["speed_m_s"]
        flags = (gear != row["gear"]) + 2 * (speed == 0 and end != 0) + 4 * (speed != 0 and end == 0)
        require(row["tick"] == tick and row["events"] == flags, f"tick {tick}: invalid tick or event")
        gear, speed = row["gear"], end
        rows.append(row)
    require(len(rows) == count, f"expected {count} ticks, got {len(rows)}")
    return rows


def tech_key(raw):
    value = 14695981039346656037
    for b in b"reht2-decoder-1\0tech2416-way1\0vehicle.tech\0" + raw:
        value = ((value ^ b) * 1099511628211) & ((1 << 64) - 1)
    return f"{value:016x}"


def record(args, label, root):
    dest = args.output / label
    dest.mkdir(parents=True, exist_ok=True)
    metadata = dict(measurement_source="reht2_replay", build_sha256=digest(args.program),
                    dataset=label, units=UNITS, rng_seed=None, initial_position_m=0,
                    initial_gear=1, runner=Path(args.runner[0]).name if args.runner else "native")
    plan = EXAMPLE.read_text(encoding="ascii")
    cmd = [*args.runner, str(args.program.resolve()), "--drive", str(dest / "input.drive")]
    if root is not None:
        tech = (root / "vehicle.tech").read_bytes()
        metadata["tech_sha256"] = sha256(tech).hexdigest()
        if (root / "king.exe").is_file():
            metadata["source_edition_exe_sha256"] = digest(root / "king.exe")
        plan = plan.replace("synthetic-v1", f"tech2416-way1 {tech_key(tech)} 0")
        cmd += ["--data", str(root)]
    data = plan.encode("ascii")
    (dest / "input.drive").write_bytes(data)
    metadata["input_sha256"] = sha256(data).hexdigest()

    def run(*options):
        result = subprocess.run([*cmd, *options], stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, timeout=90)
        require(result.returncode == 0 and not result.stderr,
                f"{label} exit {result.returncode} {result.stderr.decode(errors='replace')}")
        return result.stdout.replace(b"\r\n", b"\n")

    summary = json.loads(run())
    raw = run("--trace")
    rows = read_rows(raw)
    modes = ["none", "irregular"] if root is not None else ["none", "30", "60", "120", "irregular"]
    for mode in modes:
        other = run("--trace", "--frames", mode)
        if other != raw:
            actual = read_rows(other)
            for i, (a, b) in enumerate(zip(rows, actual), 1):
                require(a == b, f"{label} cadence {mode}: first divergent tick {i}")
            raise ValueError(f"{label} cadence {mode}: CSV encoding differs")
    for field in [*NUMERIC, "gear"]:
        require(rows[-1][field] == summary[field], f"{label}: summary {field}")
    require(summary["ticks"] == len(rows) and summary["dt_num"] == 1 and summary["dt_den"] == 120,
            f"{label}: time profile")
    for field, event in [("shifts", 1), ("starts", 2), ("stops", 4)]:
        require(summary[field] == sum(bool(r["events"] & event) for r in rows), f"{label}: {field}")
    metadata.update(summary=summary, trace_sha256=sha256(raw).hexdigest(),
                    events=[[r["tick"], r["gear"], r["events"]] for r in rows if r["events"]])
    (dest / "trace.csv").write_bytes(raw)
    (dest / "metadata.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    print(dest, metadata["trace_sha256"], "ticks", len(rows), "x60", rows[7199]["position_m"])


def load(path):
    meta = json.loads((path / "metadata.json").read_text(encoding="utf-8"))
    data = (path / "trace.csv").read_bytes()
    require(digest(path / "input.drive") == meta["input_sha256"], f"{path}: replay changed")
    require(sha256(data).hexdigest() == meta["trace_sha256"], f"{path}: trace changed")
    return meta, read_rows(data)


def compare(paths):
    reference, baseline = load(paths[0])
    for path in paths[1:]:
        meta, rows = load(path)
        for field in ("input_sha256", "tech_sha256", "units"):
            require(meta.get(field) == reference.get(field), f"{path}: incompatible {field}")
        maximum = dict.fromkeys(NUMERIC, 0.0)
        for tick, (a, b) in enumerate(zip(baseline, rows), 1):
            for field in EXACT:
                require(a[field] == b[field],
                        f"{path} tick {tick}: {field} expected {a[field]}, got {b[field]}")
            limits = (0.1, 1e-5 + 1e-5 * abs(a["speed_m_s"]), 0.01 + 1e-5 * abs(a["rpm"]))
            for field, limit in zip(NUMERIC, limits):
                delta = abs(a[field] - b[field])
                if delta > limit:
                    raise ValueError(f"{path} tick {tick}: {field} delta={delta}, limit={limit}")
                maximum[field] = max(maximum[field], delta)
        print(path, "10000 ticks, events equal, max abs delta", maximum)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    capture = modes.add_parser("record")
    capture.add_argument("program", type=Path)
    capture.add_argument("output", type=Path)
    capture.add_argument("--installations", action="store_true")
    capture.add_argument("--runner", nargs=argparse.REMAINDER, default=[])
    check = modes.add_parser("compare")
    check.add_argument("paths", type=Path, nargs="+")
    args = parser.parse_args()
    if args.mode == "compare":
        require(len(args.paths) >= 2, "specify a baseline and at least one candidate")
        compare(args.paths)
        return
    sources = {"synthetic": None}
    if args.installations:
        for label in ("gog", "steam"):
            root = Path(os.environ["HT2_" + label.upper()]).resolve()
            require(not args.output.resolve().is_relative_to(root), "output inside installation")
            sources[label] = root
    for label, root in sources.items():
        record(args, label, root)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, subprocess.TimeoutExpired) as exc:
        sys.exit(f"Drive check failed: {exc}")
