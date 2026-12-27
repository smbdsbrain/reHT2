"""Build the portable reHT2 board. Inputs stay in coverage, only the public view is exported."""
import argparse
import base64
from collections import Counter
import csv
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "research"))
import matrix  # noqa: E402

SITE = ROOT / "site"
DATA = ROOT / "coverage"
# Keep paths, local observations and raw reports out of the web artifact.
FILES = ("style.css", "board.js", "badge.svg", "assets/pass.webp",
         "assets/latin.woff2", "assets/cyrillic.woff2", "assets/OFL.txt")
STATUS = ("match", "different", "untested", "missing")
EDITIONS = ("steam", "gog", "cd")


def read(path, header):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = csv.reader(stream, delimiter="\t", strict=True)
        matrix.check(next(rows, []) == header.split(), f"columns in {path}")
        for cells in rows:
            matrix.check(len(cells) == len(header.split()) and all(x and x.strip() == x for x in cells),
                         (path, rows.line_num))
            yield cells


def state(verdicts, pending=False):
    # The unit of the bar is a scenario, not the number of host machines.
    # An observed mismatch has priority, including when another mode passed.
    if "different" in verdicts:
        return 1
    if "match" in verdicts:
        return 0
    return 3 if pending else 2


def project(item, records, pending=False):
    flags, details = "", []
    cells = list(item.cells())
    for edition in EDITIONS:
        by_result = {}
        for cell in cells:
            if cell[1] != edition or cell not in records:
                continue
            row = records[cell]
            by_result.setdefault((row["verdict"], cell[2]), []).append(cell[3])
        verdicts = {v for v, _ in by_result}
        matrix.check(not pending or not verdicts.intersection(("internal", "match", "different")),
                     f"Update pending for {item.key}")
        flags += str(state(verdicts, pending))
        if item.kind == "CASE":
            details.append([[v, mode, hosts] for (v, mode), hosts in by_result.items()])
    return flags, details


def normal(label):
    label = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", label).replace(chr(96), "")
    return " ".join(label.split())


def vehicle(value):
    names = {"ZIL": "ЗИЛ", "KAMAZ": "КамАЗ", "VOLGA": "Волга", "GAZEL": "ГАЗель",
             "OKA": "Ока", "VAN": "фургон", "BUS": "автобус", "LORRY": "грузовик",
             "SEMITANK": "цистерна", "SEMITRAILER": "полуприцеп", "PLATFORM": "платформа",
             "POLICE": "полиция", "TRACTOR": "тягач", "MODULE": "модульный",
             "BMW": "BMW", "DAF": "DAF", "GREEN": "зелёный", "WHITE": "белый",
             "VIOLET": "фиолетовый", "RED": "красный", "GRAY": "серый", "BLACK": "чёрный",
             "PINK": "розовый", "BROWN": "коричневый", "BLUE": "синий"}
    parts = re.sub(r"(?<=[A-Z]{2})([0-9]+)$", r"_\1", value).split("_")
    return " ".join(names.get(s, s.capitalize()) for s in parts)


def object_title(item, names, kinds):
    key, t = item.key, item.kind
    if key in names:
        return names[key]
    p = key.split(".")[1:]
    label = kinds[t][0]
    raw = normal(item.title).split(" · ")
    if t in ("LINK", "RIG", "SELL", "VAR"):
        return " + ".join(map(vehicle, raw[0].split(" + ")))
    if t == "DUO":
        goods = [names["GOOD." + good].split(" · ")[0] for good in raw[1].split(" + ")]
        return vehicle(raw[0]) + " · " + " и ".join(goods)
    if t == "NPC":
        return {"POLICE": "Полицейский", "MAFIA": "Мафия", "TRUCKER": "Дальнобойщик"}[p[0]] + " № " + p[1]
    if t in ("WHEEL", "MODULE"):
        return names["TECH." + p[0]] + " · " + label.lower() + " № " + p[1]
    if t == "PAIR":
        return f"Склад № {p[0]} → склад № {p[1]}"
    if t in ("PACK", "BULK"):
        return raw[0]
    if t == "WX":
        return "Погода № " + p[0].removeprefix("WEATHER")
    if t == "GRIP":
        return "Шины и влажность № " + p[0][3:] + " · покрытие № " + p[1]
    area = {"COMMON": "Общий набор", "TRUCKS": "Машины", "CABINES": "Кабины"}.get(p[1], p[1])
    if p[0] != "COMMON":
        area = {"ENV": "Карта", "MTB": "MTB", "MTR": "MTR", "MENV": "MENV"}.get(p[0], p[0]) + " " + area
    return area + " · " + label.lower() + " № " + " / ".join(p[2:])


