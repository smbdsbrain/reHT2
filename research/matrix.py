"""Validate and explore the reHT2 scenario and object matrices, offline."""
import argparse
import csv
from collections import Counter
from dataclasses import dataclass
import os
import json
from pathlib import Path
import re
import sys
if __package__:
    from . import resource_sets
else:
    import resource_sets

ROOT = Path(__file__).resolve().parents[1] / "coverage"
PLATFORMS = ("win32", "win64", "linux64")
EDITIONS = ("gog", "steam")
MODES = ("arcade", "sim", "network")
# Scenarios from general groups which only use the isolated competition world.
NETWORK_CASES = frozenset(("REF-80", "REF-81", "REF-82", "REF-83", "INPUT-13", "HUD-41",
                           "FLOW-44", "FLOW-45", "FLOW-46"))
VERDICTS = ("open", "internal", "observed", "different", "blocked", "absent", "match")
FIELDS = "id edition mode platform verdict original actual run note".split()


def check(condition, message):
    if not condition:
        raise ValueError(message)


def table(name):
    for line in (ROOT / name).read_text("utf8").splitlines():
        if line.startswith("| ") and line.endswith(" |"):
            yield [v.strip() for v in line[1:-1].split("|")]


@dataclass(frozen=True)
class Group:
    title: str
    wave: int
    deps: list
    sources: str


@dataclass(frozen=True)
class Item:
    key: str
    group: str
    kind: str
    title: str
    action: str
    expect: str
    edge: str
    sources: str

    def modes(self):
        if self.group in ("NET", "SPORT") or self.key in NETWORK_CASES or self.key.split(".")[1:2] in (
                ["MENV"], ["MTR"], ["MTB"]):
            return ("network",)
        return ("arcade", "sim")

    def cells(self, editions=EDITIONS, platforms=PLATFORMS):
        for edition in editions:
            for mode in self.modes():
                for platform in platforms:
                    yield self.key, edition, mode, platform


def cases():
    sources = {r[0] for r in table("SOURCES.md") if r[0] != "Ключ"}
    groups, tasks, index = {}, {}, {}
    group = None
    for line in (ROOT / "CASES.md").read_text("utf8").splitlines():
        if line.startswith("## "):
            group = line[3:]
            check(re.fullmatch("[A-Z]+", group) and group not in groups, group)
        elif line.startswith("**"):
            title, wave, deps, src = line.split(" · ")
            groups[group] = Group(title.strip("*"), int(wave.split()[1]),
                                  [] if deps == "После -" else deps.split()[1:],
                                  src.split(" ", 1)[1])
        elif line.startswith("| ["):
            code, title, wave, count, deps = [x.strip() for x in line[1:-1].split("|")]
            name = code.split("]")[0][1:]
            check(name not in index and code == f"[{name}](#{name.lower()})", code)
            index[name] = (title, int(wave), int(count), deps)
        elif line.startswith("| ") and group and not line.startswith("| ID "):
            key, label, action, expect, edge, extra = [x.strip() for x in line[1:-1].split("|")]
            check(re.fullmatch(group+r"-\d{2,}", key) and key not in tasks, key)
            src = groups[group].sources + ("" if extra == "—" else " " + extra)
            check(all([label, action, expect, edge, src]) and set(src.split()) <= sources,
                  (key, set(src.split()) - sources))
            tasks[key] = Item(key, group, "CASE", label, action, expect, edge,
                              " ".join(dict.fromkeys(src.split())))
    check(groups.keys() == index.keys(), "missing group in index")
    totals = Counter(t.group for t in tasks.values())
    seen = set()
    for key, g in groups.items():
        check(index[key] == (g.title, g.wave, totals[key], " ".join(g.deps) or "—"), key)
        for dep in g.deps:
            check(dep in seen and groups[dep].wave <= g.wave, (key, dep))
        seen.add(key)
    types = {}
    for kind, group, label, action, expect, edge, src in table("TYPES.md"):
        if kind == "Префикс":
            continue
        check(group in groups and set(src.split()) <= sources and kind not in types, kind)
        types[kind] = (group, label, action, expect, edge, src)
    return groups, tasks, types


