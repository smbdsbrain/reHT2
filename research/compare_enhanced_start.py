"""Короткая сверка приборов Enhanced с замерами REF0. Кадры остаются во временной папке."""
import argparse
from configparser import ConfigParser
import json
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile

from PIL import Image

import ref_compare as ref
from ref_inputs import OPTIONS, normalize, require
from reference.instruments import panel, read_hud
from enhanced import DRIVE, HARNESS  # ref_compare adds the repository's tests directory.

STEP_MS = 33
# Same menu choices, F3 and quick save as reference/observe.py. The stock
# INI starts at cartruck=1 (car). The click changes it to 0 (truck).
START = DRIVE.split("190 shot menu")[0] + """200 click 660 148
226 click 492 320
253 click 408 144
g25 keydown F3
g30 keyup F3
g44 shot info
g45 keydown F3
g50 keyup F3
g65 keydown F8
g70 keyup F8
"""
ORIGIN = 109


def frame(us):
    step = STEP_MS * 1000
    return (us + step // 2) // step


def commands(attempt):
    # Input events are applied after drawing the current frame. Round the midpoint
    # of each event independently so a release and a press can share a tick.
    events = START
    for action, key, start, _, stop, _ in attempt["commands"]:
        code = "Left Ctrl" if key == "Control_L" else key
        events += f"g{ORIGIN + frame((start + stop) // 2)} {action} {code}\n"
    end = frame(attempt["end"][2])
    return events + f"g{ORIGIN + end} quit\n16000 quit\n", end


def controls(mode):
    base = runpy.run_path(str(HARNESS / "run.py"))["test_controls"]().decode("ascii")
    options = dict(OPTIONS, arcad=str(int(mode == "arcade")))
    groups = {"ENV": "sound joystick fullscreen xres yres",
              "EFFECTS": "midivol sfxvol engvol skivol control days weats video"}
    for section, keys in groups.items():
        header = f"[{section}]\n"
        extra = "".join(f"{key}={options[key]}\n" for key in keys.split())
        base = base.replace(header, header + extra)
    return normalize(base.encode("ascii"), options)


def measure(exe, root, edition, condition, attempt, work):
    script, end = commands(attempt)
    plan = work / "input.txt"
    plan.write_text(script, encoding="ascii")
    ini = work / "controls.ini"
    ini.write_bytes(controls(condition.split(".")[0]))
    settings = ref.load(HARNESS / "settings.json")
    settings["graphics"]["display"].update(width=800, height=600)
    config = work / "settings.json"
    config.write_text(json.dumps(settings), encoding="utf8")
    subprocess.run([sys.executable, HARNESS / "run.py", "--name", edition, "--script", plan,
                    "--exe", exe, "--game-dir", root, "--set-id", edition, "--runs-dir", work,
                    "--settings", config, "--ini", ini, "--api", "gl", "--step", str(STEP_MS),
                    "--env", "SDL_AUDIO_DRIVER=dummy", "--save-frames", f"{ORIGIN}-{ORIGIN + end}",
                    "--timeout", "360"], check=True)
    folder = work / edition
    log = (folder / "harness.log").read_text(encoding="utf8", errors="replace")
    require(f"gameframes {ORIGIN + end} " in log, "incomplete drive")
    profile = ConfigParser(interpolation=None)
    profile.read(folder / "truck.ini", encoding="latin1")
    mode = int(condition.startswith("arcade."))
    require(profile.getint("EFFECTS", "cartruck") == 0 and profile.getint("EFFECTS", "arcad") == mode,
            "wrong chassis or mode")
    require(any(p.stat().st_size > 50000 for p in (folder / "profiles").glob("*/*.pl1")), "missing F8")
    with Image.open(folder / "info.png") as image:
        require(panel(image.load()), "F3 not displayed")
    speeds = []
    gears = []
    for tick in range(ORIGIN, ORIGIN + end + 1):
        with Image.open(folder / f"f{tick}.png") as image:
            require(image.size == (800, 600), "wrong display size")
            hud = read_hud(image.load())
        if tick == ORIGIN:
            require(hud["kmh"] == 0 and hud["gear"] == "N" and hud["remaining"] == 0, "wrong initial HUD")
        require(hud["kmh"] is not None, f"unreadable speed at {tick}")
        speeds.append(hud["kmh"])
        if not gears or hud["gear"] != gears[-1]:
            gears.append(hud["gear"])
    require(speeds[0] == 0 and max(speeds) > 0, "no acceleration")
    return dict(frames=len(speeds), peak=max(speeds), final=speeds[-1], gears=gears)


def compare(exe, root, edition):
    original = ref.load(ref.EVIDENCE / f"ref0-{edition}.json")
    conditions = ref.check_original(original, edition)
    results = {}
    for condition, calibration in conditions.items():
        # One fresh start per condition. All original repeats define the range.
        name, attempt = next(ref.passes(original, condition))
        with tempfile.TemporaryDirectory() as work:
            result = measure(exe, root, edition, condition, attempt, Path(work))
        low, high = calibration["band"]
        result.update(original=name, originalBand=[low, high], inBand=low <= result["peak"] <= high)
        results[condition] = result
        print(edition, condition, result, flush=True)
    return dict(edition=edition, stepMs=STEP_MS, results=results)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("sets", type=Path)
    parser.add_argument("edition", choices=["steam", "gog"])
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    report = compare(args.exe.resolve(), args.sets.resolve(), args.edition)
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
