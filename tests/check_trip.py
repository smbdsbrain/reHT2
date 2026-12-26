"""P5 integration checks. Keep per-tick files under .local, outside the installations."""
import argparse
import csv
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

ROUTES = {"drive": 1760, "wall": 600, "drop": 480, "shuttle": 8000}
DISCRETE = {"tick", "throttle", "brake", "selector", "steer", "horn", "gear", "contacts",
            "region", "events", "blocked", "braking", "hfl", "hfr", "hrl", "hrr"}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def collision(root, room):
    """Independently walk only the two hit trees. Do not read visible vertices."""
    data = (root / "ENV" / (room[:2] + ".b3d")).read_bytes()
    faces, rails = [], []
    pos = 0

    def get(fmt):
        nonlocal pos
        result = struct.unpack_from("<" + fmt, data, pos)
        pos += struct.calcsize("<" + fmt)
        return result

    def marker():
        n, = get("I")
        while n == 444:
            n, = get("I")
        return n

    def node():
        check(marker() == 333, "hit marker")
        kind, = get("32xI")
        if kind in (5, 9):
            count, = get("48xI" if kind == 5 else "32xI")
            for _ in range(count):
                node()
        elif kind == 23:
            a, b, params, count = get("4I")
            check((a, b, params) == (1, 1, 0), "pavement")
            for _ in range(count):
                poly = [get("3f") for _ in range(get("I")[0])]
                faces.extend((poly[0], u, v) for u, v in zip(poly[1:], poly[2:]))
        elif kind == 20:
            count, = get("16xI12x")
            line = [get("3f") for _ in range(count)]
            rails.extend(zip(line, line[1:]))
        else:
            raise ValueError(f"Unknown hit type {kind}")
        check(marker() == 555, "hit end")

    for part in ("road", "obj"):
        pos = data.index(struct.pack("<I32sI", 333, f"hit_{part}_{room}".encode(), 5))
        node()
    edges = 16 if room == "be09" else 32
    check((len(rails), len(faces)) == (edges, 2 * edges), room)
    return faces, rails


def ground(faces, x, y):
    def area(p, q):
        return (p[0] - x) * (q[1] - y) - (p[1] - y) * (q[0] - x)
    for a, b, c in faces:
        if not min(a[0], b[0], c[0]) <= x <= max(a[0], b[0], c[0]):
            continue
        weights = area(b, c), area(c, a), area(a, b)
        if min(weights) >= -1e-7 or max(weights) <= 1e-7:
            return sum(p[2] * w for p, w in zip((a, b, c), weights)) / sum(weights)
    raise ValueError(f"wheel outside pavement {x}, {y}")


def rows(blob):
    return [{k: float(v) for k, v in row.items()} for row in csv.DictReader(blob.decode().splitlines())]


