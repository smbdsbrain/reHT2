"""Local verification of courier-v1. No source game resources in public CI."""
import argparse
from collections import defaultdict
import hashlib
import heapq
import json
import math
import os
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

EDITIONS = {"gog": ("903de213dea56ac8", "31bd4ef6b3fad4e7"),
            "steam": ("2ec2a93ea1c12f2b", "f73026510539210e")}
TIMINGS = {"setup_us", "run_us", "peak_rss_bytes"}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def chunks(data):
    i = 0
    while i < len(data):
        tag, size = struct.unpack_from("<4sI", data, i)
        check(size <= len(data)-i-8, "WAY bounds")
        yield tag, data[i+8:i+8+size]
        i += 8 + (size+3)//4*4
    check(i == len(data), "WAY padding")


def network(root):
    docks, graph, tips = {}, defaultdict(list), {}
    paths = sorted((root / "ENV").glob("*.way"))
    check(len(paths) == 39, "WAY inventory")
    for path in paths:
        body = dict(chunks(path.read_bytes()))[b"WTWR"]
        for _, container in chunks(dict(chunks(body))[b"GDAT"]):
            room = None
            for tag, payload in chunks(container):
                if tag == b"RNAM":
                    room = payload.rstrip(b"\0").decode()
                    continue
                fields = dict(chunks(payload))
                if tag == b"RNOD":
                    name = fields[b"NNAM"].rstrip(b"\0")
                    if name.startswith(b"node_store_"):
                        docks[name[-4:].decode()] = struct.unpack("<ddd", fields[b"POSN"])
                if tag == b"RSEG":
                    pts = list(struct.iter_unpack("<ddd", fields[b"VDAT"][4:]))
                    length = sum(int(math.dist(p, q)*1000+.5) for p, q in zip(pts, pts[1:]))
                    a, b = pts[0], pts[-1]
                    graph[a].append((length, b, room))
                    graph[b].append((length, a, room))
                    if room == "room_bg05":
                        tips[a] = tips[b] = fields[b"ATTR"][:4]
    check(len(docks) == 58 and len(graph) == 2002, "depots and endpoints")
    # Identify the measured breaks independently of the C++ endpoint literals.
    pairs = [(p, q) for p in tips for q in tips if p < q and len(graph[p]) == len(graph[q]) == 1
             and tips[p] == tips[q] and math.isclose(math.dist(p, q), .05, abs_tol=1e-8)]
    check(len(pairs) == 2, "BG05 joints")
    for a, b in pairs:
        graph[a].append((50, b, "room_bg05"))
        graph[b].append((50, a, "room_bg05"))
    return docks, graph


def shortest(docks, graph, blocked=None, start="0800", target="1101"):
    frontier, seen = [(0, docks[start])], set()
    while frontier:
        cost, here = heapq.heappop(frontier)
        if here in seen:
            continue
        if here == docks[target]:
            return cost
        seen.add(here)
        for mm, other, room in graph[here]:
            if room != blocked and other not in seen:
                heapq.heappush(frontier, (cost+mm, other))
    return None


