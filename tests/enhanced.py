"""Проверка общей точки входа. Прогоны с данными игрока включаются явно."""
import argparse
import json
from pathlib import Path
import re
import runpy
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
HARNESS = ROOT / "engine/tools/harness"
DRIVE = """20 key Escape
40 key Escape
60 key Escape
80 key Escape
100 key Escape
120 key Escape
140 key Escape
160 key Escape
190 shot menu
200 key Return
250 shot start
260 click 400 140
g5 shot world
g10 keydown Up
g64 keyup Up
g70 shot driving
g80 quit
16000 quit
"""


def check(value, context):
    if not value:
        raise RuntimeError(context)


def check_bridge(path):
    # At tick 180 the left lane must be grey asphalt. A legacy sea plane at z=0 hid it.
    raw = path.read_bytes()
    offset, _, w, h, _, depth = struct.unpack_from("<IIiiHH", raw, 10)
    check(raw[:2] == b"BM" and depth == 32 and w > 0 and h != 0, "invalid bridge capture")
    check(len(raw) >= offset + 4*w*abs(h), "truncated bridge capture")

    def sample(x, y):
        row = y*abs(h)//600
        if h > 0:
            row = h - row - 1
        i = offset + 4*(row*w + x*w//800)
        return raw[i:i+3]

    lane = [sample(x, y) for x in range(220, 320, 10) for y in range(370, 460, 10)]
    check(sum(45 < min(c) and max(c) < 180 and max(c)-min(c) < 45 for c in lane) >= 80,
          "left lane covered or missing")
    sea = sample(70, 300)
    check(max(sea)-min(sea) > 50, "missing water outside the bridge")


def test(exe, work, options):
    results = {}
    def run(*args, fail=None, reply=b""):
        proc = subprocess.run([*options.emulator, exe, *args], cwd=work, input=reply,
                              capture_output=True, timeout=90)
        if fail is None:
            check(proc.returncode == 0, (args, proc.returncode, proc.stderr[-500:]))
        else:
            check(proc.returncode != 0 and fail in proc.stderr, (args, proc.stderr))
        return proc.stdout

    if options.archive_contract:
        sets = ROOT / "sets/archive"
        cfg = work / "choice.cfg"
        listing = run("--sets", sets, "--list-sets")
        check(b"harbor\t1.0\tbase" in listing and b"parcel\t1\tharbor@1.0" in listing, listing)
        demo = json.loads(run("--sets", sets, "--set", "harbor", "--headless"))
        check(demo["engine"] == "enhanced" and demo["ticks"] == 364 and demo["distance_m"] == 240, demo)
        check(demo["job"] == dict(phase="paid", received=204, credit_micro=239174780,
                                  balance_micro=3239174780), demo)
        tape = work / "run.json"
        contract = ["--sets", sets, "--set", "harbor", "--headless"]
        part = json.loads(run(*contract, "--ticks", "170", "--run-save", tape))
        check(part["job"]["phase"] == "transit" and 100 < part["distance_m"] < 120, part)
        check(json.loads(run(*contract, "--run-load", tape)) == demo, "different resumed order")
        run(*contract, "--overlay", "parcel", "--run-load", tape, fail=b"incompatible resource")
        run(*contract, "--ticks", "-1", fail=b"bad tick")
        run(*contract, "--capture", work / "capture.bmp", fail=b"headless capture")
        def delivery(report):
            return dict(ticks=report["ticks"], kg=int(report["job"]["received"]),
                        credit=report["job"]["credit_micro"], frames=0)
        results["harbor"] = delivery(demo)
        if options.graphics:
            image = work / "harbor.bmp"
            window = json.loads(run("--sets", sets, "--set", "harbor", "--capture", image))
            check(window["job"] == demo["job"] and window["ticks"] == demo["ticks"], "different delivery")
            check(window["graphics"].startswith("OpenGL ES") and window["frames"] > 1, "inactive renderer")
            check(image.stat().st_size > 1024 and image.read_bytes()[:2] == b"BM", "capture")
            run("--sets", sets, "--set", "harbor", "--ticks", "180", "--capture", work / "bridge.bmp")
            check_bridge(work / "bridge.bmp")
            print("OK", window["graphics"], window["frames"], "frames, bridge visible")
            results["harbor"]["frames"] = window["frames"]
        run("--sets", sets, "--set", "harbor", "--overlay", "parcel", "--check-set", "--set-settings", cfg)
        layer = json.loads(run("--sets", sets, "--set-settings", cfg, "--headless"))
        check(layer["resources"]["overlays"] == ["parcel@1"] and layer["job"]["phase"] == "paid", "overlay")
        check(layer["job"]["received"] == 850 and layer["job"]["credit_micro"] != demo["job"]["credit_micro"], layer)
        check(layer["job"]["credit_micro"] == 622055401, layer)
        results["harbor+parcel"] = delivery(layer)
        # Independent author, different IDs, file name, vehicle, map length and starting capital.
        island = work / "isolated" / "third-party"
        shutil.copytree(sets / "harbor", island)
        descriptor = island / "set.json"
        manifest = json.loads(descriptor.read_bytes())
        cats = manifest["categories"]
        manifest.update(id="island", version="2")
        cats["map"]["length_m"] = 180
        cats["scenario"].update({"from": "YARD", "to": "DOCK", "vehicle": "Cedar", "opening": 4000})
        cats["vehicles"]["id"] = "Cedar"
        (island / cats["geometry"]).rename(island / "scene.data")
        cats["geometry"] = "scene.data"
        descriptor.write_text(json.dumps(manifest),encoding="utf8")
        independent = ["--sets", island.parent, "--set", "island", "--headless"]
        sample = json.loads(run(*independent))
        check(sample["engine"]=="enhanced" and sample["job"]["phase"]=="paid" and
              sample["distance_m"]==180 and sample["job"]["balance_micro"]==4000000000+sample["job"]["credit_micro"]
              and sample["ticks"] < demo["ticks"], sample)
        # A town allowance of 100 m yields 10 s. At 33 ms per tick the order expires on tick 304.
        cats["map"]["length_m"] = 300
        cats["economy"]["deadline_m"] = 100
        descriptor.write_text(json.dumps(manifest),encoding="utf8")
        expired = json.loads(run(*independent))
        check(expired["ticks"] == 304 and expired["job"]["phase"] == "expired"
              and expired["job"]["received"] == 0 and expired["job"]["credit_micro"] < 0
              and expired["job"]["balance_micro"] == 4000000000+expired["job"]["credit_micro"], expired)
        descriptor.write_text(json.dumps(dict(manifest,api=999)),encoding="utf8")
        run(*independent, fail=b"incompatible_api")
        descriptor.write_text(json.dumps(manifest),encoding="utf8")
        (island / "scene.data").unlink()
        run(*independent, fail=b"missing_resource")
        dialog = ["--sets", sets, "--choose-set", "--set-settings", cfg, "--check-set"]
        before = cfg.read_bytes()
        run(*dialog, reply=b"0\n")
        check(cfg.read_bytes() == before, "cancel changed settings")
        run(*dialog, reply=b"1\n1\n")
        base = json.loads(run("--sets", sets, "--set-settings", cfg, "--headless"))
        check(base["resources"] == demo["resources"], "settings did not switch back to base")
        run("--sets", sets, "--overlay", "parcel", "--check-set", fail=b"missing base")
    else:
        sets = work / "registry"
        cfg = work / "choice.cfg"
        sets.mkdir()
        # A non-playable fixture exercises the same provider as the game without shipping assets.
        for key in ["harbor", "river"]:
            entry = sets / key
            entry.mkdir()
            manifest = dict(schema="reht2.set/3", api=1, id=key, version="3", provider="compiled",
                            objects={"strings/mess": dict(category="locale", size=8,
                                     sha256="0"*64, codec="reht2.strings/1")})
            (entry / "set.json").write_text(json.dumps(manifest), encoding="utf8")
        listing = run("--sets", sets, "--list-sets")
        check(b"harbor\t3\tbase" in listing and b"river\t3\tbase" in listing, listing)
        # Exercise the provider filter even in a checkout with no local resource packs.
        archive = work / "archive"
        legacy = archive / "legacy"
        legacy.mkdir(parents=True)
        categories = dict.fromkeys(("geometry", "map", "materials", "vehicles", "economy", "scenario"), "test.tsv")
        (legacy / "set.json").write_text(json.dumps(dict(schema="reht2.set/2", api=1, id="legacy",
            version="1", provider="native", categories=categories)), encoding="utf8")
        check(not run("--sets", archive, "--list-sets"), "archived demo offered in game")
        dialog = ["--sets", sets, "--choose-set", "--set-settings", cfg, "--check-set"]
        run(*dialog, reply=b"0\n")
        check(not cfg.exists(), "cancel committed selection")
        run(*dialog, reply=b"1\n", fail=b"missing or truncated")
        check(not cfg.exists(), "invalid set committed selection")
        run("--sets", sets, "--set", "harbor", "--headless", fail=b"missing or truncated")
        run("--sets", sets, "--set", "harbor", "--headless", "--ticks", "-1", fail=b"bad tick")
        run("--sets", sets, "--overlay", "parcel", "--check-set", fail=b"missing base")
        sets = work / "empty"
        sets.mkdir()
    broken = work / "missing/steam"
    broken.mkdir(parents=True)
    (broken / "set.tsv").write_text("reht2-set\t1\nengine\t1\nid\tsteam\nversion\t1\nprovider\tsteam\n", encoding="utf8")
    run("--sets", broken.parent, "--set", "steam", "--check-set", "--profile", work / "profiles", fail=b"missing")
    print("OK selection, cancellation, missing inputs")

    if options.edition or options.probe_cd:
        check(options.originals, "--edition or --probe-cd requires --originals DIR")
    if options.probe_cd:
        check("cd" not in options.edition, "use either --edition cd or --probe-cd")
        root = options.originals.resolve()
        subprocess.run([sys.executable, ROOT / "tools/import_game.py", "cd",
                        "--verify", "--out", root / "cd"], check=True)
        rows = json.loads((root / "cd/set.json").read_bytes())["objects"]
        run("--sets", root, "--profile", work / "profiles", "--set", "cd",
            "--check-set", fail=b"missing kmjin.ini")
        results["cd"] = dict(files=len(rows), maps=sum(k.endswith(".way") or k.startswith("roads/") for k in rows),
                             missing="kmjin.ini")
    for edition in options.edition:
        root = (options.harbor_root if edition == "harbor" and options.harbor_root else options.originals).resolve()
        # The world must resolve roads even when the OS path is not a game-encoded string.
        profile = work / "Профили игрока"
        request = ["--sets", sets, "--sets", root, "--profile", profile, "--set-settings", cfg, "--check-set"]
        selected = json.loads(run(*request, "--set", edition))
        source = root / edition
        if edition == "steam" and (root / selected["set"] / "set.json").is_file():
            source = root / selected["set"]
        metadata = source / "set.json"
        doc = json.loads(metadata.read_bytes()) if metadata.is_file() else {}
        build = doc.get("steam", {}).get("buildId")
        key = edition + "@" + (build or ("3" if edition == "harbor" else "1"))
        road_files = selected.get("roadFiles", selected.get("maps", 0))
        check(selected["set"] == key and road_files > 0, selected)
        check(selected == json.loads(run(*request)), "saved selection")
        compiled = doc.get("schema") == "reht2.set/3"
        check(len(list(profile.glob(key + "-*/kmjin.ini"))) == int(not compiled), "profile")
        if compiled:
            check(all("codec" in row and "text" not in row for row in doc["objects"].values()), "opaque resource")
            check(all("." not in key for key in doc["objects"]), "source file names")
            check(not list(source.rglob("*.bin")), "opaque files")
        run("--sets", root, "--profile", source, "--set", edition, "--check-set", fail=b"profile inside")
        print("OK", selected)
        # Historical evidence schemas use the old key for the WAY file count.
        results[edition] = dict(maps=road_files)
        # Both tests must start from the same controls and game settings.
        run(*request, "--headless", "--set", edition)
        folder, = (profile / "headless").glob(key + "-*")
        ini = folder / "truck.ini"
        controls = runpy.run_path(str(HARNESS / "run.py"))["patch_ini"]((HARNESS / "truck.ini").read_bytes())
        if compiled:
            defaults = runpy.run_path(str(ROOT / "tools/resource_codec.py"))["settings"](controls)
            (folder / "truck.settings.json").write_text(json.dumps(defaults), encoding="utf8")
        else:
            ini.write_bytes(controls)
        def replay(ticks):
            return json.loads(run("--sets", root, "--profile", profile, "--set", edition,
                                  "--headless", "--ticks", str(ticks)))
        state = replay(80)
        check(state["ticks"] == 80 and state["players"] > 1 and state["graphics"] == "none", state)
        check(replay(10)["state"] != state["state"], "world did not change")
        if compiled:
            check(not list(folder.glob("*.ini")), "raw settings in v3 profile")
            check(json.loads((folder / "truck.settings.json").read_bytes())["schema"]=="reht2.settings/1",
                  "settings did not survive replay")
        print("OK", edition, "headless", state)
        results[edition].update(ticks=state["ticks"], players=state["players"], headless=state["state"])
        if options.evidence:
            check(doc["schema"] == ("reht2.set/2" if options.archive_contract else "reht2.set/3"), "package schema")
            role = "vehicles/vehicle" if compiled else "vehicle.tech"
            check(doc["objects"][role]["codec"] == "reht2.vehicles/1" and selected["vehicles"] > 0,
                  "missing typed vehicles")
            results[edition]["files"] = len(doc["objects"])
            results[edition]["vehicles"] = selected["vehicles"]
        if options.drive:
            visual = drive(exe, root, edition, work, options.drive, options.trace_dir)
            check(all(visual[k] == state[k] for k in ("state", "players")), (state, visual))
            results[edition].update(visual)
        if edition == "harbor":
            check(compiled and doc["provider"] == "compiled", "expected a full v3 Harbor package")
            subprocess.run([sys.executable, ROOT / "tools/build_harbor.py", "--verify",
                            "--out", root / edition], check=True)
            continue
        subprocess.run([sys.executable, ROOT / "tools/import_game.py", edition,
                        "--verify", "--out", source], check=True)
    if options.evidence:
        tools = runpy.run_path(str(ROOT / "research/resource_sets.py"))
        host = tools["platform"](exe)
        check((host in ("armhf", "arm64")) == bool(options.emulator), "specify QEMU for ARM evidence")
        report = dict(schema=2 if options.archive_contract else 3, platform=host,
                      api=options.drive or "headless", samples=results)
        target = tools["validate_current"](report)
        options.evidence.mkdir(exist_ok=True, parents=True)
        text = json.dumps(report, indent=2, sort_keys=True) + "\n"
        (options.evidence / target).write_bytes(text.encode("ascii"))


def drive(exe, root, edition, work, api, trace_dir, *, commands=DRIVE, ticks=80):
    script = work / "drive.txt"
    script.write_text(commands, encoding="ascii")
    settings = json.loads((HARNESS / "settings.json").read_text(encoding="utf8"))
    settings["graphics"]["display"].update(width=800, height=600)
    config = work / "settings.json"
    config.write_text(json.dumps(settings), encoding="utf8")
    trace = ["--env", "REHT2_TRACE_PLAYERS=1"] if trace_dir else []
    subprocess.run([sys.executable, HARNESS / "run.py", "--name", edition, "--script", script,
                    "--exe", exe, "--game-dir", root, "--set-id", edition, "--runs-dir", work,
                    "--settings", config, "--api", api, "--env", "SDL_AUDIO_DRIVER=dummy",
                    "--timeout", "240", *trace], check=True)
    log = (work / edition / "harness.log").read_text(encoding="utf8", errors="replace")
    states = re.findall(r"^state (\d+) players (\d+) rand \w+ hash (\w+)$", log, re.M)
    check(f"gameframes {ticks} " in log and [int(s[0]) for s in states] == list(range(ticks+1)), "incomplete drive")
    check(all(int(s[1]) > 1 for s in states) and len({s[2] for s in states}) > 1, "empty world")
    check(len(list((work / edition).glob("*.png"))) == 4, "missing frames")
    profiles = list((work / edition / "profiles").glob("*/*.pl1"))
    check(len(profiles) == 1 and profiles[0].stat().st_size > 0, "missing isolated driver profile")
    if trace_dir:
        trace_dir.mkdir(exist_ok=True, parents=True)
        with (trace_dir / (edition + "-" + api + ".log")).open("x", encoding="utf8") as out:
            for line in log.splitlines():
                if line.startswith(("actor ", "state ")):
                    print(line, file=out)
    print("OK", edition, api, "states", len(states), "last", states[-1])
    return dict(frames=len(states)-1, players=int(states[-1][1]), state=states[-1][2])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--originals", type=Path)
    parser.add_argument("--harbor-root", type=Path, help="второй корень для совместного прогона")
    parser.add_argument("--evidence", type=Path, help="каталог для обезличенной сводки")
    parser.add_argument("--trace-dir", type=Path, help="новые локальные журналы участников для сравнения ОС")
    parser.add_argument("--graphics", action="store_true", help="оконная проверка, по умолчанию с OpenGL")
    parser.add_argument("--emulator", nargs=argparse.REMAINDER, default=[])
    parser.add_argument("--edition", action="append", default=[], choices=("steam", "gog", "cd", "harbor"))
    parser.add_argument("--probe-cd", action="store_true", help="проверить неполный импорт CD без kmjin.ini")
    parser.add_argument("--drive", choices=("d3d11", "gl"), help="нужна сборка KING_TEST_HARNESS=ON")
    parser.add_argument("--archive-contract", action="store_true", help="только для архивного исполняемого файла v2")
    args = parser.parse_args()
    if args.graphics and not args.archive_contract:
        args.drive = args.drive or "gl"
    if args.drive and not args.edition:
        parser.error("--drive requires --edition")
    if args.trace_dir and not args.drive:
        parser.error("--trace-dir requires --drive")
    with tempfile.TemporaryDirectory(prefix="reHT2-") as directory:
        test(args.exe.resolve(), Path(directory), args)
