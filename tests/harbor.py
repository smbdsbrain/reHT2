"""Сравнение двух проездов в одной сборке Enhanced с локальными наборами v3."""
import argparse
import json
import math
from pathlib import Path
import tempfile

from enhanced import DRIVE, check, drive

MANEUVER = DRIVE.split("g10 keydown")[0] + """g10 keydown Up
g48 keydown Right
g60 keyup Right
g74 keyup Up
g75 keydown Down
g85 shot driving
g130 keyup Down
g144 quit
16000 quit
"""


def capture(exe, package, folder, api, turning=False):
    folder.mkdir(parents=True)
    name = json.loads((package / "set.json").read_bytes())["id"]
    drive(exe, package.parent, name, folder, api, folder,
          commands=MANEUVER if turning else DRIVE, ticks=144 if turning else 80)
    lines = (folder / f"{name}-{api}.log").read_bytes().splitlines()
    actors = {}
    for line in lines:
        if line.startswith(b"actor "):
            # index, position hash, money, world xyz, cab xyz, up vector xyz, speed
            _, tick, index, _, _, *coords = line.split()
            actors[int(tick), int(index)] = tuple(map(float, coords))
    expected = {(int(words[1]), i) for words in map(bytes.split, lines) if words[0] == b"state"
                for i in range(int(words[3]))}
    check(actors.keys() == expected, "неполный журнал участников")
    return actors, lines, folder / name


def compare(exe, package, reference, work, api):
    straight, _, _ = capture(exe, package, work / "straight", api)
    turn, lines, scene = capture(exe, package, work / "maneuver", api, True)
    check(straight[0, 0] == turn[0, 0] and straight[47, 0] == turn[47, 0], "разный старт")
    check(straight[70, 0][-1] > 0 and math.dist(straight[0, 0][3:6], straight[70, 0][3:6]) > 1,
          "нет разгона")
    check(math.dist(straight[64, 0][3:6], turn[64, 0][3:6]) > .05, "руление не изменило траекторию")
    # The AI speed field lags the physical cab. Measure its travel over equal five-tick intervals.
    before = math.dist(turn[69, 0][3:6], turn[74, 0][3:6])
    after = math.dist(turn[125, 0][3:6], turn[130, 0][3:6])
    check(before > .4 and after < .5*before, ("торможение", before, after))
    moving = sum(math.dist(p[:3], turn[40, i][:3]) > 1 and abs(p[-1]) > 0
                 for (tick, i), p in turn.items() if tick == 80 and i > 0 and (40, i) in turn)
    check(moving > 1, "нет движения других участников")
    print("OK moving", moving, "cab distance", before, after, flush=True)
    if reference:
        _, other, original = capture(exe, reference, work / "reference", api, True)
        check(lines == other, "различаются состояние мира или траектории участников")
        for frame in ("menu.png", "start.png", "world.png", "driving.png"):
            check((scene / frame).read_bytes() != (original / frame).read_bytes(), frame)
        print("OK matched", len(lines), "state and actor records, four distinct frames")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--package", type=Path, default=Path("sets/harbor"))
    parser.add_argument("--reference", type=Path, help="например .local/sets-v3/steam")
    parser.add_argument("--api", choices=("gl", "d3d11"), default="gl")
    parser.add_argument("--out", type=Path, help="новый локальный каталог для кадров и журналов")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        compare(args.exe.resolve(), args.package.resolve(), args.reference and args.reference.resolve(),
                (args.out or Path(tmp)).resolve(), args.api)
