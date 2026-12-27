"""Короткие проверки подключаемых наборов. Никаких путей и файлов установки в журнале."""
import argparse
import json
from pathlib import Path
import runpy
import subprocess

ROOT = Path(__file__).resolve().parents[1]
HOSTS = {"win32": "Windows x86", "win64": "Windows x64", "linux64": "Linux x64",
         "armhf": "Linux ARMv7 · QEMU", "arm64": "Linux ARM64 · QEMU"}
LABELS = {"harbor": "Северный порт", "harbor+parcel": "Северный порт + Parcel",
          "island": "Island · тест автора набора", "steam": "Steam", "gog": "GOG", "cd": "CD 8.0"}
IMPORTED = ("steam", "gog", "cd")
RUN = "sets-v1"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def platform(program):
    # Read the target ABI from the executable, independently of the Python host.
    with program.open("rb") as stream:
        head = stream.read(64)
        if head[:2] == b"MZ":
            stream.seek(int.from_bytes(head[60:64], "little"))
            tag = stream.read(6)
            require(tag[:4] == b"PE\0\0", "invalid PE")
            return {0x14C: "win32", 0x8664: "win64"}[int.from_bytes(tag[4:], "little")]
        require(head[:4] == b"\x7fELF" and head[5] == 1, "expected little-endian ELF")
        return {(2, 62): "linux64", (1, 40): "armhf", (2, 183): "arm64"}[
            (head[4], int.from_bytes(head[18:20], "little"))]


def measure(program, root, originals, runner):
    host = platform(program)
    require((host in ("armhf", "arm64")) == bool(runner), "specify QEMU for ARM evidence")
    runs = list(runpy.run_path(str(ROOT / "tests/sets_trip.py"))["verify"](program, root, runner))
    if originals:
        for edition in IMPORTED:
            cmd = [*runner, program, "--sets", originals, "--set", edition, "--headless", "--world",
                   "--ticks", "80", "--mix", "--visual-report"]
            runs.append(json.loads(subprocess.check_output(cmd, timeout=90)))
    samples = {}
    for run in runs:
        info = run["resources"]
        key = "+".join([info["id"], *(s.split("@")[0] for s in info["overlays"])])
        require(run["speed"] > 0 and run["contacts"] == 4 and run["visual"]["body_faces"] > 0, key)
        row = dict(version=info["version"], overlays=info["overlays"], fingerprint=info["fingerprint"],
                   ticks=run["ticks"], wheels=run["visual"]["wheels"], faces=run["visual"]["body_faces"])
        if key in IMPORTED:
            require(run["audio"] == "mix" and run["world"]["room"] and run["frames"] > 0, key)
            row["speed_mm_s"] = round(run["speed"]*1000)
        else:
            job = run["job"]
            require(job["phase"] == "paid" and run["crossings"] == 1 and
                    job["credit_micro"] == job["balance_micro"] - job["opening_micro"] > 0, key)
            row.update(kg=job["received"], credit_micro=job["credit_micro"], balance_micro=job["balance_micro"])
        samples[key] = row
    report = dict(run=RUN, platform=host, samples=samples)
    validate(report)
    return report


def validate(report):
    host, samples = report["platform"], report["samples"]
    require(report["run"] == RUN and host in HOSTS, "set report header")
    require(set(samples) in (set(LABELS), set(LABELS).difference(IMPORTED)), "incomplete resource run")
    for key, row in samples.items():
        require(len(row["fingerprint"]) == 16 and int(row["fingerprint"], 16) > 0, key)
        require(row["overlays"] == (["parcel@1"] if key == "harbor+parcel" else []), key)
        require(row["version"] == ("1" if key in IMPORTED else "2.0" if key == "island" else "1.0"), key)
        require(row["faces"] > 0 and row["wheels"] > 0, key)
        if key in IMPORTED:
            require(row["ticks"] == 80 and row["speed_mm_s"] > 0, key)
        else:
            require(row["kg"] == (850 if key == "harbor+parcel" else 204), key)
            opening = 3400 if key == "island" else 3000
            require(row["ticks"] > 700 and row["balance_micro"] == opening*10**6 + row["credit_micro"]
                    and row["credit_micro"] > 0, key)