def wheel_mounts(data, node, previous):
    roots = Counter(row[0] for row in data["b3d"]["COMMON.TRUCKS"]["roots"] if row[1] == 24)
    result = []
    for j in range(8):
        names = [f"{node}{kind}{j}Space" for kind in ("Wheel", "AddWheel")]
        hits = [name for name in names if roots[name]]
        if hits:
            check(len(hits) == 1 and roots[hits[0]] == 1 and len(result) == j, (node, j))
            result.append((hits[0], hits[0] == names[0]))
    count = sum(real for _, real in result)
    check(count in (2, 4, 6) and previous <= len(result)
          and all(real == (j < count) for j, (_, real) in enumerate(result)), (node, "wheel layout"))
    return result, count


def objects(data):
    check(data["schema"] == 1, "inventory schema")
    for scene, file in data["b3d"].items():
        kind = {"COMMON.TRUCKS": "TRUCK", "COMMON.CABINES": "CAB",
                "COMMON.COMMON": "SHARED"}.get(scene, "MAP3")
        start = 0
        for i, (name, tag, count) in enumerate(file["roots"]):
            check(count > 0, (scene, i))
            yield kind, f"{scene}.{i:04}", (
                f"{name or '∅'} · тип {tag} · узлы {start}…{start+count-1} ({count})")
            start += count
        check(start == sum(file["kinds"].values()), scene)
        for i in range(file["materials"]):
            yield "MAT", f"{scene}.{i:04}", f"{scene} · материал {i}"
    stores = {}
    for scene, rooms in data["way"].items():
        for i, (name, segments, nodes) in enumerate(rooms):
            room = f"{scene}.{i:03}"
            yield "ROOM", room, f"{name} · RSEG {segments} · RNOD {len(nodes)}"
            for j in range(segments):
                yield "SEG", f"{room}.{j:03}", f"{name} · RSEG {j}"
            for j, node in enumerate(nodes):
                yield "NODE", f"{room}.{j:03}", f"{node} · {name}"
                if scene.startswith("ENV.") and re.fullmatch(r"node_store_\d{4}", node):
                    code = node[-4:-2]
                    check(stores.setdefault(code, name) == name, (node, name))
    for a in sorted(stores):
        for b in sorted(stores):
            if a != b:
                yield "PAIR", f"{a}.{b}", f"{a} {stores[a]} → {b} {stores[b]}"
    for path, equal in data["packs"]:
        yield "PACK", path.upper().replace("/", "."), path + (
            " · одинаковые байты" if equal else " · различия GOG / Steam")
    roots = data["b3d"]["COMMON.TRUCKS"]["roots"]
    for i, (node, name, category, booth, prefix, modules, wheels) in enumerate(data["tech"]):
        matches = [f"TRUCK.COMMON.TRUCKS.{j:04}" for j, r in enumerate(roots) if r[0] == node]
        check(len(matches) == 1, node)
        mounts, count = wheel_mounts(data, node, wheels)
        yield "TECH", f"{i:02}", (
            f"{node} · {name} · {matches[0]} · {booth} · {prefix} · "
            f"категория KB? {category} · модулей {modules} · опор {count} · дополнительных {len(mounts)-count}")
        for j in range(modules):
            yield "MODULE", f"{i:02}.{j:02}", f"{node} · MODULE {j}"
        for j, (key, real) in enumerate(mounts):
            yield "WHEEL", f"{i:02}.{j:02}", key + (" · опора" if real else " · дополнительное колесо")
    # Catalog entries include paint variants. Physical linkage depends on TECH
    # chassis, including the platform that has no EVehicles entry.
    variants = data["kb"]["evehicles"]
    for i, (front, role, _) in enumerate(variants):
        if role == "tractor":
            for j, (rear, kind, _) in enumerate(variants):
                if kind == "semitrailer":
                    yield "LINK", f"{i:03}.{j:03}", front + " + " + rear
    for i in range(26,39):
        for j in range(39,43):
            yield "RIG", f"{i:02}.{j:02}", data["tech"][i][1] + " + " + data["tech"][j][1]
    for gate in (1101,1201,1301,1401):
        for buyer,station in enumerate([*range(21,34),35],15):
            yield "BULK", f"{gate}.{buyer}", f"Нефтебаза {gate} → АЗС № {station}"
    pairs = json.loads((ROOT / "pairs.json").read_text("utf8"))
    cargo = data["kb"]["cargo"]
    check(pairs == sorted(pairs) and pairs, "unsorted pairs")
    for slot, i, j in pairs:
        check(0 <= slot < 26 and 0 <= i < j < len(cargo), ("pair", slot, i, j))
        label = f"{data['tech'][slot][1]} · {cargo[i][0]} + {cargo[j][0]}"
        yield "DUO", f"{slot:02}.{i:03}.{j:03}", label
    kinds = {"evehicles": "VAR", "dealers": "SELL", "cargo": "GOOD", "upgrades": "OPT",
             "messages": "MSG", "roles": "NPC", "weather": "WX", "grip": "GRIP"}
    check(data["kb"].keys() == kinds.keys(), "KB categories")
    for key, rows in data["kb"].items():
        for i, row in enumerate(rows):
            suffix = row[0] if key != "roles" else f"{row[0]}.{i:02}"
            if key == "grip":
                suffix += f".{row[1]:02}"
            label = " · ".join(", ".join(v) if isinstance(v, list) else str(v) for v in row)
            yield kinds[key], suffix.upper(), label


