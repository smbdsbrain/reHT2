"""Keyboard driver for the 0302 to 0900 test. No coordinates are written to the game."""
import json
from math import cos, hypot, sin
import shutil
import struct
import time

from steering import angle, corridor, Steering
from observe import capture, click, press, read_hud, xdo
from arrival import brake
from waybill import snapshot


def leg(steer, pose, log, files, save, out):
    held = set()

    def record(*args):
        log.write(json.dumps([time.monotonic(), *args])+"\n")

    def send(keys):
        for key in sorted(held-keys):
            xdo("keyup", key)
            held.remove(key)
            record("-", key)
        for key in sorted(keys-held):
            xdo("keydown", key)
            held.add(key)
            record("+", key)

    x, y, z, h = pose()
    i = best = steer.locate(x, y)
    record("command", f"go {steer.end} 22", [x, y, z, h])
    last_save = i-235
    pending = None
    reported = i-450
    empty = lost = 0
    v = rate = 0.
    press("Pause")
    start = progress = sample = previous = saved = time.monotonic()
    try:
        while time.monotonic()-start < 1850:
            time.sleep(max(0, previous+.054-time.monotonic()))
            t = time.monotonic()
            dt = t-previous
            previous = t
            ox, oy, oh = x, y, h
            x, y, z, h = pose()
            i = steer.locate(x, y, i)
            if i > best+2:
                best = i
                progress = t
            v += (((x-ox)*cos(h)+(y-oy)*sin(h))/dt-v)*min(1, dt*3.1)
            rate += (angle(h-oh)/dt-rate)*min(1, dt*8.5)
            delta = hypot(x-steer.path[i][0], y-steer.path[i][1])
            keys, error = steer.controls(i, x, y, h, v, rate)
            record("pose", i, x, y, z, h, v, rate, error)
            if t-sample > .75:
                sample = t
                hud = read_hud(capture().load())
                record("hud", hud)
                if i-reported >= 450:
                    print("progress", i, "of", steer.end, "remaining", hud["remaining"], flush=True)
                    reported = i
                    log.flush()
                empty = empty+1 if hud["remaining"] == 0 else 0
                if empty > 2:
                    return "reload", i
                # F9 cannot bring back a dead Wine process. Leave its private
                # trace for diagnosis and let the supervisor retry the trip.
                lost = lost+1 if all(hud[k] is None for k in ("remaining","gear","kmh")) else 0
                if lost>=6 and t-progress>4:
                    capture().save(out/"missing-hud.png")
                    raise RuntimeError("no instruments or motion")
                if pending and t-saved > 1:
                    point, stamp = pending
                    pending = None
                    if save.stat().st_mtime_ns > stamp:
                        try:
                            state = snapshot(save)
                        except (OSError, ValueError, struct.error):
                            continue
                        if state["count"] == 1 and state["target"] == 9:
                            target = out/f"checkpoint{point}.pl1"
                            shutil.copyfile(save, target)
                            files.append((point, target))
                            record("checkpoint", point, state["cash"], state["integrity"],
                                   state["remaining"], state["sha256"])
                if hud["rpm100"] == 0 and hud["gear"] == "N" and abs(v) < 6:
                    return "rescue", i
            if i >= steer.end-5:
                return "finish", i
            if t-progress > 12 or delta > 12 or abs(angle(steer.bearings[i]-h)) > 1.42:
                return "reload", i
            send(keys)
            if i-last_save >= 550 and abs(error) < .038 and abs(rate) < .08 and delta < 5 and t-saved > 6:
                last_save = i
                pending = (i, save.stat().st_mtime_ns)
                saved = t
                xdo("keydown", "F8")
                time.sleep(.115)
                xdo("keyup", "F8")
                record("save", i)
        raise RuntimeError("route timeout")
    finally:
        send(set())
        press("Pause")
        record("paused", pose(), i)
        log.flush()


def drive(path, pose, save, out):
    """Feedback driver with a bounded F8/F9 recovery policy."""
    steer = Steering(path)
    files = [(0, out/"load.pl1")]
    attempts = {}
    deadline = time.monotonic()+3000
    with (out/"control").open("x", encoding="utf8") as log:
        for attempt in range(24):
            if time.monotonic() > deadline:
                raise RuntimeError("recovery timeout")
            result, i = leg(steer, pose, log, files, save, out)
            print(result, i, pose(), flush=True)
            capture().save(out/f"leg{attempt}.png")
            if result == "finish":
                return
            area = i//250
            attempts[area] = attempts.get(area, 0)+1
            count = attempts[area]
            press("Pause")
            if result == "rescue" and count <= 2:
                brake(1.7)
                press("Escape")
                time.sleep(1)
                click(45, 298)  # 911, both 800x600 simulator profiles
                time.sleep(1)
                if read_hud(capture().load())["rpm100"] == 0:
                    press("space")
                time.sleep(.5)
                log.write(json.dumps([time.monotonic(), "rescue", i])+"\n")
            else:
                # A save in the middle of an accident may itself be unusable.
                # Roll back to an earlier verified save on a repeated failure.
                while len(files)>1 and files[-1][0] > i-45-200*(count-1):
                    files.pop()
                point, checkpoint = files[-1]
                shutil.copyfile(checkpoint, save)
                log.write(json.dumps([time.monotonic(), "reload", i, point])+"\n")
                press("F9")
                time.sleep(6)
                steer.caution = (max(0, i-155), i+75, max(7, 13-1.5*count))
            press("Pause")
    raise RuntimeError("recovery limit")
