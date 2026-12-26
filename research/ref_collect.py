"""Reduce private Wine captures to timings and HUD readings. Needs Pillow locally."""
import argparse
from datetime import datetime, timezone
from hashlib import sha256
import json
from pathlib import Path

from ref_inputs import LOCAL, digest, require
from reference.instruments import panel, read_hud


# Exact RGB region fingerprints from manually checked 800x600 frames. A new
# layout, order or ranking requires independent inspection, never nearest OCR.
LABELS = {
    "gog": ("4c02cdcf1e", "11e1abb437", "6baf44cdaf", "08d259e41e", "630ae11c4b"),
    "steam": ("b8c4e892ea", "c84dc5155d", "45809787a0", "55182ff982", "4aa1f2d7e3")
}
RANK = {"1fd777166f": [4, 4], "2a9ef81932": [4, 4], "e8108423e1": [3, 3],
        "b6d45164c6": [1, 1], "84ab75ede9": [1, 1]}
ORDER = dict(loading_point=2, reward_max=9885, limit_s=1738, mass_t=1.71, volume_m3=45.67,
             fragility_pct=25)
SERIES = ("sim2", "sim3", "sim4", "arc1", "arc2", "maps", "ctrlsim1", "ctrlsim2",
          "ctrlarcade1", "ctrlarcade2")


def read(path):
    return json.loads(path.read_text(encoding="utf8"))


def region(image, box):
    return sha256(image.crop(box).tobytes()).hexdigest()[:10]


def check_f3(im, ed, accepted):
    require(panel(im.load()), "F3 hidden")
    cash, vehicle, empty, offer, active = LABELS[ed]
    require(region(im, (20, 289, 173, 305)) == cash and
            region(im, (20, 405, 168, 420)) == vehicle, "inspect cash/vehicle")
    require(region(im, (19, 231, 173, 254)) == (active if accepted else empty),
            "inspect current order")
    if accepted:
        require(region(im, (616, 255, 780, 439)) == offer, "inspect offer")
        rank = region(im, (87, 10, 148, 38))
        require(rank in RANK, f"inspect rank {rank}")
        return RANK[rank]


def relative(row, origin):
    # monotonic and wall-clock readings, microseconds relative to first sample
    return [round((t-origin[j])/1000) for name in ("before", "after")
            for j, t in enumerate(row[name])]


def reduce_pass(raw):
    samples = raw["samples"]
    base = samples[0]["before"]
    commands = [[r["kind"], r["key"], *relative(r, base)] for r in raw["commands"]]
    clocks = [relative(r, base) for r in samples]
    require(all(b[0] > a[2] and b[1] > a[3] for a, b in zip(clocks, clocks[1:])),
            "capture clock discontinuity")
    changes = []
    for i, (row, t) in enumerate(zip(samples, clocks)):
        state = [row["kmh"], row["rpm100"], row["gear"]]
        require(None not in state and row["remaining"] == 0, "unreadable HUD or active order")
        if not i or state != changes[-1][-3:]:
            changes.append([clocks[max(i-1, 0)][0], t[0], t[2], *state])
    jumps = [[b[0], b[1]-b[0] - (a[1]-a[0])] for a, b in zip(clocks, clocks[1:])
             if abs(b[1]-b[0] - (a[1]-a[0])) > 10000]
    return dict(commands=commands, samples=len(samples), end=clocks[-1], wall_jumps_us=jumps,
                max_gap_us=max(b[0]-a[0] for a, b in zip(clocks, clocks[1:])),
                max_capture_us=max(t[2]-t[0] for t in clocks),
                clock_skew_us=max(abs(t[j]-t[j+1]) for t in clocks for j in (0, 2)),
                changes=changes)


def session(folder, ed):
    from PIL import Image

    def frame(name):
        with Image.open(folder/(name+".png")) as im:
            require(im.size == (800, 600) and im.mode == "RGB", "unexpected framebuffer")
            return im.copy()

    data = read(folder/"profile.json")
    require(data["edition"] == ed and data["complete"] and data["modified"] == [], "profile")
    for name in ("info", "world", "menu"):
        require(digest(folder/(name+".png")) == data[name], name)
    settings = frame("settings")
    left, right = (settings.getpixel((x, 180))[1] for x in (389, 480))
    require(max(left, right) > 225 and min(left, right) < 150 and
            ("arcade" if left > right else "sim") == data["mode"], "check mode")
    check_f3(frame("info"), ed, False)
    out = {k: data[k] for k in ("mode", "files", "binaries", "quick", "info", "world",
                                 "exit", "modified")}
    out["utc"] = datetime.fromtimestamp(data["start"][1]/1e9, timezone.utc).isoformat()
    out["passes"] = []
    for i in range(len(list(folder.glob("pass*.json")))):
        name = f"pass{i}"
        raw = read(folder/(name+".json"))
        before = read_hud(frame(name+"-before").load())
        require(before["gear"] == "N" and before["kmh"] == before["remaining"] == 0, name)
        attempt = reduce_pass(raw)
        if attempt["commands"][0][1] == "Control_L":
            out["control"] = "kickdown"
        else:
            out["control"] = "up"
            accepted = frame(name+"-accepted")
            attempt["rank"] = check_f3(accepted, ed, True)
            attempt["remaining_s"] = read_hud(accepted.load())["remaining"]
            require(attempt["remaining_s"] and 0 < attempt["remaining_s"] <= ORDER["limit_s"],
                    "check timer")
            attempt["accepted"] = digest(folder/(name+"-accepted.png"))
        out["passes"].append(attempt)
    require(out["passes"], "no passes")
    if (folder/"start-map.png").exists():
        out["survey"] = {name: digest(folder/(name+".png"))
                         for name in ("help", "start-map", "loaded-map", "company")}
    if (folder/"focus.json").exists():
        focus = read(folder/"focus.json")
        out["focus"] = [[r["phase"], r["game_focus"], r["remaining"],
                         *relative(r, focus[0]["before"])] for r in focus]
    else:
        require(out["exit"] == 0, "unexpected process termination")
    return out


def collect(ed, labels):
    require(labels and len(set(labels)) == len(labels) and all(k.isalnum() for k in labels),
            "run ids")
    runs = {label: session(LOCAL/"lab"/(ed+"-"+label), ed) for label in labels}
    return dict(source="king.exe/xvfb-800-v1", edition=ed,
                language="en" if ed == "gog" else "ru", currency="EUR" if ed == "gog" else "USD",
                initial=dict(cash=40000, value=22000, vehicle="ZIL-133540", order=None,
                             remaining_s=0, gear="N", kmh=0),
                order=dict(ORDER, cargo="Auto Meccano" if ed == "gog" else "Автомодели",
                           destination="WindCliff" if ed == "gog" else "Горный"),
                runs=runs)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("edition", choices=LABELS)
    parser.add_argument("labels", nargs="*")
    parser.add_argument("--series", help="prefix passed to series.sh")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if args.series is not None and args.labels:
        parser.error("specify either a series or a list of labels")
    labels = [args.series+n for n in SERIES] if args.series is not None else args.labels
    evidence = collect(args.edition, labels)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes((json.dumps(evidence, ensure_ascii=False, indent=1)+"\n").encode("utf8"))
