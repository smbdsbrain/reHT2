"""Freight scenarios for the private simulator lab. The game receives only keys/clicks."""
from pathlib import Path
import shutil
import time

from arrival import arrive, save_as, settle, unload
from observe import capture, press, read_hud, sha
from waybill import snapshot

# Only the two pre-gate snapshots produced by the isolated 0302 runs.
REPLAY = {
    "gog": "567b6c48d2eb1ba8ff13c3c348e4d22461853233409b4773c5a70d27618558d3",
    "steam": "1544f107227f53f5cfc77f42553556b3238177ca85d5bf3b337329e00a52187f",
}


def restore(source, save):
    original = snapshot(source)
    if original["count"] != 1 or original["target"] != 9:
        raise RuntimeError("expected order for town 9")
    shutil.copyfile(source, save)
    press("F9")
    time.sleep(6)
    remaining = read_hud(capture().load())["remaining"]
    if not remaining or abs(remaining-original["remaining"]) > 10 or sha(save) != original["sha256"]:
        raise RuntimeError("F9 failed")
    press("Pause")


def terminal(edition, pose, save, out, finish):
    # Prove the negative branch in a disposable copy before the automatic receipt.
    unload(pose, save, out, "minus")
    before = snapshot(out/"minus-idle.pl1")
    if snapshot(out/"minus-paid.pl1")["cash"] >= before["cash"]:
        raise RuntimeError("no penalty")
    press("Pause")
    restore(out/"minus-idle.pl1", save)
    # Stop further short on the approach, so both versions get the same
    # stationary control followed by a low-speed crossing.
    arrive(pose, save, out, (finish[0]-1.4, finish[1]))
    if snapshot(out/"verify.pl1")["count"] != 1:
        raise RuntimeError("early receipt, inspect arrival frames")
    settle(pose, save, out, finish)
    paid, again = [snapshot(out/(name+".pl1")) for name in ("paid", "again")]
    if paid["count"] or again["count"] or paid["cash"] != again["cash"] or paid["cash"] <= before["cash"]:
        raise RuntimeError("missing or duplicate payment")
    print("credited", edition, paid["cash"]-before["cash"], flush=True)


def run(edition, camera, save, out, last_only, observe):
    if last_only:
        source = Path("/work/before.pl1")
        if sha(source) != REPLAY[edition]:
            raise RuntimeError("unexpected checkpoint")
        restore(source, save)
        finish = (2377.5, -550.)
    else:
        from pilot import corridor, drive
        path = corridor(Path("/data"))
        shutil.copyfile(save, out/"spawn.pl1")
        for trial in range(4):
            if trial:
                shutil.copyfile(out/"spawn.pl1", save)
                press("F9")
                time.sleep(6)
            observe("pass"+str(trial), False)
            save_as(save, out, "load")
            order = snapshot(out/"load.pl1")
            if order["count"] == 1 and (order["source"], order["target"], order["cargo"]) == (3, 9, 26):
                break
        else:
            raise RuntimeError("different offer")
        press("Pause")
        drive(path, camera.pose, save, out)
        finish = path[-1]
        press("Pause")
        from arrival import brake
        brake(2)
        save_as(save, out, "approach")
        press("Pause")
    if last_only:
        terminal(edition, camera.pose, save, out, finish)
        return
    # Prefer the driving branch first. Repeat only the last approach if
    # another vehicle intervenes or we cross the trigger while braking.
    approach = out/"approach.pl1"
    for attempt in range(3):
        trace = out/("attempt"+str(attempt))
        trace.mkdir()
        try:
            if attempt:
                restore(approach, save)
            arrive(camera.pose, save, trace, (finish[0]-1.6-attempt*.4, finish[1]))
            if not snapshot(trace/"verify.pl1")["count"]:
                press("Pause")
                raise RuntimeError("early receipt")
            settle(camera.pose, save, trace, finish)
            paid, again = [snapshot(trace/(n+".pl1")) for n in ("paid", "again")]
            if paid["count"] or again["count"] or paid["cash"] != again["cash"]:
                press("Pause")
                raise RuntimeError("unconfirmed payment")
            for file in trace.iterdir():
                shutil.copyfile(file, out/file.name)
            print("credited", edition, paid["cash"]-snapshot(trace/"idle.pl1")["cash"], flush=True)
            break
        except RuntimeError as err:
            print("approach retry", str(err), flush=True)
    else:
        raise RuntimeError("could not deliver")
    press("Pause")
    restore(approach, save)
    unload(camera.pose, save, out, "minus")
    penalty = snapshot(out/"minus-paid.pl1")
    if (penalty["count"] or penalty["cash"] >= snapshot(out/"minus-idle.pl1")["cash"]
            or penalty["cash"] != snapshot(out/"minus-again.pl1")["cash"]):
        raise RuntimeError("unconfirmed penalty")