def validate_current(report):
    """Keep the archived route and the compiled world in separate series."""
    host, api, samples = report["platform"], report["api"], report["samples"]
    require(set(report) == {"platform", "schema", "api", "samples"} and report["schema"] in (2, 3), "schema")
    require(host in HOSTS and api in ("headless", "d3d11", "gl"), "platform or API")
    require(api != "d3d11" or host.startswith("win"), api)
    demos = {"harbor": (204, 239174780), "harbor+parcel": (850, 622055401)}
    if report["schema"] == 2:
        require(demos.keys() <= samples.keys() <= {*demos, *IMPORTED}, "incomplete sets")
        require(api == "headless" or len(samples) > 2, "missing window")
    else:
        demos = {}
        require({"harbor", "steam", "gog"} <= samples.keys() <= {"harbor", *IMPORTED}, "incomplete v3 sets")
    for key, row in samples.items():
        if key in demos:
            require(set(row) == {"ticks", "kg", "frames", "credit"} and row["ticks"] == 364
                    and (row["kg"], row["credit"]) == demos[key] and row["frames"] in (0, 61), key)
            continue
        if key == "cd" and "missing" in row:
            require(set(row) == {"files", "maps", "missing"} and row["missing"] == "kmjin.ini"
                    and 0 < row["maps"] < row["files"] <= 4096, key)
            continue
        required = {"files", "maps", "ticks", "players", "headless", "vehicles"}
        require(0 < row["vehicles"] <= 80, "invalid vehicle count")
        if api != "headless":
            required |= {"frames", "state"}
            require(row["frames"] == row["ticks"] and row["state"] == row["headless"], key)
        require(set(row) == required and 0 < row["maps"] < row["files"] <= 4096 and
                row["ticks"] == 80 and row["players"] > 1 and len(row["headless"]) == 16 and
                set(row["headless"]) <= set("0123456789abcdef"), key)
    return f"game-v{report['schema']}-{host}-{api}.json"


def current(directory=ROOT / "coverage/evidence", *, include_history=True):
    """One row per measured set, with separate facts for every host and output path."""
    versions = {2: {}, 3: {}}
    backends = {"d3d11": "Direct3D 11", "gl": "OpenGL"}
    pattern = "game-v[23]-*.json" if include_history else "game-v3-*.json"
    for path in sorted(directory.glob(pattern)):
        report = json.loads(path.read_text(encoding="utf8"))
        require(validate_current(report) == path.name, path.name)
        host, api = report["platform"], report["api"]
        entries = versions[report["schema"]]
        for key, sample in report["samples"].items():
            runs = entries.setdefault(key, {})
            if report["schema"] == 2 and key not in IMPORTED:
                observation = dict(ticks=sample["ticks"], kg=sample["kg"], credit=sample["credit"])
                renderer = "OpenGL ES" if sample["frames"] else None
            elif "missing" in sample:
                observation = sample
                renderer = None
            else:
                observation = {field: sample[field] for field in ("ticks", "players", "files", "maps", "vehicles", "headless")}
                renderer = backends.get(api)
            row = runs.setdefault(host, dict(values=observation, outputs=[]))
            require(row["values"] == observation, f"conflicting measurements for {key} on {host}")
            if renderer and renderer not in row["outputs"]:
                row["outputs"].append(renderer)
    def rows(version):
        entries = versions[version]
        return [dict(id=key, title=LABELS[key], imported=key in IMPORTED, version=version,
                     runs={k: entries[key][k] for k in HOSTS if k in entries[key]})
                for key in LABELS if key in entries]

    require(versions[3], "no verified v3 runs")
    result = dict(schema=3, hosts=HOSTS, sets=rows(3))
    if include_history:
        result["history"] = rows(2)
    return result


def validate_game(report):
    host, api, samples = report["platform"], report["api"], report["samples"]
    require(set(report) == {"platform", "api", "samples"} and host in HOSTS, "game platform")
    require(api in ("selection", "d3d11", "gl") and (api != "d3d11" or host.startswith("win")), api)
    require({"harbor", "harbor+parcel"} <= set(samples) <= {"harbor", "harbor+parcel", *IMPORTED}, "game samples")
    require(api == "selection" or len(samples) > 2, "missing drive")
    for key, row in samples.items():
        if key not in IMPORTED:
            require(set(row) == {"ticks", "kg", "frames"} and row["ticks"] > 700 and
                    row["kg"] == (204 if key == "harbor" else 850) and row["frames"] >= 0, key)
        elif api == "selection":
            require(set(row) == {"maps"} and row["maps"] > 0, key)
        else:
            require(set(row) == {"maps", "players", "frames", "state"} and row["maps"] > 0 and
                    row["frames"] == 80 and row["players"] > 1 and len(row["state"]) == 16 and
                    set(row["state"]) <= set("0123456789abcdef"), key)
    return f"game-v1-{host}-{api}.json"


