"""Проверка отдельного лаунчера без дисплея и без данных игры."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def fixture(root):
    # Just enough for the launcher's catalog and header checks. Never start a game on these stubs.
    package = root / "набор"
    objects = package / "objects"
    objects.mkdir(parents=True)
    data = {}
    for key, codec in (
        ("vehicles/vehicle", "vehicles"), ("settings/truck", "settings"),
        ("settings/kmjin", "settings"), ("fonts/menu", "font"), ("strings/mess", "strings"),
        ("libraries/common/common", "library"), ("scenes/common/trucks", "scene"),
        ("tables/merchandise", "table"), ("libraries/load", "library"), ("roads/env/bf", "roads"),
    ):
        binary = codec in ("library", "scene", "font")
        content = b"RHP3" if binary else b"{}"
        if codec == "settings":
            content = b'{"schema":"reht2.settings/1","sections":[{"id":"EFFECTS","entries":[["autgb","on"]]}]}'
        digest = hashlib.sha256(content).hexdigest()
        (objects / (digest + (".rpk" if binary else ".json"))).write_bytes(content)
        data[key] = dict(category=codec, size=len(content), sha256=digest, codec=f"reht2.{codec}/1")
    doc = dict(schema="reht2.set/3", api=1, id="fixture", version="3", provider="compiled", objects=data)
    (package / "set.json").write_text(json.dumps(doc), encoding="utf8")
    return objects / (data["fonts/menu"]["sha256"] + ".rpk")


def test(exe, work, roots, ids):
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_AUDIO_DRIVER="dummy")
    selection = work / "выбор.cfg"
    profiles = work / "профили"
    pictures = work / "frames"

    def run(program, *args, error=False):
        result = subprocess.run([program, *args], cwd=work, env=env, capture_output=True, timeout=40)
        if result.returncode != (2 if error else 0):
            raise RuntimeError((args, result.returncode, result.stderr[-500:]))
        return result.stdout

    def capture(program, *args):
        run(program, *args, "--capture", pictures)
        frames = set()
        for name in ("graphics", "gameplay", "interface", "truck", "sources"):
            file = pictures / (name + ".png")
            image = file.read_bytes()
            if not image.startswith(b"\x89PNG\r\n\x1a\n"):
                raise RuntimeError(name)
            frames.add(image)
            file.unlink()
        return frames

    # Empty installation in a different working directory, including non-ASCII paths.
    folder = work / "бин с пробелами"
    folder.mkdir()
    local = Path(shutil.copy2(exe, folder))
    config = dict(sets=["../данные"], profile="../профили", selection="../выбор.cfg")
    (folder / "reht2_launcher.json").write_text(json.dumps(config), encoding="utf8")
    empty = capture(local)
    asset = fixture(work / "данные")
    full = capture(local, "--set", "fixture")
    if len(full) != 5 or full & empty:
        raise RuntimeError("expected five separate settings pages")
    # The game is a separate process. Merely opening a page must not need its executable.
    asset.write_bytes(b"bad!")
    broken = capture(local)
    run(local, "--check-set", "--set", "fixture", error=True)
    if broken & full or broken == empty or profiles.exists() or selection.exists():
        raise RuntimeError("invalid catalog state or unexpected writes")
    print("OK launcher: empty folder, five tabs, damaged set, no writes")

    # Discover an extra Steam library. Only the installed build identifies a snapshot.
    steam = work / "Steam"
    library = work / "Библиотека Steam"
    (steam / "steamapps").mkdir(parents=True)
    (library / "steamapps/common/Test").mkdir(parents=True)
    path = str(library).replace("\\", "\\\\")
    (steam / "steamapps/libraryfolders.vdf").write_text(
        f'"libraryfolders" {{ "1" {{ "path" "{path}" "apps" {{ "4487840" "0" }} }} }}', encoding="utf8")
    manifest = library / "steamapps/appmanifest_4487840.acf"
    acf = ('"AppState" { "appid" "4487840" "installdir" "Test" "StateFlags" "4" '
           '"buildid" "654" "TargetBuildID" "999" }')
    manifest.write_text(acf, encoding="utf8")
    env["REHT2_STEAM_ROOT"] = str(steam)
    if not run(local, "--list-sources").startswith(b"steam@654\t"):
        raise RuntimeError("expected installed build in second library")
    manifest.write_text(acf.replace('"4"', '"1026"'), encoding="utf8")
    run(local, "--import", "steam", error=True)
    manifest.write_text(acf.replace("4487840", "111"), encoding="utf8")
    if run(local, "--list-sources") or profiles.exists():
        raise RuntimeError("wrong app or import during update")

    # Different builds coexist. A missing pin must never turn into an automatic upgrade.
    catalog = work / "snapshots"
    fixture(catalog)
    game = exe.with_name("reht2" + exe.suffix)
    for build in ("101", "202"):
        folder = catalog / ("steam@" + build)
        shutil.copytree(catalog / "набор", folder)
        doc = json.loads((folder / "set.json").read_bytes())
        doc.update(id="steam", provider="steam", version=build, steam=dict(appId="4487840", buildId=build))
        (folder / "set.json").write_text(json.dumps(doc), encoding="utf8")
    sets = run(game, "--sets", catalog, "--list-sets")
    for build in ("101", "202"):
        if f"steam@{build}\t{build}\tbase".encode() not in sets:
            raise RuntimeError(sets)
    choice = ["--sets", catalog, "--profile", profiles, "--set-settings", selection, "--check-set"]
    run(exe, *choice, "--set", "steam", error=True)
    (catalog / "steam@101").rename(work / "removed")
    for old in ("steam@101", "steam"):
        selection.write_bytes(f"reht2-selection\t1\n{old}\n".encode())
        run(exe, *choice, error=True)
        run(game, *choice, error=True)
        selection.unlink()
    print("OK launcher: external Steam library, updates, two builds, missing build")
    # Optional test with complete local installs. The child reports its own mounted ID.
    args = ["--profile", profiles, "--set-settings", selection]
    for root in roots:
        args.extend(["--sets", root])
    for key in ids:
        selected = json.loads(run(exe, *args, "--set", key, "--check-set"))
        if key not in (selected["set"], selected["set"].split("@")[0]) or not selected["roadFiles"] or selection.exists():
            raise RuntimeError(selected)
        pin = selected["set"] if selected["set"].startswith("steam@") and selected["set"] != "steam@1" else key
        selection.write_bytes(f"reht2-selection\t1\n{pin}\n".encode())
        if json.loads(run(exe, *args, "--check-set")) != selected:
            raise RuntimeError("restored a different resource set")
        selection.unlink()
        print("OK launcher -> reht2", selected)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--sets", type=Path, action="append", default=[])
    parser.add_argument("--set", action="append", default=[])
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="reht2-launch-") as tmp:
        test(options.exe.resolve(), Path(tmp).resolve(), [p.resolve() for p in options.sets], options.set)
