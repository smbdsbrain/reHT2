"""Opt-in P4 checks on the two known installations, never needed in public CI."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory


def check(ok, label):
    if not ok:
        raise ValueError(f"Mismatch: {label}")


def snapshot(root):
    return {f.relative_to(root): (s.st_size, s.st_mtime_ns) for f in root.rglob("*")
            if f.is_file() for s in [f.stat()]}


def inspect(root):
    files = {f.name.lower(): f for f in (root / "ENV").iterdir() if f.is_file()}
    headers = {}
    for name in sorted(files):
        if not name.endswith(".b3d"):
            continue
        data = files[name].read_bytes()
        tag, words, offset, materials, nodes, length, count = struct.unpack_from("<4s6I", data)
        check(tag == b"b3d\0" and words * 4 == len(data), name)
        check(offset == 6 and materials == 1 + 8 * count, name)
        check(nodes == offset + materials and nodes + length == words, name)
        check(struct.unpack_from("<I", data, 4 * nodes)[0] == 111 and
              struct.unpack_from("<I", data, -4)[0] == 222, name)
        headers["env/" + name] = [words, materials, length, count]
    check(len(headers) == 39, "B3D inventory")
    for name, digest in (
        ("bf.b3d", "207615c289fb69acbe17a779dc8007b58bf796a0403f60055304acb75e7f6544"),
        ("bf.res", "5dbdd4e531d75bbbaca0bbea9f1cfb22dab2f3fd622af2fabda40e640f76f377"),
    ):
        check(sha256(files[name].read_bytes()).hexdigest() == digest, name)
    return headers


def scene(report, headers):
    check(report["version"] == 1 and report["section"] == "bf", "profile")
    check(report["headers"] == headers and report["read_bytes"] == 50364396, "word counts and bytes")
    check(sum(report["node_counts"].values()) == 994 and report["instances"] == 19, "nodes")
    check(report["external"] == {"AnmObj0001": 10}, "external animations")
    check(report["geometry_key"] == "3e7de039b6eec10c", "static geometry")
    commands = report["commands"]
    check(len(commands) == report["batches"] == 17, "draw count")
    check(sum(c[4] for c in commands) == 3 * report["triangles"] == 13707, "indices")
    check([c[2] for c in commands] == [0] * 13 + [1] * 4, "passes")
    check(len(report["materials"]) == 17, "resolved materials")
    for mesh, slot, render_pass, verts, count in commands:
        mat = report["materials"][mesh]
        check(mat["slot"] == slot and 0 < verts <= 65536 and count % 3 == 0, "draw bounds")
        if slot == 56:
            check(mat["name"] == "mat_road4" and count == 3840 and not render_pass, "road")
        if slot == 50:
            check(mat["name"] == "mat_ZturnR" and count == 60 and render_pass == 1, "keyed sign")
    check({c[1] for c in commands} == {34, *range(50, 66)}, "slots")
    for field, mib in (("cpu_bytes", 64), ("temporary_bytes", 8), ("gpu_bytes", 32)):
        check(0 < report[field] <= mib * 1024**2, field)
    check(report["peak_rss_bytes"] > 0, "RSS")
    return {k: report[k] for k in ("geometry_key", "commands", "res_key", "materials", "node_counts")}


def check_pixels(path):
    data = path.read_bytes()
    tag, start, w, h, planes, bits, compression = struct.unpack_from("<2s8xI4xiiHHI", data)
    check(tag == b"BM" and (w, abs(h), planes, bits, compression) == (1280, 720, 1, 24, 0), "BMP")
    check(len(data) >= start + w * abs(h) * 3, "BMP size")

    def rgb(x, y):
        row = h - y - 1 if h > 0 else y
        return struct.unpack_from("3B", data, start + (row * w + x) * 3)[::-1]

    # Interior areas on the extra road camera, independent of exact driver filtering.
    r, g, b = rgb(859, 345)
    check(r > 160 and g < 80 and b < 80, "sign border")
    check(max(rgb(859, 321)) < 90, "sign arrow")
    check(min(rgb(567, 200)) > 140 and max(rgb(700, 516)) < 155, "sky / road")
    return sha256(data[start:]).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("--graphics", action="store_true")
    parser.add_argument("--output", type=Path, help="directory for local JSON reports")
    parser.add_argument("--runner", nargs=argparse.REMAINDER, default=[])
    args = parser.parse_args()
    roots = {key: Path(os.environ["HT2_" + key.upper()]).resolve() for key in ("gog", "steam")}
    if args.output:
        for directory in roots.values():
            check(not args.output.resolve().is_relative_to(directory), "output inside game data")
        args.output.mkdir(parents=True, exist_ok=True)
    reference = pixels = None
    for edition, root in roots.items():
        before = snapshot(root)
        headers = inspect(root)

        def run(*options):
            result = subprocess.run([*args.runner, str(args.program.resolve()), "--data", str(root), *options],
                                    stdout=subprocess.PIPE, check=True, timeout=120)
            report = json.loads(result.stdout)
            nonlocal reference
            identity = scene(report, headers)
            check(reference is None or identity == reference, "geometry, commands and BF materials")
            reference = identity
            if "--camera" not in options:
                check(report["camera"] == "bf" and report["eye"] == [27, 3580, 6] and
                      report["target"] == [50, 3605, 4] and report["vertical_fov"] == 60, "camera")
            return report

        results = {"headless": run("--headless")}
        check("gles" not in results["headless"], "unexpected device")
        if args.graphics:
            results["benchmark"] = run("--benchmark")
            info = results["benchmark"]["gles"]
            check(info["version"].startswith("OpenGL ES") and info["fragment_precision"] == "mediump"
                  and info["depth_bits"] >= 16, "graphics profile")
            check((info["width"], info["height"], info["frames"]) == (320, 180, 1000), "benchmark")
            check(0 < info["p50_ms"] <= info["p95_ms"] <= info["p99_ms"], "percentiles")
            check(20000 < info["non_sky_pixels"] < 40000, "BF coverage")
            with TemporaryDirectory() as tmp:
                path = Path(tmp) / "road.bmp"
                results["road"] = run("--camera", "road", "--capture", str(path))
                digest = check_pixels(path)
                check(pixels is None or digest == pixels, "road camera across editions")
                pixels = results["road_pixels_sha256"] = digest
        check(before == snapshot(root), "read-only game data")
        if args.output:
            (args.output / (edition + ".json")).write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
        print(edition, "39 B3D, BF 4569 triangles, 17 batches", reference["geometry_key"],
              reference["res_key"], pixels or "headless")


if __name__ == "__main__":
    main()