def game_matrix(directory):
    rows = []
    signatures = {}
    for path in sorted(directory.glob("game-v1-*.json")):
        report = json.loads(path.read_text(encoding="utf8"))
        require(path.name == validate_game(report), path.name)
        api = report["api"]
        for key, sample in report["samples"].items():
            if key in IMPORTED:
                formats = f'В индексе {sample["maps"]} файлов дорожной сети WAY. Импорт сверен после запуска.'
                if api == "selection":
                    mode = "Проверка установки"
                    behavior = "Восстановлен выбор. Выезд не проверялся."
                else:
                    mode = "Полная игра · " + {"d3d11": "Direct3D 11", "gl": "OpenGL"}[api]
                    signatures.setdefault(key, set()).add(sample["state"])
                    behavior = (f'Меню, загрузка, управление. Кадров в мире {sample["frames"]}, '
                                f'участников в конце {sample["players"]}.')
            else:
                mode = "Рейс · " + ("GLES2" if sample["frames"] else "без окна")
                formats = "Независимый набор" if key == "harbor" else "Замена экономики"
                behavior = f'Оплачено {sample["kg"]} кг за {sample["ticks"]} тактов.'
            entry = dict(id=key, title=LABELS[key], mode=mode, format=formats,
                         behavior=behavior, platforms=[report["platform"]])
            if entry not in rows:
                rows.append(entry)
    for row in rows:
        if row["mode"].startswith("Полная игра") and len(signatures[row["id"]]) > 1:
            row["behavior"] += " Подписи мира в проверенных конфигурациях различаются."
    return rows


def matrix(directory=ROOT / "coverage/evidence"):
    """Keep these internal observations outside the historical match denominators."""
    grouped = {key: {} for key in LABELS}
    for path in sorted(directory.glob("sets-v1-*.json")):
        report = json.loads(path.read_text(encoding="utf8"))
        validate(report)
        host = report["platform"]
        require(path.stem == RUN+"-"+host, path.name)
        for key, sample in report["samples"].items():
            grouped[key][host] = sample
    cases = []
    for key, hosts in grouped.items():
        if not hosts:
            continue
        model = next(iter(hosts.values()))
        require(all(row == model for row in hosts.values()), "different platform results for "+key)
        if key in IMPORTED:
            formats = "Каталог TECH и WAY, модель, кабина, звуковой банк"
            behavior = f'За {model["ticks"]} тактов машина набрала {model["speed_mm_s"]} мм/с. Четыре колеса касаются дороги.'
        else:
            formats = {"harbor": "Манифест v1, карта, модели, шрифт, звук, климат, продолжение RHTU",
                       "harbor+parcel": "Замена экономики поверх harbor@1.0, отказ при загрузке чужого RHTU",
                       "island": "Сменные имена файлов и складов, текстура RGBA, дорожка PCM"}[key]
            price = f'{model["credit_micro"]/10**6:.2f}'.replace(".", ",")
            behavior = (f'Доставлено {model["kg"]} кг за {model["ticks"]} тактов. '
                        f'Зачислено {price}.')
        cases.append(dict(id=key, title=LABELS[key], version=model["version"], overlays=model["overlays"],
                          fingerprint=model["fingerprint"], format=formats, behavior=behavior,
                          platforms=[h for h in HOSTS if h in hosts]))
    return dict(hosts=HOSTS, sets=cases, run=RUN, game=game_matrix(directory))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("--root", type=Path, default=ROOT / "sets")
    parser.add_argument("--originals", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--runner", nargs=argparse.REMAINDER, default=[])
    args = parser.parse_args()
    result = measure(args.program.resolve(), args.root.resolve(), args.originals, args.runner)
    args.out.mkdir(exist_ok=True, parents=True)
    dest = args.out / (RUN+"-"+result["platform"]+".json")
    with dest.open("x", encoding="utf8", newline="\n") as out:
        json.dump(result, out, sort_keys=True, indent=2)
        out.write("\n")
    print(dest.name, len(result["samples"]))
