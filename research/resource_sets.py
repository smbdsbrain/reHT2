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
    return dict(hosts=HOSTS, sets=cases, run=RUN)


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