def verify(route, trace, geometry):
    data = rows(trace)
    check(len(data) == ROUTES[route], "route duration")
    for tick, state in enumerate(data, 1):
        check(state["tick"] == tick and all(map(math.isfinite, state.values())), "invalid tick")
        if route != "drop":
            check(state["contacts"] == 4, "lost wheel contact")
        check(state["region"] == int(state["x"] >= -200), "area selection")
        if route in ("drive", "shuttle") and (tick % 17 == 0 or int(state["events"]) & 8):
            c, s = math.cos(state["yaw"]), math.sin(state["yaw"])
            for wheel, u, v in (("fl", 1.55, .82), ("fr", 1.55, -.82), ("rl", -1.55, .82), ("rr", -1.55, -.82)):
                x, y = state["x"] + c*u - s*v, state["y"] + s*u + c*v
                z = ground(geometry[x >= -200][0], x, y)
                check(abs(z - state[wheel]) < 1e-5, f"wheel height {wheel} tick {tick}")

    events = [(int(r["tick"]), int(r["events"])) for r in data if r["events"]]
    end = data[-1]
    check(end["speed"] == 0 and end["contacts"] == 4, "final stop")
    if route == "drive":
        check(events == [(1, 3), (158, 1), (301, 128), (325, 1), (787, 8), (1488, 1), (1533, 1), (1615, 4)],
              "drive events")
        check(-.43 < end["yaw"] < -.40 and 2.89 < end["z"] < 2.93, "pose")
        start = data[1369]
        distance = end["distance"] - start["distance"]
        # Flat estimate with bounds for the measured grade and drag on this approach.
        check(start["speed"]**2/(2*8.3) < distance < start["speed"]**2/(2*8.0), "braking distance")
    elif route == "shuttle":
        changes = [r for r in data if int(r["events"]) & 8]
        check([r["region"] for r in changes] == [1, 0] * 10, "ten consecutive return journeys")
        check(all((r["speed"] > 0) == bool(r["region"]) for r in changes), "direction")
        check(all(3.69 < r["z"] < 3.72 and not int(r["events"]) & 16 for r in data), "shuttle contact")
    elif route == "wall":
        check([t for t, e in events if e & 16] == [206], "wall impact")
        edge = min(a[1] for a, _ in geometry[0][1])
        gap = end["y"] + 1.55*math.sin(end["yaw"]) - edge
        check(1.05 <= gap < 1.14, "wall clearance")
    else:
        check([t for t, e in events if e & 64] == [52], "landing")
        check(abs(data[50]["z"] - (4.71-9.81*51*52/(2*120**2))) < 1e-6, "free fall")
    return {"final": end, "events": events, "sha256": sha256(trace).hexdigest()}


