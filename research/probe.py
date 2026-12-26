"""Syntax-check ht2-rev without linking or executing the game. Python 3.10+."""
import argparse
import collections
import concurrent.futures
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from audit import check_repos, tracked

ROOT = Path(__file__).resolve().parents[1]
REPO = ROOT / ".refs" / "ht2-rev"


def compare_fp(target):
    common = REPO / "src/common"
    driver = ROOT / "research/rounding.cpp"
    dest = ROOT / ".local"
    dest.mkdir(exist_ok=True)
    baseline = dest / "fp-x86.txt"
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / "fp.exe"
        def build(*args):
            subprocess.run(args, cwd=tmp, stdout=subprocess.DEVNULL, check=True)
        if target == "gcc":
            build("g++", "-std=c++14", "-O2", "-I", common, driver, common / "x87.cpp", "-o", binary)
        else:
            cl = ["cl.exe", "/nologo", "/O2", "/std:c++14", "/I" + str(common)]
            if target == "x86":
                cl.append("/arch:IA32")
            build(*cl, "/c", "/fp:fast", common / "x87.cpp")
            build(*cl, "/fp:precise", driver, "x87.obj", "/Fe" + str(binary))
        out = subprocess.check_output([binary], cwd=tmp, text=True)
    (dest / f"fp-{target}.txt").write_text(out, encoding="ascii")
    if not baseline.exists():
        sys.exit("Run the x86 --fp probe first to generate .local/fp-x86.txt")
    rows = out.splitlines()
    reference = baseline.read_text(encoding="ascii").splitlines()
    if len(rows) != 16385 or len(reference) != len(rows):
        sys.exit("Invalid sample count")
    for i, key in enumerate(("sin", "cos", "sqrt", "exp", "normalize_x")):
        delta = [abs(int(x.split()[i], 16) - int(y.split()[i], 16)) for x, y in zip(rows, reference)]
        print(key, "different", sum(d != 0 for d in delta), "max bit-pattern distance", max(delta))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=["x86", "x64", "gcc"])
    parser.add_argument("-j", type=int, default=4)
    parser.add_argument("--fp", action="store_true", help="also compile and run the isolated math test")
    parser.add_argument("--objects", action="store_true", help="x86 object compilation instead of syntax only")
    args = parser.parse_args()
    if args.objects and args.target != "x86":
        parser.error("--objects applies to the MSVC x86 experiment")
    check_repos()
    env = dict(os.environ, VSLANG="1033", LC_ALL="C")
    if args.target == "gcc":
        command = ["g++", "-std=c++14", "-fsyntax-only", "-Icommon", "-Iai", "-Itruck"]
        print(subprocess.check_output(["g++", "-dumpmachine"], text=True).strip(),
              subprocess.check_output(["g++", "-dumpfullversion"], text=True).strip())
    else:
        if env.get("VSCMD_ARG_TGT_ARCH") != args.target:
            sys.exit("Run in the matching VS Developer Command Prompt (vcvarsall.bat).")
        command = ["cl.exe", "/nologo", "/Zs", "/std:c++14", "/W3", "/Icommon", "/Iai", "/Itruck"]
        if args.target == "x86":
            command.append("/arch:IA32")
        if args.objects:
            command = [a for a in command if a != "/Zs"] + ["/c", "/O2", "/Zl", "/GS-", "/GR-", "/EHs-c-"]
        print(args.target, os.getenv("VCToolsVersion"), os.getenv("WindowsSDKVersion"))
    print(*command)
    src = REPO / "src"
    files = sorted(p.relative_to(src).as_posix() for p in tracked(REPO, "src") if p.suffix == ".cpp")
    if not files:
        sys.exit("Missing .refs/ht2-rev/src")

    if args.target != "gcc" and not args.objects:
        # Inspect actual instructions, with the flags for the math unit. No linking.
        with tempfile.TemporaryDirectory() as tmp:
            listing = Path(tmp) / "fp.asm"
            subprocess.run([a for a in command if a != "/Zs"] + [
                "/c", "/O2", "/fp:fast", "/FAs", "/Fa" + str(listing),
                "/Fo" + str(Path(tmp) / "fp.obj"), "common/x87.cpp"],
                cwd=src, env=env, check=True, stdout=subprocess.DEVNULL)
            ops = re.findall(r"(?mi)^\s+(fsqrt|fsin|fcos|fptan|fpatan|fyl2x|f2xm1|fscale|sqrtsd)\b",
                             listing.read_text(errors="replace"))
            print("fp instruction sample", dict(sorted(collections.Counter(ops).items())))

    def check(path):
        flags = ["/fp:fast"] if args.target != "gcc" and path == "common/x87.cpp" else []
        if args.objects:
            obj = Path(objdir) / (Path(path).stem + ".obj")
            flags.append("/Fo" + str(obj))
        r = subprocess.run([*command, *flags, path], cwd=src, env=env, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, errors="replace", text=True)
        if r.returncode == 0:
            if args.objects and not obj.stat().st_size:
                raise RuntimeError(f"No object for {path}")
            return "OK"
        for line in r.stdout.splitlines():
            if match := re.search(r"\berror (C\d+):", line):
                return match[1]
            if "fatal error: " in line:
                return line.split("fatal error: ")[1].split(":")[0]
            if "error: " in line:
                return "other error"
        raise RuntimeError(f"{path}: {r.stdout[:500]}")

    with tempfile.TemporaryDirectory() as objdir, concurrent.futures.ThreadPoolExecutor(max_workers=args.j) as pool:
        counts = collections.Counter()
        for file, result in zip(files, pool.map(check, files)):
            counts[result] += 1
            print(f"{file}\t{result}")
    print(len(files), dict(sorted(counts.items())))
    if args.fp:
        compare_fp(args.target)


if __name__ == "__main__":
    main()
