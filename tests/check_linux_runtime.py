"""Run our Linux CLI ZIP in a temporary filesystem with only system runtime libraries.

Invoke with unshare --user --map-root-user --net under an ordinary user.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

from check_package import extract
from check_delivery import EDITIONS, check


def exercise(folder, package):
    extract(package, folder)
    libraries = set()
    for exe in (folder/"bin").iterdir():
        deps = subprocess.check_output(["ldd", exe], text=True)
        for word in deps.split():
            if word.startswith("/"):
                libraries.add(Path(word))
    allowed = {"ld-linux-x86-64.so.2", "libm.so.6", "libgcc_s.so.1", "libstdc++.so.6", "libc.so.6"}
    check({lib.name for lib in libraries} == allowed, "unexpected system libraries")
    for lib in libraries:
        target = folder/lib.relative_to("/")
        target.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(lib, target)
        target.chmod(0o755)
    launcher = shutil.which("chroot")
    check(launcher and os.geteuid() == 0, "use an isolated Linux user namespace")

    def run(program, *options, status=0):
        proc = subprocess.run([launcher, folder, "/bin/reht2_"+program, *options], env={"PATH": ""},
                              capture_output=True, timeout=30)
        check(proc.returncode == status, (program, proc.returncode, proc.stderr))
        if not status:
            return json.loads(proc.stdout)
        check(b"--data ROOT" in proc.stderr, "missing data prompt")

    run("delivery", status=2)
    check(run("replay", "--drive", "examples/flat.drive")["ticks"] == 10000, "synthetic input")
    for edition, (_, key) in EDITIONS.items():
        src = Path(os.environ["HT2_"+edition.upper()])
        data = folder/edition
        (data/"ENV").mkdir(parents=True)
        for name in ("vehicle.tech", "merchandise.sch"):
            shutil.copyfile(src/name, data/name)
        for path in (src/"ENV").glob("*.way"):
            shutil.copyfile(path, data/"ENV"/path.name)
        opts = ["--data", "/"+edition]
        check(run("inspect", *opts[1:])["totals"]["RSEG"] == 2259, "isolated inventory")
        state = "/"+edition+".rht"
        check(not run("delivery", *opts, "--save", state, "--at", "21000")["delivered"], "checkpoint")
        result = run("delivery", *opts, "--resume", state, "--report", "/"+edition+".html")
        check(result["delivered"] and result["tick"] == 43327 and result["edition"] == key and
              result["paid_cents"] == 31120, "receipt in isolated root")
        print(edition, key, result["status"], result["tick"], result["paid_cents"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    with TemporaryDirectory() as work:
        exercise(Path(work), args.archive)