def pixels(path, width):
    raw = path.read_bytes()
    start, w, h, bits = struct.unpack_from("<I4xii2xH", raw, 10)
    check(raw[:2] == b"BM" and w == width and abs(h) == w*9//16 and bits == 24, "trip framebuffer")

    def color(x, y):
        row = abs(h)-1-y if h > 0 else y
        return struct.unpack_from("3B", raw, start+3*(row*w+x))[::-1]

    # Sample whole interior areas of the HUD, paint and asphalt rather than relying on edge coverage.
    def count(left, top, right, bottom, test):
        return sum(test(*color(x, y)) for y in range(hscale(top), hscale(bottom), 2)
                   for x in range(hscale(left), hscale(right), 2))

    def hscale(v):
        return v*w//1280

    ratio = (width/1280)**2
    check(count(30, 615, 270, 690, lambda r, g, b: b < 90 and r < 50) > 1600*ratio, "dashboard")
    check(count(620, 340, 940, 510, lambda r, g, b: r < 50 and 65 < g < 125 and b > g) > 1200*ratio,
          "truck body")
    check(count(330, 480, 560, 660, lambda r, g, b: 55 < r < 155 and abs(r-b) < 30) > 2000*ratio,
          "road")
    return sha256(raw[start:]).hexdigest()


def snapshot(root):
    return {f.relative_to(root): (s.st_size, s.st_mtime_ns) for f in root.rglob("*")
            if f.is_file() for s in [f.stat()]}


def record(args):
    roots = {k: Path(os.environ["HT2_" + k.upper()]).resolve() for k in ("gog", "steam")}
    if args.output:
        for directory in roots.values():
            check(not args.output.resolve().is_relative_to(directory), "reports inside game installation")
        args.output.mkdir(parents=True, exist_ok=True)
    reference = {}
    for edition, root in roots.items():
        before = snapshot(root)
        geometry = [collision(root, r) for r in ("be09", "bf00")]
        reports = {}

        def run(route, *flags, driver="dummy"):
            cmd = [*args.runner, str(args.program.resolve()), "--data", str(root), "--route", route, *flags]
            proc = subprocess.run(cmd, check=True, stdout=subprocess.PIPE, timeout=100,
                                  env=dict(os.environ, SDL_AUDIODRIVER=driver))
            raw = proc.stdout.replace(b"\r\n", b"\n")
            return raw if "--trace" in flags else json.loads(raw)

        for name in ROUTES:
            trace = run(name, "--headless", "--trace", "--mute")
            check(reference.setdefault(name, trace) == trace, "edition mismatch")
            reports[name] = verify(name, trace, geometry)
            if args.output:
                (args.output / f"{edition}-{name}.csv").write_bytes(trace)
        check(run("shuttle", "--headless", "--delay-ms", "37", "--trace", "--lite") == reference["shuttle"],
              "delayed read")
        check(run("drive", "--headless", "--mix", "--trace") == reference["drive"], "offline mixer")
        check(run("drive", "--headless", "--mix")["mixed_blocks"] > 0, "empty mixer")
        report = run("shuttle", "--headless")
        check(report["crossings"] == 20 and report["loads"] == 2 and
              0 < report["collision_bytes"] == report["warm_bytes"] < 1024**2, "resident budget")
        reports["budget"] = report
        if args.graphics:
            with TemporaryDirectory() as tmp:
                for lite in (False, True):
                    mode = "lite" if lite else "normal"
                    bmp = Path(tmp) / (mode + ".bmp")
                    options = ["--lite"] if lite else []
                    frame = run("drive", "--capture", str(bmp), "--mute", *options)
                    check(frame["graphics"].startswith("OpenGL ES") and frame["frames"] > 0, "ES device")
                    check(0 < frame["cpu_bytes"] <= 64*1024**2 and 0 < frame["gpu_bytes"] <= 32*1024**2,
                          "graphics budget")
                    check(frame["collision_bytes"] == report["collision_bytes"], "lite collision set")
                    frame["pixels"] = pixels(bmp, 640 if lite else 1280)
                    check(reference.setdefault(mode, frame["pixels"]) == frame["pixels"], "edition pixels")
                    reports[mode] = frame
                check(reports["lite"]["gpu_bytes"] < reports["normal"]["gpu_bytes"], "reduced graphics")
                for driver, status in (("dummy", "dummy"), ("no-such-driver", "unavailable")):
                    flags = ["--check-graphics", "--lite", "--mix"]
                    audio = run("wall", *flags, driver=driver)
                    check(audio["audio"] == status, "device fallback")
                    if driver == "dummy":
                        check(audio["mixed_blocks"] > 500 and not audio["queue_drops"], "output queue")
                    check(run("wall", *flags, "--trace", driver=driver) == reference["wall"], "audio isolation")
                    reports[status] = audio
                check(run("wall", "--check-graphics", "--lite", "--mute", "--trace") == reference["wall"],
                      "obstacle survives reduced profile")
        check(snapshot(root) == before, "installation changed")
        if args.output:
            (args.output / (edition + ".json")).write_text(json.dumps(reports, indent=2)+"\n", encoding="utf-8")
        print(edition, sum(ROUTES.values()), "ticks, crossings", report["crossings"],
              "collision bytes", report["collision_bytes"], "graphics", args.graphics)


def compare(paths):
    check(len(paths) >= 2, "need at least two report directories")
    worst = {}
    for route in ROUTES:
        baseline = rows((paths[0] / f"gog-{route}.csv").read_bytes())
        check(len(baseline) == ROUTES[route], "baseline duration")
        for path in paths:
            for edition in ("gog", "steam"):
                other = rows((path / f"{edition}-{route}.csv").read_bytes())
                check(len(other) == len(baseline), f"{path} ticks")
                for a, b in zip(baseline, other):
                    for key in a:
                        tol = 0 if key in DISCRETE else 1e-6 if key in ("pitch", "roll", "yaw") else 1e-5
                        diff = abs(a[key]-b[key])
                        if not diff <= tol:
                            raise ValueError(f"{path} {edition} {route} tick {a['tick']} {key} {diff} > {tol}")
                        worst[key] = max(worst.get(key, 0), diff)
    print("Maximum absolute differences", json.dumps(worst, sort_keys=True))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    command = sub.add_parser("record")
    command.add_argument("program", type=Path)
    command.add_argument("--graphics", action="store_true")
    command.add_argument("--output", type=Path)
    command.add_argument("--runner", nargs=argparse.REMAINDER, default=[])
    sub.add_parser("compare").add_argument("paths", type=Path, nargs="+")
    options = parser.parse_args()
    if options.action == "record":
        record(options)
    else:
        compare(options.paths)
