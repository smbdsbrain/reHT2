"""Black-box observation inside a dedicated, networkless Wine/Xvfb container only."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess as sp
import time

from PIL import ImageGrab
from instruments import panel, read_hud


def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for b in iter(lambda: f.read(1024*1024), b""):
            h.update(b)
    return h.hexdigest()


def stamp():
    return [time.monotonic_ns(), time.time_ns()]


def capture():
    return ImageGrab.grab(xdisplay=":73")


def xdo(*args):
    return sp.run(["xdotool", *args], capture_output=True, check=True, timeout=4).stdout


def press(key):
    xdo("keydown", key)
    time.sleep(.17)
    xdo("keyup", key)
    time.sleep(.48)


def click(x, y):
    xdo("mousemove", str(x), str(y))
    time.sleep(.3)
    xdo("mousedown", "1")
    time.sleep(.12)
    xdo("mouseup", "1")
    time.sleep(.42)


def ready(im):
    hud = read_hud(im.load())
    return (hud["kmh"] == 0 and hud["gear"] == "N" and hud["remaining"] == 0
            and sum(im.getpixel((400, 180))[:3]) > 50 and not panel(im.load()))


def wait_frame(condition, seconds=60):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        im = capture()
        if condition(im):
            return im
        time.sleep(.23)
    raise RuntimeError("no matching screen")


def menu(im):
    return all(125 < im.getpixel(p)[0] < 235 for p in ((161, 131), (129, 121))) and (
        50 < im.getpixel((90, 238))[0] < 180)


def log(name, obj):
    (dest / (name+".json")).write_text(json.dumps(obj, indent=1), encoding="utf8")


def shot(name, im=None):
    if im is None:
        im = capture()
    path = dest / (name+".png")
    im.save(path)
    print(name, read_hud(im.load()), "panel", panel(im.load()), flush=True)
    return sha(path)


def observe(name, kickdown, camera=None):
    # Timestamp command intervals and every captured frame separately.
    actions = [(0.5, "keydown", "Up"), (3.55, "keyup", "Up"),
               (3.55, "keydown", "Down"), (6.85, "keyup", "Down")]
    if kickdown:
        actions.insert(0, (.15, "keydown", "Control_L"))
        actions.insert(3, (3.55, "keyup", "Control_L"))
    samples, commands = [], []
    unknown = None
    start = time.monotonic()
    index = 0
    try:
        while time.monotonic() < start+7.7:
            due = start+index*.05
            while actions and start+actions[0][0] <= due+.0001:
                t, kind, key = actions.pop(0)
                time.sleep(max(0, start+t-time.monotonic()))
                a = stamp()
                xdo(kind, key)
                commands.append(dict(kind=kind, key=key, before=a, after=stamp()))
            time.sleep(max(0, due-time.monotonic()))
            a = stamp()
            im = capture()
            b = stamp()
            sample = dict(before=a, after=b, **read_hud(im.load()))
            if camera:
                sample["view"] = camera.pose()
            samples.append(sample)
            if samples[-1]["gear"] is None:
                unknown = im
            index = max(index+1, int((time.monotonic()-start)*20))
    finally:
        xdo("keyup", "Up", "keyup", "Down", "keyup", "Control_L")
    log(name, dict(commands=commands, samples=samples))
    if unknown is not None:
        shot(name+"-unknown", unknown)
    shot(name+"-offer")
    print("sampled", len(samples), "peak", max(r["kmh"] or 0 for r in samples), flush=True)
    if kickdown or camera:
        return
    press("KP_Add")
    time.sleep(2.2)
    shot(name+"-accepted")
    if panel(capture().load()):
        press("F3")


def focus_probe(stall_app=None):
    # Keep the second window and every X event on this private framebuffer.
    game = xdo("getwindowfocus").decode().strip()
    rows = []

    def sample(phase):
        a = stamp()
        image = capture()
        b = stamp()
        active = xdo("getwindowfocus").decode().strip()
        rows.append(dict(phase=phase, before=a, after=b, game_focus=active == game,
                         **read_hud(image.load())))

    sample("normal")
    time.sleep(2.2)
    sample("missed")
    if stall_app is not None:
        # Stop only our child in the private PID namespace. The X server,
        # clocks and sampler keep running. Verify Linux really suspended it.
        stall_app.send_signal(signal.SIGSTOP)
        try:
            time.sleep(.15)
            status = Path(f"/proc/{stall_app.pid}/status").read_text()
            if "State:\tT" not in status:
                raise RuntimeError("game process did not stop")
            sample("stalled")
            time.sleep(2.2)
            sample("stalled")
        finally:
            stall_app.send_signal(signal.SIGCONT)
        time.sleep(.45)
        sample("resumed")
        time.sleep(2.2)
        sample("running")
    with sp.Popen(["xmessage", "-geometry", "80x40+0+500", "-title", "ref-focus",
                   "-timeout", "8", "probe"], stderr=sp.DEVNULL) as other:
        try:
            time.sleep(.25)
            target = xdo("search", "--onlyvisible", "--name", "^ref-focus$").splitlines()[0]
            xdo("windowfocus", target.decode())
            time.sleep(.4)
            sample("unfocused")
            time.sleep(2.6)
            sample("unfocused")
        finally:
            other.terminate()
            xdo("windowfocus", game)
    time.sleep(1.3)
    sample("return")
    time.sleep(2.2)
    sample("normal")
    if stall_app is not None:
        click(400, 290)
        time.sleep(2.2)
        sample("clicked")
        press("F3")
        sample("panel")
        shot("after-click")
    log("focus", rows)
    shot("return")


def survey(save, expected):
    # Separate branch after the measured drive. Do not mix its inputs with A/A.
    press("Tab")
    shot("loaded-map")
    press("Tab")
    press("F9")
    time.sleep(3)
    wait_frame(ready, 55)
    if sha(save) != expected:
        raise RuntimeError("save changed before survey")
    time.sleep(1)
    press("Tab")
    shot("start-map")
    press("Tab")
    press("F2")
    shot("company")
    press("F2")
    press("F1")
    shot("help")
    press("F1")


def run(edition, mode, label, reps, probe, extra, kickdown, stall, measure_keys=False, freight=None, stations=False):
    global dest
    base = Path("/tmp") / label
    base.mkdir()
    dest = base / "trace"
    dest.mkdir()
    game = base / "game"
    shutil.copytree("/data", game)
    ini = game / "TRUCK.INI"
    settings = ini.read_bytes()
    if b"arcad=0" not in settings or b"cartruck=1" not in settings:
        raise ValueError("use a fresh ref_inputs.py simulator profile")
    ini.write_bytes(settings.replace(b"cartruck=1", b"cartruck=0").replace(
        b"arcad=0", b"arcad=1" if mode == "arcade" else b"arcad=0"))
    protected = {p.relative_to(game): sha(p) for p in game.rglob("*")
                 if p.is_file() and not os.access(p, os.W_OK)}
    if Path("king.exe") not in protected or list(game.glob("*.pl1")):
        raise ValueError("expected read-only game files and no existing profile")
    info = dict(edition=edition, mode=mode, start=stamp(), files=len(protected),
                binaries={n: sha(game/n) for n in ("king.exe", "vehicle.tech", "merchandise.sch",
                                                     "mess.txt", "TRUCK.INI")})
    log("profile", info)
    print("boot", edition, label, flush=True)
    os.environ.update(WINEDLLOVERRIDES="mscoree,mshtml=;ddraw=b", WINEDEBUG="-all")
    sp.run(["wine", "reg", "add", r"HKCU\Software\Wine\Direct3D", "/v", "VideoMemorySize",
            "/t", "REG_SZ", "/d", "256", "/f"], check=True, stdout=sp.DEVNULL)
    with (base / "wine.log").open("wb") as stream:
        app = sp.Popen(["wine", "king.exe"], cwd=game, stdout=stream, stderr=stream)
        try:
            for _ in range(150):
                if app.poll() is not None:
                    raise RuntimeError("game exited before menu")
                try:
                    xdo("search", "--onlyvisible", "--name", "King Of The Road", "windowfocus")
                except sp.CalledProcessError:
                    pass
                time.sleep(.23)
                if menu(capture()):
                    break
            time.sleep(.65)
            main = wait_frame(menu, 8)
            info["menu"] = shot("menu", main)
            click(660, 148)
            click(492, 320)
            shot("settings")
            click(408, 144)
            wait_frame(ready, 95)
            time.sleep(.8)
            info["world"] = shot("world")
            press("F3")
            wait_frame(lambda im: panel(im.load()), 8)
            info["info"] = shot("info")
            press("F3")
            wait_frame(ready, 8)
            press("F8")
            time.sleep(.8)
            saves = list(game.glob("*.pl1"))
            if len(saves) != 1 or saves[0].stat().st_size < 50000:
                raise RuntimeError("quick save failed")
            info["quick"] = sha(saves[0])
            log("profile", info)
            if stations:
                from station_list import menu_stock
                log("stations", menu_stock(app, info["binaries"]["king.exe"]))
                reps=0
            camera = None
            if measure_keys or freight:
                from cockpit import Cockpit
                camera = Cockpit(app, info["binaries"]["king.exe"])
            if freight:
                from freight import run as run_freight
                try:
                    if freight == "dockmap":
                        from dock_lab import measure
                        measure(edition, camera, saves[0], dest, reps)
                    elif freight in ("braking", "validate", "coast", "rolling"):
                        from brake_lab import measure
                        measure(edition, camera, saves[0], dest, reps, freight)
                    else:
                        run_freight(edition, camera, saves[0], dest, freight=="finish", observe)
                finally:
                    camera.stream.close()
                camera = None
                reps = 0
            for i in range(reps):
                if i:
                    press("F9")
                    time.sleep(3)
                    wait_frame(ready, 55)
                    if sha(saves[0]) != info["quick"]:
                        raise RuntimeError("quick save changed during replay")
                    time.sleep(.7)
                name = "pass"+str(i)
                shot(name+"-before")
                observe(name, i % 2 == 1 if measure_keys else kickdown, camera)
            if camera:
                camera.stream.close()
            if probe or stall:
                focus_probe(app if stall else None)
            if extra:
                survey(saves[0], info["quick"])
            info["complete"] = True
        finally:
            shot("last")
            if app.poll() is None:
                xdo("key", "alt+F4")
                try:
                    app.wait(timeout=5)
                except sp.TimeoutExpired:
                    app.terminate()
                    app.wait(timeout=5)
            info["exit"] = app.returncode
            info["end"] = stamp()
            info["modified"] = [str(p) for p,h in protected.items()
                                if not (game/p).is_file() or sha(game/p) != h]
            log("profile", info)
    print("finished", label, info["exit"], info["modified"], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("edition", choices=["gog", "steam"])
    parser.add_argument("mode", choices=["sim", "arcade"])
    parser.add_argument("label")
    parser.add_argument("--reps", type=int, default=3)
    options = parser.add_mutually_exclusive_group()
    options.add_argument("--probe", action="store_true")
    options.add_argument("--survey", action="store_true")
    options.add_argument("--kickdown", action="store_true")
    options.add_argument("--stall", action="store_true")
    options.add_argument("--measure-keys", action="store_true")
    options.add_argument("--stations", action="store_true")
    options.add_argument("--freight", choices=["route", "finish", "braking", "validate", "coast", "rolling", "dockmap"])
    args = parser.parse_args()
    if (not Path("/run/.containerenv").exists() or os.environ.get("DISPLAY") != ":73" or
            not args.label.isalnum() or capture().size != (800, 600)):
        parser.error("requires dedicated 800x600 Podman lab")
    if not 1 <= args.reps <= 50:
        parser.error("expected 1..50 passes")
    if args.freight and args.mode != "sim":
        parser.error("freight requires sim")
    run(args.edition, args.mode, args.label, args.reps, args.probe, args.survey, args.kickdown,
        args.stall, args.measure_keys, args.freight, args.stations)
