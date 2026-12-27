"""Opt-in integration test for the two local P0 installations. No output files."""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

research = Path(__file__).resolve().parents[1] / "research"
sys.path.insert(0, str(research))
import input_profile  # P0 byte census, independent of the C++ implementation


def check(ok, label):
    if not ok:
        raise ValueError(f"Mismatch: {label}")


def snapshot(root):
    # Include metadata for unrelated files without reading their content.
    return {p.relative_to(root): (s.st_size, s.st_mtime_ns) for p in root.rglob("*")
            if p.is_file() for s in [p.stat()]}


def inputs(root):
    paths = [root / "vehicle.tech"] + sorted(p for p in (root / "ENV").iterdir()
                                            if p.suffix.lower() == ".way" and p.is_file())
    return {p.relative_to(root).as_posix().lower(): p.read_bytes() for p in paths}


def check_keys(report, files):
    def fingerprint(data):
        value = 14695981039346656037
        for byte in data:
            value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
        return value

    manifest = bytearray()
    for resource in [report["tech"], *report["maps"]]:
        path = resource["path"]
        prefix = b"reht2-decoder-1\0tech2416-way1\0" + path.encode() + b"\0"
        key = fingerprint(prefix + files[path])
        check(resource["cache_key"] == f"{key:016x}", path)
        manifest.extend(struct.pack("<Q", key))
    check(report["dataset_id"] == f"{fingerprint(manifest):016x}", "dataset ID")


def check_tech(report, raw, expected):
    info, _ = input_profile.tech(raw)
    info["gears_u32"] = {str(n): count for n, count in info["gears_u32"].items()}
    check(info == expected, "P0 TECH signature")
    check(report["timestamp_raw"] == struct.unpack_from("<I", raw, 17)[0], "TECH timestamp")
    check((report["active"], report["stride"], report["slots"], report["tail_bytes"]) ==
          (43, 2416, 80, 30868), "TECH layout")
    check(report["bounds"] == list(struct.unpack_from("<5I", raw, 33)), "TECH bounds")
    check(len(report["vehicles"]) == 43, "TECH table length")
    floats = {96: "mass_kg", 100: "wheel_radius_m", 104: "wheel_aux_raw",
              172: "roll_speed_factor_raw", 176: "air_drag_raw", 192: "max_torque_nm",
              196: "engine_brake_raw", 200: "brake_power_raw", 204: "final_drive", 268: "peak_rev_s"}
    for i, v in enumerate(report["vehicles"]):
        start = 57 + 2416 * i
        check(v["slot"] == i, "slot order")
        for offset, field in floats.items():
            pos = start + offset
            check(struct.pack("<f", v[field]) == raw[pos:pos + 4], (i, field))
        for offset, field in [(144, "num_gear"), (2376, "trailer_type_raw")]:
            check(struct.pack("<I", v[field]) == raw[start + offset:start + offset + 4], (i, field))
        for offset, field in [(2272, "name"), (2342, "key")]:
            text = raw[start + offset:start + offset + 30].split(b"\0")[0]
            check(v[field].encode("ascii") == text, (i, field))
        check(struct.pack("<15f", *v["ratios"]) == raw[start + 208:start + 268], (i, "ratios"))
        check(v["ratios"][0] < 0 and v["ratios"][1] == 0, (i, "reverse/neutral candidates"))
        forward = v["ratios"][2:v["num_gear"] + 1]
        check(all(x == 0 if v["trailer_type_raw"] else x > 0 for x in forward), (i, "forward slots"))
        if not v["trailer_type_raw"]:
            check(any(x > 0 for x in v["ratios"][v["num_gear"] + 1:]), (i, "unused ratio slots"))