def reference_tables(data):
    """Emit derived, reviewable tables without local paths or proprietary payloads."""
    fleet = [
        "# Сопоставление активных слотов с корнями моделей",
        "",
        "[Матрица](README.md) · [Проверки автопарка](CASES.md#fleet) · [Проверки объектов](TYPES.md)",
        "",
        "Таблица пересчитывается из inventory.json. Номера отсчитываются от нуля. "
        "Слот 00 открывается по TECH.00. Для корня с номером N ключом будет "
        "TRUCK.COMMON.TRUCKS.N или CAB.COMMON.CABINES.N с четырьмя цифрами. "
        "Первые два столбца получены из TECH. Связь с корнем TRUCKS проверена по точному "
        "имени. Опоры Wheel и дополнительные AddWheel определены по именам корней типа 24 "
        "и сверены [на стенде](WHEELS.md). Для Booth взято поле "
        "cockpit_space_name, для Cab проверено совпадение prefix_cab с суффиксом CabSpace. "
        "Знак ∅ означает отсутствие точного совпадения. М и К дают длины списков модулей и "
        "колёс рига. Они не определяют число реальных осей или опор.",
        "",
        "| Слот | Узел | TRUCKS | Booth в TRUCKS | Cab в CABINES | М | К из KB | Опоры | AddWheel | Категория KB под вопросом |",
        "|---|---|---|---|---|---:|---:|---:|---:|---|",
    ]

    def indices(file, name):
        roots = data["b3d"]["COMMON."+file]["roots"]
        return ", ".join(f"{i:04}" for i, row in enumerate(roots) if row[0] == name) or "∅"

    for i, (node, _, category, booth, prefix, modules, wheels) in enumerate(data["tech"]):
        mounts, count = wheel_mounts(data, node, wheels)
        fleet.append(f"| {i:02} | {node} | {indices('TRUCKS', node)} | "
                     f"{booth} → {indices('TRUCKS', booth)} | "
                     f"{prefix} → {indices('CABINES', prefix+'CabSpace')} | "
                     f"{modules} | {wheels} | {count} | {len(mounts)-count} | {category} |")
    fleet.extend(["", "При нескольких кандидатах проверить все экземпляры, их тип и родителя. "
                  "Нельзя разрешать неоднозначную связь выбором первого имени. "
                  "Классификацию KB нельзя напрямую переносить в симуляцию. "
                  "См. [разбор расхождений](../docs/LOGIC.md#fleet)."])

    atlas = [
        "# Сцены, узлы и точки взаимодействия",
        "",
        "[Матрица](README.md) · [Проверки мира](CASES.md#world) · [Типы задач](TYPES.md)",
        "",
        "Строки построены по inventory.json. Для детализации используйте код сцены в поиске, "
        "например ENV.DR. «Узлы» включает корни и всех потомков B3D. "
        "В столбце складов стоят суффиксы node_store по группам. "
        "Три последних счётчика считают имена с префиксами pos_hidden, pos_parking, polamb "
        "без учёта регистра. Функция каждой точки требует проверки. Прочерк в колонках WAY "
        "означает отсутствие парного файла.",
        "",
        "| Сцена | Корни | Узлы | Материалы | Комнаты | RSEG | RNOD | Группы складов | Скрытые | Парковки | Засады |",
        "|---|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|",
    ]
    for scene, file in data["b3d"].items():
        fields = [scene, len(file["roots"]), sum(file["kinds"].values()), file["materials"]]
        rooms = data["way"].get(scene, [])
        if rooms:
            names = [name.lower() for _, _, nodes in rooms for name in nodes]
            stores = sorted({n[-4:-2] for n in names if n.startswith("node_store_")})
            fields.extend([len(rooms), sum(r[1] for r in rooms), len(names), ", ".join(stores) or "—"])
            fields.extend(sum(n.startswith(p) for n in names)
                          for p in ("pos_hidden", "pos_parking", "polamb"))
        else:
            fields.extend(["—"]*7)
        atlas.append("| " + " | ".join(map(str, fields)) + " |")
    atlas.extend(["", "## Группы складов в ENV", "",
                  "| Группа | Комната | Карточка комнаты | Суффиксы точек |",
                  "|---|---|---|---|"])
    rows = []
    for scene, rooms in data["way"].items():
        for i, (name, _, nodes) in enumerate(rooms):
            stores = [n[-4:] for n in nodes if n.startswith("node_store_")]
            if scene.startswith("ENV.") and stores:
                rows.append(f"| {stores[0][:2]} | {name} | ROOM.{scene}.{i:03} | {', '.join(stores)} |")
    atlas.extend(sorted(rows))
    return {"FLEET.md": "\n".join(fleet) + "\n", "ATLAS.md": "\n".join(atlas) + "\n"}


