"""Last approach using ordinary game input in the reference container."""
import json
import math
from pathlib import Path
import shutil
import time

from observe import capture, panel, press, read_hud, xdo


def save_as(save, out, name):
    previous = save.stat().st_mtime_ns
    press("F8")
    time.sleep(.8)
    if save.stat().st_mtime_ns <= previous:
        raise RuntimeError("no fresh F8")
    shutil.copyfile(save, out/(name+".pl1"))


def brake(seconds):
    xdo("keydown", "Down")
    try:
        time.sleep(seconds)
    finally:
        xdo("keyup", "Down")


def arrive(pose, save, out, finish):
    # F3 can prevent F8 and freeze input. Close it before driving/saving.
    press("Pause")
    brake(2)
    if not panel(capture().load()):
        press("F3")
    time.sleep(.5)
    capture().save(out/"before.png")
    press("F3")
    save_as(save, out, "before")
    x, y, z, h = pose()
    fx, fy = finish[:2]
    if not (10 < fx-x < 60 and abs(y-fy) < 6 and abs(h) < .55):
        raise RuntimeError("outside final straight")
    previous, v, held = time.monotonic(), 0., set()
    started = previous
    frames = []
    rest = None
    try:
        while previous-started < 24:
            time.sleep(.062)
            t = time.monotonic()
            dt = t-previous
            previous = t
            old = x
            x, y, z, h = pose()
            v += ((x-old)/dt-v)*min(1, dt*5)
            left = fx-x
            angle = math.atan2(fy-y, max(8, min(left, 12))) - h
            want = set()
            if rest is not None or left < max(2, 1.3+v*v/9+v*.32):
                want.add("Down")
                if left < 4 and rest is None:
                    rest = t
            elif v < 5:
                want.add("Up")
            if left > 8:
                if angle > .04:
                    want.add("Left")
                if angle < -.04:
                    want.add("Right")
            if rest is not None and t-rest > 2:
                want.clear()
            for key in sorted(held-want):
                xdo("keyup", key)
            for key in sorted(want-held):
                xdo("keydown", key)
            held = want
            if not frames or t-frames[-1]["time"] >= .14:
                image = capture()
                hud = read_hud(image.load())
                image.save(out/("arrival%03d.png" % len(frames)), compress_level=1)
                frames.append(dict(time=t, pose=[x,y,z,h], speed=v, keys=sorted(want), **hud))
                print("arrival", len(frames)-1, round(left, 2), round(v, 2), hud["remaining"], flush=True)
            if rest and t-rest > 9:
                break
    finally:
        for key in held:
            xdo("keyup", key)
        (out/"arrival.json").write_text(json.dumps(frames, indent=1))
    capture().save(out/"stopped.png")
    if not panel(capture().load()):
        press("F3")
    capture().save(out/"post.png")
    if panel(capture().load()):
        press("F3")
    save_as(save, out, "post")
    time.sleep(3)
    capture().save(out/"verify.png")
    save_as(save, out, "verify")
    press("Pause")



def unload(pose, save, out, name):
    press("Pause")
    time.sleep(.5)
    capture().save(out/(name+"-idle.png"))
    save_as(save, out, name+"-idle")
    start = time.monotonic()
    action = "KP_Subtract"
    xdo("keydown", action)
    frames = []
    try:
        for i in range(34):
            if i == 1:
                xdo("keyup", action)
            im = capture()
            frames.append(dict(t=time.monotonic()-start, pose=pose(), **read_hud(im.load())))
            im.save(out/(name+"-%02d.png" % i), compress_level=1)
            time.sleep(.16)
    finally:
        xdo("keyup", action)
        (out/(name+".json")).write_text(json.dumps(frames, indent=1))
    print("issued", action, frames[0]["remaining"], frames[-1]["remaining"], flush=True)
    if not panel(capture().load()):
        press("F3")
    capture().save(out/(name+"-paid.png"))
    if panel(capture().load()):
        press("F3")
    save_as(save, out, name+"-paid")
    if read_hud(capture().load())["remaining"] == 0:
        press(action)
        time.sleep(2)
        capture().save(out/(name+"-again.png"))
        save_as(save, out, name+"-again")
    press("Pause")



def settle(pose, save, out, finish):
    # Precondition: paused and stopped just short of the receiving point.
    press("Pause")
    capture().save(out/"idle.png")
    save_as(save, out, "idle")
    x, y, _, h = pose()
    left = finish[0]-x
    if not (0 < left < 6 and abs(y-finish[1]) < 3 and abs(h) < .22):
        raise RuntimeError("missed receiving lane")
    rows = []
    t0 = time.monotonic()
    key = None
    try:
        while time.monotonic()-t0 < 6:
            t = time.monotonic()-t0
            wanted = "Up" if t < math.sqrt(left/1.3) else "Down" if t < 3.8 else None
            if key != wanted:
                if key:
                    xdo("keyup", key)
                if wanted:
                    xdo("keydown", wanted)
                key = wanted
            im = capture()
            rows.append(dict(t=t, pose=pose(), key=key, **read_hud(im.load())))
            if len(rows) <= 2 or (rows[-2]["remaining"] != rows[-1]["remaining"]):
                im.save(out/("gate%03d.png" % len(rows)), compress_level=1)
            if t > 3.2 and not (out/"receipt.png").exists():
                im.save(out/"receipt.png")
            time.sleep(.045)
    finally:
        if key:
            xdo("keyup", key)
        (out/"gate.json").write_text(json.dumps(rows, indent=1))
    print("gate", rows[0], rows[-1], flush=True)
    time.sleep(5)
    if panel(capture().load()):
        press("F3")
    save_as(save, out, "paid")
    if read_hud(capture().load())["remaining"] != 0:
        raise RuntimeError("order still active")
    press("KP_Subtract")
    time.sleep(3)
    capture().save(out/"again.png")
    save_as(save, out, "again")
    press("Pause")