def reference_run(root, mm, seed=42, kg=500):
    """Independent SI calculation for the observed slot 0, not game telemetry."""
    raw = (root/"vehicle.tech").read_bytes()
    def f(offset):
        return struct.unpack_from("<f", raw, 57+offset)[0]
    mass, perimeter = f(96)+kg, math.tau*f(100)
    torque, brake, drag, peak = f(192), f(200), f(176), f(268)
    last = struct.unpack_from("<I", raw, 57+144)[0]
    ratios = [f(204)*f(208+4*i) for i in range(last+1)]
    up = [1.5*peak*perimeter/g if g else 0 for g in ratios]
    cars = []
    for i in range(3):
        seed = (1664525*seed+1013904223) % 2**32
        cars.append([(mm//100)*(8+10*i), (mm//100)*(30+25*i), 9000+3000*i+(seed//65536)%2001])
    v, x, gear, following = 0., 0., 2, 0
    decel = min(8, brake/mass)+.15
    for i in range(120*7200):
        while gear < last and v >= up[gear]:
            gear += 1
        while gear > 2 and v <= up[gear-1]/1.5:
            gear -= 1
        target = 18
        for start, leave, rate in cars:
            here = start + i*rate//120
            if here < leave and here-1000*x < 45000:
                target = rate/1000
                following += 1
                break
        remaining = mm/1000-x
        if v > target+.08 or remaining <= .45+v*v/(2*decel):
            traction = -decel
        elif v < target:
            factor = min(1, max(0, 2-v*ratios[gear]/(perimeter*peak)))
            traction = min(8, torque*ratios[gear]*factor/(mass*f(100)))-.15
        else:
            traction = -.15
        a = traction-drag*v*v/mass
        dt = min(1/120, -v/a) if a < 0 else 1/120
        x = math.floor((x+v*dt+a*dt*dt/2)*1e6+.5)/1e6
        v = math.floor(max(0, v+a*dt)*1e6+.5)/1e6
        if v == 0 and 0 <= mm-1000*x <= 1000:
            arrival = 121+i+1
            return (arrival, arrival+120, arrival+121, int(x*1000+.5), following, cars)
    raise AssertionError("independent courier calculation timed out")


def stable(row):
    return {k: v for k, v in row.items() if k not in TIMINGS}


def receipt(row, expected, target):
    check(row["profile"] == "courier-v1" and row["delivered"] and row["status"] == "paid", "false success")
    check(row["length_mm"] == expected and row["legs"][-1][1] == expected, "path length")
    check(row["speed_m_s"] == 0 and math.dist(row["xyz"], target) <= 1, "arrival coordinates")
    check(0 <= expected-row["progress_mm"] <= 1000, "arrival along road")
    check(row["kg"] == row["received_kg"] and not row["on_board_kg"], "cargo conservation")
    cents = math.ceil(row["kg"]*expected/100000) + 2500
    check(row["paid_cents"] == row["quote_cents"] == cents == row["balance_cents"]-100000, "settlement")
    names = [e for _, e in row["events"] if e not in ("hold", "released")]
    check(names == ["offered", "accepted", "loaded", "arrived", "delivered", "paid"], "single receipt")
    ticks = [t for t, _ in row["events"]]
    check(ticks[:3] == [0, 1, 121] and ticks == sorted(ticks), "event order")
    check(ticks[-2] == ticks[-3]+120 == ticks[-1]-1 <= row["deadline_tick"], "unload/deadline")


def snapshot(root):
    return {f.relative_to(root): (s.st_size, s.st_mtime_ns) for f in root.rglob("*")
            if f.is_file() for s in [f.stat()]}


def test(args, work):
    roots = {k: Path(os.environ["HT2_"+k.upper()]).resolve() for k in EDITIONS}
    for path in roots.values():
        check(not work.resolve().is_relative_to(path), "output inside game")
    work.mkdir(parents=True, exist_ok=True)
    before = {k: snapshot(v) for k, v in roots.items()}
    for edition, root in roots.items():
        marker, key = EDITIONS[edition]
        check(hashlib.sha256((root/"merchandise.sch").read_bytes()).hexdigest()[:16] == marker, "edition")
        docks, graph = network(root)
        direct = shortest(docks, graph)
        detour = shortest(docks, graph, "room_be09")
        check((direct, detour) == (5723942, 12299583) and not shortest(docks, graph, "room_cc09"), "geometry")

        def run(*options, code=0, reason="", source=root):
            cmd = [*args.runner, str(args.program.resolve()), "--data", str(source), *map(str, options)]
            p = subprocess.run(cmd, capture_output=True, timeout=90)
            check(p.returncode == code, (edition, options, p.returncode, p.stderr[:200]))
            if reason:
                check(not p.stdout and reason.encode() in p.stderr, (options, reason, p.stderr))
                return None
            row = json.loads(p.stdout)
            check(row["edition"] == key and row["dataset"] == "e43c1a10ae7e5ac", "wrong profile")
            return row

        full = run()
        receipt(full, direct, docks["1101"])
        check(full["tick"] == 43327 and full["following_ticks"] == 9390, "control replay")
        check(sum(j for _, _, j in full["legs"]) == 1 and len(full["legs"]) == 67, "one joint")
        check({"room_be09", "room_bf00"} <= {r for r, _, _ in full["legs"]}, "bridge")
        plan = run("--plan")
        check(plan["status"] == "planned" and not plan["delivered"] and not plan["paid_cents"], "plan")
        bypass = run("--close", "room_be09")
        receipt(bypass, detour, docks["1101"])
        for delivered in (full, bypass):
            ticks = tuple(t for t, _ in delivered["events"][-3:])
            actual = (*ticks, delivered["progress_mm"], delivered["following_ticks"], delivered["traffic"])
            check(actual == reference_run(root, delivered["length_mm"]), "independent trip clock")
        check(not any(r == "room_be09" for r, _, _ in bypass["legs"]), "road closure")
        run("--close", "room_cc09", code=1, reason="unreachable")
        run("--kg", 1001, code=1, reason="payload_out_of_range")
        run("--to", "9999", code=1, reason="unknown_depot")
        run("--event", "custom@240", code=2, reason="unsupported_event")
        for options, tick, kind in [(("--deadline", 10), 1201, "expired"),
                                    (("--event", "cancel@19000"), 19000, "cancelled")]:
            failed = run(*options, code=3)
            check(not failed["delivered"] and not failed["paid_cents"] and failed["balance_cents"] == 100000
                  and failed["events"][-1] == [tick, kind], "failed order paid")
        slower = run("--event", "hold@19000")
        receipt(slower, direct, docks["1101"])
        check(slower["tick"] > full["tick"] and slower["events"][3:5] ==
              [[19000, "hold"], [22600, "released"]], "scripted stop")
        alt = run("--seed", 1)
        receipt(alt, direct, docks["1101"])
        check(alt["traffic"] != full["traffic"] and alt["tick"] != full["tick"], "traffic influence")
        save = work/(edition+".rht")
        halfway = run("--save", save, "--at", 21000)
        check(halfway["on_board_kg"] == 500 and not halfway["paid_cents"] and not halfway["delivered"]
              and 0 < halfway["progress_mm"] < direct, "mid-route checkpoint")
        check(stable(run("--resume", save)) == stable(full), "continuation")
        other = roots["steam" if edition == "gog" else "gog"]
        run("--resume", save, source=other, code=1, reason="save_dataset")
        if args.exchange:
            foreign = args.exchange/(edition+".rht")
            check(foreign.read_bytes() == save.read_bytes(), "ABI encoding")
            check(stable(run("--resume", foreign)) == stable(full), "ABI exchange")
        with TemporaryDirectory() as folder:
            report = Path(folder)/"route.html"
            check(stable(run("--report", report)) == stable(full), "report interference")
            html = report.read_text(encoding="utf-8")
            report_data = json.loads(html.split('id="trip">', 1)[1].split("</script>", 1)[0])
            check(report_data["samples"][-1][0] == full["tick"] and
                  report_data["points"][-1][2] == direct and len(report_data["roads"]) == 2259, "report data")
        if args.output:
            (work/(edition+".json")).write_text(json.dumps({"direct": full, "detour": bypass,
                "hold": slower, "other_seed": alt, "halfway": halfway}, indent=2)+"\n", encoding="utf-8")
        print(edition, full["tick"], full["paid_cents"], "cents", direct, detour, "mm", len(save.read_bytes()), "bytes")
    check(before == {k: snapshot(v) for k, v in roots.items()}, "installation modified")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--exchange", type=Path)
    parser.add_argument("--runner", nargs=argparse.REMAINDER, default=[])
    options = parser.parse_args()
    with TemporaryDirectory() as tmp:
        test(options, options.output or Path(tmp))
