"""Сравнить локальные прогоны стенда с REHT2_TRACE_PLAYERS=1 без вывода координат."""
import argparse
from collections import defaultdict
import math
from pathlib import Path

FIELDS = ["money", "x", "y", "z", "cab.x", "cab.y", "cab.z", "at.x", "at.y", "at.z", "speed"]


def trace(path):
    actors, states = {}, {}
    for line in path.read_text(encoding="utf8", errors="replace").splitlines():
        if line.startswith("actor "):
            _, frame, index, road, *fields = line.split()
            values = tuple(map(float, fields))
            key = int(frame), int(index)
            if key in actors or len(values) != len(FIELDS) or not all(map(math.isfinite, values)):
                raise ValueError(f"{path.name} — некорректная запись {key}")
            actors[key] = (road, values)
        if line.startswith("state "):
            _, frame, _, players, _, rand, _, signature = line.split()
            states[int(frame)] = (int(players), rand, signature)
    expected = {(frame, i) for frame, (count, _, _) in states.items() for i in range(count)}
    if not actors or set(actors) != expected or sorted(states) != list(range(len(states))):
        raise ValueError(f"{path.name} — нет полной записи REHT2_TRACE_PLAYERS")
    return actors, states


def compare(left, right):
    a, sa = trace(left)
    b, sb = trace(right)
    if a.keys() != b.keys() or sa.keys() != sb.keys():
        raise ValueError("Разные последовательности кадров или число участников")
    print(f"Кадров {len(sa)}, пар состояний участников {len(a)}")
    for idx, label in [(1, "KingRand"), (2, "Хеш мира")]:
        different = sorted(i for i in sa if sa[i][idx] != sb[i][idx])
        print(label, "расхождений", len(different), "первое", different[0] if different else "—")
    delta = defaultdict(list)
    for key in sorted(a):
        if a[key][0] != b[key][0]:
            delta["position"].append((key, None))
        for field, x, y in zip(FIELDS, a[key][1], b[key][1]):
            if x.hex() != y.hex():
                delta[field].append((key, abs(x-y)))
    for field, rows in delta.items():
        first = rows[0][0]
        print(field, "кадр", first[0], "индекс", first[1], "число", len(rows),
              "макс. модуль разницы", max(value for _, value in rows) if field != "position" else "—")
    return bool(delta or sa != sb)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("left", type=Path)
    parser.add_argument("right", type=Path)
    options = parser.parse_args()
    raise SystemExit(int(compare(options.left, options.right)))
