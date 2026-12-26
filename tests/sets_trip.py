"""Запуск из пустого каталога с переносимым набором и журналом RHTU."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import wave


def check(ok, message):
    if not ok:
        raise AssertionError(message)


def verify(program, root, runner):
    with tempfile.TemporaryDirectory(prefix="reht2-set-") as tmp:
        cwd = Path(tmp)
        packs = cwd / "packs"
        for name in ("harbor", "parcel"):
            shutil.copytree(root / name, packs / name)

        def run(*options, error="", answers=None):
            proc = subprocess.run([*runner, program, "--headless", "--sets", "packs", *options],
                                  cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60,
                                  input=answers)
            info = proc.stderr.decode("utf8", errors="replace")
            if error:
                check(proc.returncode in (1, 2) and error in info, (options, proc.returncode, info))
                return None
            check(proc.returncode == 0, (options, proc.returncode, info))
            if "--list-sets" in options:
                return proc.stdout.decode().splitlines()
            if answers is not None and not proc.stdout:
                return None
            return json.loads(proc.stdout)

        check(run("--list-sets") == ["harbor\t1.0\tbase", "parcel\t1\tharbor@1.0"], "registry")
        base = ("--set", "harbor")
        patch = (*base, "--overlay", "parcel")
        config = ("--set-settings", "active.cfg")
        first = run(*base, "--map", "1", "--visual-report", "--mix")
        job = first["job"]
        check(job["phase"] == "paid" and job["received"] == 204 and
              job["balance_micro"] == job["opening_micro"] + job["credit_micro"] and
              job["credit_micro"] > 0 and job["used_ml"] > 0, job)
        check(first["world"]["rooms"] == ["Port", "Spit"] and first["world"]["roads"] == 1
              and first["crossings"] == 1 and first["visual"]["wheels"] == 4 and
              first["sound"]["rates"][0] == 8000 and first["mixed_blocks"] > 0, first)
        part = run(*base, *config, "--ticks", "700", "--run-save", "leg.rhtu")
        check(part["job"]["phase"] == "driving" and part["speed"] > 0, part)
        resumed = run(*config, "--run-load", "leg.rhtu")
        check(resumed["resumed"] == 700 and job == resumed["job"], resumed)
        new = run(*patch, *config)
        check(new["job"]["received"] == 850 and new["job"]["credit_micro"] != job["credit_micro"], new)
        run(*config, "--run-load", "leg.rhtu", error="incompatible journey journal")
        # A cancelled or invalid dialog must not replace the previous settings.
        dialog = ("--choose-set", *config, "--ticks", "80")
        check(run(*dialog, answers=b"1\n0\n") is None, "cancel")
        run(*dialog, answers=b"9\n", error="invalid resource choice")
        check(run(*config, "--ticks", "80")["resources"] == new["resources"], "modified on cancel")
        check(run(*dialog, answers=b"1\n1\n")["resources"] == first["resources"], "select base")
        check(run(*config, "--ticks", "80")["resources"] == first["resources"], "selection persistence")
        check(run(*dialog, answers=b"1\n2\n")["resources"] == new["resources"], "select overlay")
        run(*base, "--set-settings", "packs/parcel/config", "--ticks", "2", error="output_inside_installation")
        menu = run(*base, "--menu-input", "WAIT,ENTER,ENTER", "--menu", "--ticks", "90")
        check(menu["speed"] > 0, menu)
        dark = run(*base, "--clock-second", "0", "--sky", "high@1", "--mix", "--ticks", "90")
        check(dark["weather"]["night"] and dark["weather"]["lights"] == 2, dark)
        # A third party can rename every file and choose its own stops and body.
        other = packs / "island"
        (packs / "harbor").rename(other)
        name = other / "set.tsv"
        manifest = name.read_text().replace("harbor", "island").replace("1.0", "2.0")
        (other / "run.tsv").write_bytes(b"YARD\tDOCK\tCedar\tCORK\t5\t3400\n")
        truck = other / "truck.tsv"
        truck.write_bytes(truck.read_bytes().replace(b"Kite", b"Cedar"))
        palette = other / "palette.tsv"
        palette.write_bytes(palette.read_bytes().replace(b"44525c\t4b5962", b"texture\t0"))
        (other / "paint").write_bytes(bytes([0, 0, 2] + [0]*9 + [1, 0, 1, 0, 32, 40, 30, 40, 50, 255]))
        manifest = manifest.rstrip()+"\ntexture\tpaint\n"
        for index, file in enumerate(sorted(other.glob("*.tsv"))):
            if file != name:
                target = f"{index}.data"
                manifest = manifest.replace(file.name, target)
                file.rename(other / target)
        # A silent original PCM fixture exercises the optional playlist decoder.
        with wave.open(str(other / "silence.wav"), "wb") as track:
            track.setparams((1, 2, 24000, 0, "NONE", ""))
            track.writeframes(bytes(2400))
        name.write_text(manifest.rstrip()+"\nmusic\tsilence.wav\n")
        run(*config, "--ticks", "3", error="unavailable resource set")
        custom = run("--set", "island", "--mix")
        check(custom["job"]["phase"] == "paid" and custom["visual"]["root"] == "Cedar" and
              custom["job"]["from"] == "YARD" and custom["sound"]["tracks"] == 1, custom)
        run("--set", "island", "--run-load", "leg.rhtu", error="incompatible journey journal")
        run("--set", "island", "--overlay", "parcel", error="incompatible_base")
        name.write_text(manifest.replace("engine\t1", "engine\t2"))
        run("--set", "island", error="incompatible_api")
        name.write_text(manifest.replace("geometry\t", "geometry\tmissing-"))
        run("--set", "island", error="missing_resource")
        return first, new, custom


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("program", type=Path)
    p.add_argument("root", type=Path)
    p.add_argument("--runner", nargs=argparse.REMAINDER, default=[])
    args = p.parse_args()
    for data in verify(args.program.resolve(), args.root.resolve(), args.runner):
        print(data["resources"], data["job"]["tick"], data["job"]["balance_micro"])