def catalogue():
    groups, tasks, types = cases()
    data = json.loads((ROOT / "inventory.json").read_text("utf8"))
    for kind, suffix, title in objects(data):
        key = kind + "." + suffix
        check(re.fullmatch("[A-Z0-9_.-]+", key) and key not in tasks, key)
        group, _, action, expect, edge, src = types[kind]
        tasks[key] = Item(key, group, kind, title, action, expect, edge, src)
    check({t.kind for t in tasks.values()} == set(types) | {"CASE"}, "unused type")
    return groups, tasks, types


def results(tasks, path, *, editions=EDITIONS, platforms=PLATFORMS):
    out = {}
    reports = set()
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = csv.DictReader(stream, delimiter="\t")
        check(rows.fieldnames == FIELDS, "results columns")
        for r in rows:
            check(None not in r and all(s and s.strip() == s for s in r.values()), rows.line_num)
            cell = tuple(r[k] for k in FIELDS[:4])
            key, verdict = r["id"], r["verdict"]
            check(key in tasks and cell in tasks[key].cells(editions, platforms) and cell not in out, cell)
            check(verdict in VERDICTS[1:] and r["run"] != "-" and r["note"] != "-", cell)
            for column, needed in [("original", ("observed", "match", "different", "absent")),
                                   ("actual", ("internal", "match", "different", "absent"))]:
                name = r[column]
                check(name != "-" or verdict not in needed, (cell, column))
                if name != "-" and name not in reports:
                    check(re.fullmatch(r"evidence/[A-Za-z0-9_-]+\.(md|json)", name), name)
                    report = path.parent / name
                    check(report.is_file() and report.stat().st_size > 0, report)
                    reports.add(name)
            if verdict in ("match", "different", "absent"):
                check(r["original"].lower() != r["actual"].lower(), cell)
                check((path.parent / r["original"]).read_bytes() !=
                      (path.parent / r["actual"]).read_bytes(), "same evidence")
            out[cell] = r
    return out


def select(tasks, query):
    needle = query.casefold()
    return [t for t in tasks.values() if not needle or
            needle in " ".join(vars(t).values()).casefold()]