def outcome_notes(records, verdict, source, required=False):
    runs = {}
    for (key, ed, _, _), row in records.items():
        if row["verdict"] == verdict:
            runs.setdefault((key, ed), set()).add(row["run"])
    notes = {}
    for key, ed, sources, summary in read(DATA / source, "id edition runs summary"):
        pair = key, ed
        matrix.check(pair not in notes and runs.get(pair) == set(sources.split(",")), pair)
        notes[pair] = summary
    if required:
        matrix.check(set(notes) == set(runs), f"missing descriptions: {set(runs) - set(notes)}")
    return notes


def archive_data():
    groups, tasks, types = matrix.catalogue()
    records = matrix.results(tasks, DATA / "results.tsv")
    notes = outcome_notes(records, "match", "confirmed.tsv")
    notes.update(outcome_notes(records, "different", "differences.tsv", required=True))
    kinds, names = {}, {}
    for key, *parts in read(SITE / "objects.tsv", "kind label action compare control"):
        matrix.check(key not in kinds, key)
        kinds[key] = parts
    matrix.check(set(types) == set(kinds), "stale object instructions")
    for key, title in read(SITE / "names.tsv", "id title"):
        matrix.check(key in tasks and key not in names, key)
        names[key] = title
    matrix.check(set(names) == {i.key for i in tasks.values() if i.kind in ("GOOD", "OPT", "MSG", "TECH")},
                 "stale object names")
    sections = {}
    for key, label, icon in read(SITE / "sections.tsv", "key section icon"):
        matrix.check(key not in sections and re.fullmatch("[a-z]+", icon), key)
        sections[key] = [label, icon]
    matrix.check(set(sections) == set(groups), "sections and matrix differ")
    scenarios, objects, seen = [], [], set()
    for key, category, title, summary, action, compare, control, pending in read(
            DATA / "scenarios.tsv", "id category title summary action compare control pending"):
        matrix.check(key in tasks and tasks[key].kind == "CASE" and key not in seen and
                     category in sections and pending in ("0", "1"), key)
        flags, detail = project(tasks[key], records, pending == "1")
        scenarios.append([key, category, title, summary, flags, action, compare, control, detail,
                          [notes.get((key, ed)) for ed in EDITIONS]])
        seen.add(key)
    matrix.check(seen == {i.key for i in tasks.values() if i.kind == "CASE"}, "stale scenarios.tsv")
    for item in tasks.values():
        if item.kind == "CASE":
            continue
        flags, _ = project(item, records)
        objects.append([item.key, item.group, object_title(item, names, kinds), item.kind, flags])
    # Put recognisable vehicles and routes ahead of low-level scene objects.
    order = "TECH VAR PAIR ROOM RIG WHEEL TRUCK CAB WX BULK OPT NPC GOOD".split()
    objects.sort(key=lambda i: order.index(i[3]) if i[3] in order else len(order))
    for n, edition in enumerate(EDITIONS):
        totals = Counter(STATUS[int(row[4][n])] for row in scenarios)
        print(edition, {k: totals[k] for k in STATUS})
    return dict(sections=sections, cases=scenarios, objects=objects, kinds=kinds,
                resources=matrix.resource_sets.matrix())