def blocks(data, start, end):
    while start < end:
        tag, size = struct.unpack_from("<4sI", data, start)
        yield tag, start, start + 8, start + 8 + size
        start += 8 + ((size + 3) // 4) * 4
    check(start == end, "block boundary")


def check_maps(report, files, expected):
    maps = report["maps"]
    check(len(maps) == report["map_count"] == 39, "WAY count")
    check([m["path"] for m in maps] == sorted(p for p in files if p.endswith(".way")), "map set")
    adjacency = defaultdict(list)
    nodes, ends, labels, totals = [], [], Counter(), Counter()
    for m in maps:
        path = m["path"]
        data = files[path]
        inventory = input_profile.way(data)
        check(m["chunks"] == inventory, path)
        totals.update(inventory)
        check(m["region"] == Path(path).stem, path)
        # Reconstruct the undirected graph independently and traverse it by DFS.
        for tag, _, begin, end in blocks(data, 8, len(data)):
            if tag != b"GDAT":
                continue
            for _, _, a, b in blocks(data, begin, end):
                for kind, pos, c, d in blocks(data, a, b):
                    if kind == b"RNAM":
                        room = data[c:d - 1].decode("ascii")
                        continue
                    for field, _, e, f in blocks(data, c, d):
                        if field == b"POSN":
                            nodes.append(struct.unpack("<3d", data[e:f]))
                        if field == b"RTEN":
                            labels[data[e:f - 1].decode("ascii")] += 1
                        if field != b"VDAT":
                            continue
                        count, = struct.unpack_from("<I", data, e)
                        check(f - e == 4 + 24 * count, path)
                        first = struct.unpack_from("<3d", data, e + 4)
                        last = struct.unpack_from("<3d", data, f - 24)
                        adjacency[first].append(last)
                        adjacency[last].append(first)
                        for point, side in [(first, "first"), (last, "last")]:
                            ends.append((point, dict(path=path, room=room, offset=pos, end=side)))
    check(report["totals"] == totals == expected, "WAY totals")
    remaining = set(adjacency)
    components = 0
    while remaining:
        components += 1
        stack = [remaining.pop()]
        while stack:
            for neighbor in adjacency[stack.pop()]:
                if neighbor in remaining:
                    remaining.remove(neighbor)
                    stack.append(neighbor)
    named = set(nodes)
    unresolved = [ref for p, ref in ends if len(adjacency[p]) == 1 and p not in named]
    check(report["connectivity"] == dict(method="exact_xyz", vertices=len(adjacency),
          attached_nodes=sum(p in adjacency for p in nodes), components=components,
          route_labels=labels, unresolved=unresolved), "endpoint graph and references")
    if os.getenv("RIGNROLL"):
        path = Path(os.environ["RIGNROLL"]) / "game_kb/data/world.json"
        world = json.loads(path.read_text(encoding="utf-8"))
        check({r["map"].lower(): r["chunk_inventory"] for r in world} ==
              {m["region"]: m["chunks"] for m in maps}, "rignroll map inventory")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", nargs="+", type=Path)
    parser.add_argument("--runner", nargs=argparse.REMAINDER, default=[])
    args = parser.parse_args()
    reference = json.loads((research / "results/compare.json").read_text(encoding="utf-8"))
    normalized = None
    for program in args.program:
        for edition in ("gog", "steam"):
            root = Path(os.environ["HT2_" + edition.upper()])
            before, files = snapshot(root), inputs(root)
            run = subprocess.run([*args.runner, str(program.resolve()), str(root)], timeout=60,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            check(run.returncode == 0 and not run.stderr, run.stderr.decode(errors="replace"))
            check(files == inputs(root) and before == snapshot(root), "read-only installation")
            data = run.stdout.replace(b"\r\n", b"\n")
            check(normalized is None or normalized == data, "cross-build / cross-edition JSON")
            normalized = data
            report = json.loads(data)
            check(report["version"] == 1 and report["profile"] == "tech2416-way1", "profile")
            check(report["tech"]["path"] == "vehicle.tech", "relative TECH name")
            check_keys(report, files)
            check_tech(report["tech"], files["vehicle.tech"], reference[edition]["tech"])
            check_maps(report, files, reference[edition]["way_chunks"])
            print(program, edition, report["dataset_id"], "43/80 slots, 39 road files, graph OK",
                  "sha256", sha256(data).hexdigest())


if __name__ == "__main__":
    main()