def summary(item, records):
    cells = list(item.cells())
    counts = Counter(records[c]["verdict"] for c in cells if c in records)
    counts["open"] = len(cells) - sum(counts.values())
    return counts


def export(path, items, records, expanded):
    path.parent.mkdir(parents=True, exist_ok=True)
    predictions = expectations()
    with path.open("w", encoding="utf-8-sig", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(["id", "group", "type", "title", "action", "expect", "edge",
                         "sources", "prediction", *(FIELDS[1:] if expanded else VERDICTS)])
        for item in items:
            head = list(vars(item).values()) + [predictions.get(item.key, "")]
            if expanded:
                for cell in item.cells():
                    r = records.get(cell)
                    tail = [r[f] for f in FIELDS[4:]] if r else ["open"] + ["-"]*4
                    writer.writerow(head + list(cell[1:]) + tail)
            else:
                counts = summary(item, records)
                writer.writerow(head + [counts[v] for v in VERDICTS])


def expectations(tasks=None):
    predictions = {}
    sources = {r[0] for r in table("SOURCES.md")}
    for keys, src, text in table("EXPECTATIONS.md"):
        if keys == "ID":
            continue
        check(text and src and set(src.split()) <= sources, src)
        for key in keys.split():
            check(key not in predictions, ("duplicate prediction", key))
            if tasks is not None:
                check(key in tasks and set(src.split()) <= set(tasks[key].sources.split()),
                      ("missing case source", key, src))
            predictions[key] = text + " (" + src + ")"
    return predictions


def baseline(tasks, types):
    links = {}
    for keys, source, text in table("BASELINE.md"):
        if keys == "ID":
            continue
        for key in keys.split():
            check(key not in links and (key in tasks or
                  (key.endswith(".*") and key[:-2] in types)), key)
            links[key] = source.split("]")[0][1:] + " · " + text
    return links


def dashboard(path, groups, tasks, types, records):
    data = {"groups": {k: vars(v) for k, v in groups.items()}, "types": types,
            "editions": EDITIONS, "platforms": PLATFORMS, "modes": MODES,
            "resources": resource_sets.matrix(),
            "baseline": baseline(tasks, types),
            "predictions": expectations(),
            "sources": {key: (re.sub(r"\[([^]]+)\]\([^)]+\)", r"\1", where)
                              .replace("`", "") + " · " + scope)
                        for key, where, scope in table("SOURCES.md")},
            "verdicts": VERDICTS, "records": list(records.values()),
            "rows": [[t.key, t.group, t.kind, t.title, t.modes()] +
                     ([t.action, t.expect, t.edge, t.sources] if t.kind == "CASE" else [])
                     for t in tasks.values()]}
    template = (ROOT / "dashboard.html.in").read_text("utf8")
    payload = json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    check(template.count("@@DATA@@") == 1, "template")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(template.replace("@@DATA@@", payload).encode("utf8"))


def subtree(rows, root):
    """Keep global ordinals from the scene walk, even with repeated names."""
    nth = -1
    parents = []
    for ordinal, (depth, name, tag, offset) in enumerate(rows):
        if depth == 0:
            nth += 1
        if nth > root:
            break
        if nth == root:
            check(0 <= depth <= len(parents), (ordinal, depth))
            del parents[depth:]
            yield ordinal, (parents[-1] if parents else "-"), depth, tag, offset, name
            parents.append(ordinal)


def show_tree(item, installation):
    from coverage_inventory import b3d, index
    check(item.kind in ("MAP3", "SHARED", "CAB", "TRUCK"), "expected a B3D root")
    _, folder, scene, number = item.key.split(".")
    files = index(installation)
    records, _ = b3d(files[f"{folder}/{scene}.b3d".lower()])
    roots = json.loads((ROOT / "inventory.json").read_text("utf8"))["b3d"]
    expected = roots[folder+"."+scene]["roots"]
    tree = list(subtree(records, int(number)))
    check(tree and tree[0][0] == sum(s for _, _, s in expected[:int(number)])
          and [tree[0][-1], tree[0][3], len(tree)] == expected[int(number)],
          "tree differs from index, verify inventory")
    print("ordinal\tparent\tdepth\ttype\tbyte_offset\tname")
    for row in tree:
        print(*row, sep="\t")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--results", type=Path, default=ROOT / "results.tsv")
    parser.add_argument("--tables", action="store_true", help="update FLEET.md and ATLAS.md")
    parser.add_argument("--tree", metavar="ROOT_ID", help="walk one local B3D subtree as TSV")
    parser.add_argument("--installation", choices=EDITIONS, default="gog", help="input for --tree")
    parser.add_argument("--archive", action="store_true", help="Show the historical scenario catalogue")
    parser.add_argument("--html", type=Path, help="complete offline dashboard")
    parser.add_argument("--export", type=Path, help="UTF-8 TSV for the current selection")
    parser.add_argument("--cells", action="store_true", help="expand all axes in TSV")
    parser.add_argument("--sets", action="store_true", help="show resource set, format, behavior and host observations")
    parser.add_argument("--query", default="", help="substring search")
    parser.add_argument("--group", help="group code")
    parser.add_argument("--kind", help="CASE or object prefix")
    parser.add_argument("--limit", type=int, default=15)
    args = parser.parse_args()
    historical = (args.archive or args.query or args.group or args.kind or args.tables or args.tree
                  or args.export or args.cells or args.results != ROOT / "results.tsv")
    if not historical:
        current = resource_sets.current()
        if args.sets:
            print(json.dumps(current, ensure_ascii=False, indent=2))
        else:
            for row in current["sets"]:
                print(row["id"], "·", row["title"])
                for key, run in row["runs"].items():
                    print("   ", current["hosts"][key], run["values"], ", ".join(run["outputs"]))
        if args.html:
            sys.path.insert(0, str(ROOT.parent / "tools"))
            import build_site
            build_site.standalone(args.html)
        return
    resources = resource_sets.matrix()
    if args.sets:
        print(json.dumps(resources, ensure_ascii=False, indent=2))
        return
    groups, tasks, types = catalogue()
    baseline(tasks, types)
    expectations(tasks)
    records = results(tasks, args.results)
    if args.tree:
        env = "HT2_" + args.installation.upper()
        if not os.getenv(env) or not Path(os.environ[env]).is_dir():
            parser.error(env + " must point to a local directory")
        show_tree(tasks[args.tree], Path(os.environ[env]))
        return
    if args.tables:
        for name, body in reference_tables(json.loads((ROOT / "inventory.json").read_text("utf8"))).items():
            (ROOT / name).write_bytes(body.encode("utf8"))
    items = [t for t in select(tasks, args.query) if
             (not args.group or t.group == args.group) and (not args.kind or t.kind == args.kind)]
    if not items:
        parser.error("empty selection")
    by_kind = Counter(t.kind for t in items)
    cells = sum(len(t.modes()) for t in items) * len(PLATFORMS) * len(EDITIONS)
    chosen = {t.key for t in items}
    counts = Counter(r["verdict"] for cell, r in records.items() if cell[0] in chosen)
    counts["open"] = cells - sum(counts.values())
    print(len({t.group for t in items}), "groups,", len(items), "tasks,", cells, "cells")
    print(" ".join(f"{k}={v}" for k, v in by_kind.items()))
    print(" ".join(f"{k}={counts[k]}" for k in VERDICTS))
    if args.query or args.group or args.kind:
        for t in items[:args.limit]:
            print(t.key, t.title, "|", t.action, "|", t.expect, "|", t.edge, "|", t.sources)
            if t.key in predictions:
                print("   ", predictions[t.key])
    if args.export:
        export(args.export, items, records, args.cells)
    if args.html:
        dashboard(args.html, groups, tasks, types, records)


if __name__ == "__main__":
    # Windows pipes can default to a code page without arrows or the empty set.
    for channel in (sys.stdout, sys.stderr):
        if not channel.isatty():
            channel.reconfigure(encoding="utf-8")
    try:
        main()
    except (ValueError, KeyError, OSError) as exc:
        sys.exit(f"matrix: {exc}")