def public_data():
    # Keep one source for the instructions, verdict precedence and per-edition evidence.
    groups, tasks, _ = matrix.catalogue()
    records = matrix.results(tasks, DATA / "results.tsv")
    notes = outcome_notes(records, "match", "confirmed.tsv")
    notes.update(outcome_notes(records, "different", "differences.tsv", required=True))
    sections = {key: [label, icon] for key, label, icon in read(SITE / "sections.tsv", "key section icon")}
    rows = {r[0]: r for r in read(DATA / "scenarios.tsv", "id category title summary action compare control pending")}
    keys = [key for key, in read(SITE / "key_checks.tsv", "id")]
    matrix.check(100 <= len(keys) <= 250 and len(keys) == len(set(keys)), "key scenario count or duplicates")
    cases = []
    for key in keys:
        matrix.check(key in rows and key in tasks and tasks[key].kind == "CASE", key)
        _, category, title, summary, action, compare, control, pending = rows[key]
        matrix.check(category in groups and category in sections and pending == "0", key)
        flags, detail = project(tasks[key], records)
        matrix.check(any(v in {"internal", "match", "different"} for group in detail for v, _, _ in group),
                     f"no reproducible result for {key}")
        cases.append([key, category, title, summary, flags, action, compare, control, detail,
                      [notes.get((key, ed)) for ed in EDITIONS]])
    return dict(matrix.resource_sets.current(), cases=cases, sections=sections)


def board_script(archive=False):
    shared = (SITE / "archive.js").read_text(encoding="utf8")
    if archive:
        return shared
    return shared + "\n;(() => {\n" + (SITE / "board.js").read_text(encoding="utf8") + "\n})();"


def page(data, archive=False):
    template = (SITE / ("archive.html" if archive else "index.html")).read_text(encoding="utf8")
    matrix.check(template.count("@@BOARD@@") == 1, "board placeholder")
    payload = json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    return template.replace("@@BOARD@@", payload)


def standalone(dest):
    html = page(public_data())
    css = (SITE / "style.css").read_text(encoding="utf8")
    script = board_script()
    html = html.replace('<link rel="stylesheet" href="style.css">', "<style>"+css+"</style>")
    html = html.replace('<script defer src="board.js"></script>', "")
    html = html.replace("</body>", "<script>"+script+"</script></body>")
    formats = {".svg": "image/svg+xml", ".webp": "image/webp", ".woff2": "font/woff2"}
    for asset in FILES:
        if mime := formats.get(Path(asset).suffix):
            encoded = base64.b64encode((SITE / asset).read_bytes()).decode()
            html = html.replace(asset, "data:"+mime+";base64,"+encoded)
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(html.encode("utf8"))


def build(out, archive=False):
    data = archive_data() if archive else public_data()
    html = page(data, archive)
    out.mkdir(exist_ok=True, parents=True)
    allowed = {*FILES, "index.html"}
    for existing in out.rglob("*"):
        matrix.check(not existing.is_symlink() and (existing.is_dir() or
                     existing.relative_to(out).as_posix() in allowed), f"unexpected output: {existing}")
    for name in FILES:
        src = SITE / ("archive.js" if archive and name == "board.js" else name)
        dest = out / name
        matrix.check(src.resolve() == src and src.is_file(), name)
        dest.parent.mkdir(exist_ok=True)
        dest.write_bytes(board_script(archive).encode("utf8") if name == "board.js" else src.read_bytes())
    (out / "index.html").write_bytes(html.encode("utf8"))
    summary = (f"{len(data['cases'])} scenarios, {len(data['objects'])} objects" if archive
               else f"{len(data['cases'])} key scenarios, {len(data['sets'])} sets, {sum(len(s['runs']) for s in data['sets'])} observations")
    print(f"{summary} -> {out / 'index.html'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", action="store_true", help="Build the historical board with all IDs")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--check", action="store_true", help="Validate the input tables without writing files")
    args = parser.parse_args()
    if args.check:
        public_data()
        archive_data()
    else:
        build(args.out or ROOT / ".local" / ("archive" if args.archive else "pages"), args.archive)
