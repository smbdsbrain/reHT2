"""Приёмка автономного импорта на пользовательском наборе. Все копии и кадры временные."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from enhanced import check, drive, ROOT

sys.path.insert(0, str(ROOT / "tools"))
import import_game as game


def authored(exe, package, work, tracer):
    manifest = json.loads((package / "set.json").read_bytes())
    check(manifest["schema"] == "reht2.set/3", "нужен набор v3")
    game.verify_package(package, manifest["id"])
    sets = work / "sets"
    target = sets / "river"
    folder = target / "objects"
    folder.mkdir(parents=True)
    manifest.pop("steam", None)  # A new author's pack has no Steam build identity.
    manifest.update(id="river", provider="compiled", version="2")
    objects = manifest["objects"]
    strings = objects["strings/mess"]
    # New UTF-8 data, no mess.txt or intermediate text file.
    content = json.dumps(dict(schema="reht2.strings/1", strings=["Порт", "Маяк", "Паром"]),
                         ensure_ascii=False).encode()
    strings.update(sha256=hashlib.sha256(content).hexdigest(), size=len(content))
    (folder / (strings["sha256"] + ".json")).write_bytes(content)
    for key, row in objects.items():
        check("." not in key and "codec" in row and "text" not in row, key)
        row.pop("sourceSize", None)
        obj = row["sha256"] + game.extension(row)
        if not (folder / obj).exists():
            shutil.copyfile(package / "objects" / obj, folder / obj)
    index = target / "set.json"
    index.write_text(json.dumps(manifest), encoding="utf8")
    cmd = [exe, "--sets", sets, "--set", "river", "--profile", work / "profile"]
    trace = work / "opens.log"
    prefix = [tracer, "-f", "-qq", "-e", "trace=%file", "-o", trace] if tracer else []
    run = subprocess.run([*prefix, *cmd, "--headless", "--ticks", "80"],
                         cwd=work, capture_output=True, timeout=180)
    check(run.returncode == 0, run.stderr[-512:])
    report = json.loads(run.stdout)
    check(report["set"] == "river@2" and report["engine"] == "enhanced" and
          report["players"] > 1 and report["ticks"] == 80, report)
    if tracer:
        old = re.compile(r'\.(res|b3d|way|raw|sch|tech|ini|fon|sft|cnf|bne|ovl|scq|rmp|tch)$|(?:^|[/\\])mess\.txt$', re.I)
        paths = re.findall(r'\bopen(?:at|at2)?\([^"]*"([^"]+)"', trace.read_text(errors="replace"))
        check(any(p.endswith(".rpk") for p in paths), "трасса не содержит ресурсов")
        check(not [p for p in paths if old.search(p)], "обращение к исходному формату")
        check(not any(str(package) in p for p in paths), "обращение к другому пакету")
    # Prove the loader used the authored strings. Fail on their schema even if the size is unchanged.
    path = folder / (strings["sha256"] + ".json")
    path.write_bytes(content.replace(b"strings/1", b"strings/9"))
    bad = subprocess.run([*cmd, "--check-set"], cwd=work, capture_output=True, timeout=60)
    check(bad.returncode and b"schema" in bad.stderr, bad.stderr[-512:])
    path.write_bytes(content)
    # A missing imported library must not fall through to a legacy reader.
    library = objects["libraries/load"]
    lib = folder / (library["sha256"] + ".rpk")
    with lib.open("r+b") as output:
        output.write(b"BAD!")
    bad = subprocess.run([*cmd, "--check-set"], cwd=work, capture_output=True, timeout=60)
    check(bad.returncode and b"invalid compiled asset" in bad.stderr, bad.stderr[-512:])
    print("OK compiled", report["players"], report["state"], "trace" if tracer else "")


def compare(exe, current, previous, edition, work):
    def capture(root, destination):
        destination.mkdir()
        state = drive(exe, root, edition, destination, "gl", destination)
        folder = destination / edition
        timeline = [line for line in (folder / "harness.log").read_bytes().splitlines()
                    if line.startswith((b"state ", b"actor "))]
        check(sum(line.startswith(b"state ") for line in timeline) == 81 and
              any(line.startswith(b"actor ") for line in timeline), "неполная запись")
        return state, timeline, {p.name: hashlib.sha256(p.read_bytes()).digest() for p in folder.glob("*.png")}
    a, left, before = capture(previous, work / "old")
    b, right, after = capture(current, work / "new")
    check(a == b and left == right, "состояние участников изменилось")
    check(before == after, [p for p in before if before[p] != after.get(p)])
    print("OK v2/v3", edition, len(before), "frames,", len(left), "records")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("sets", type=Path)
    parser.add_argument("edition", choices=["steam", "gog"])
    parser.add_argument("--strace", help="путь к strace на Linux")
    parser.add_argument("--reference", type=Path, help="каталог наборов v2 для сравнения OpenGL")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        exe = args.exe.resolve()
        root = args.sets.resolve()
        package = root / args.edition
        if args.edition == "steam" and not package.is_dir():
            builds = sorted(index.parent for index in root.glob("steam@*/set.json"))
            check(len(builds) == 1, "для сравнения нужен каталог с одной сборкой Steam")
            package = builds[0]
        authored(exe, package, Path(tmp), args.strace)
        if args.reference:
            compare(exe, root, args.reference.resolve(), args.edition, Path(tmp))
