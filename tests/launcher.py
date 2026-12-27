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
        for name in ("graphics", "gameplay", "interface"):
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
    if len(full) != 3 or full & empty:
        raise RuntimeError("expected three separate settings pages")
    # The game is a separate process. Merely opening a page must not need its executable.
    asset.write_bytes(b"bad!")
    broken = capture(local)
    run(local, "--check-set", "--set", "fixture", error=True)
    if broken & full or broken == empty or profiles.exists() or selection.exists():
        raise RuntimeError("invalid catalog state or unexpected writes")
    print("OK launcher: empty folder, three tabs, damaged set, no writes")
    # Optional test with complete local installs. The child reports its own mounted ID.
    args = ["--profile", profiles, "--set-settings", selection]
    for root in roots:
        args.extend(["--sets", root])
    for key in ids:
        selected = json.loads(run(exe, *args, "--set", key, "--check-set"))
        if selected["set"].split("@")[0] != key or not selected["maps"] or selection.exists():
            raise RuntimeError(selected)
        selection.write_bytes(f"reht2-selection\t1\n{key}\n".encode())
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
