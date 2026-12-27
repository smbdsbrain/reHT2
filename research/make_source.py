"""Build a reproducible engine-only source archive and test it in a fresh directory."""
import argparse
from hashlib import sha256
from io import BytesIO
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile, ZipInfo

ROOT=Path(__file__).resolve().parents[1]
FOLDER="reHT2-source"
PROFILE="research/results/compare.json"
FIXED=("LICENSE","tools/import_game.py","CMakeLists.txt","CMakePresets.json","tests/CMakeLists.txt","examples/flat.drive",
       "engine/src/third_party/nlohmann/json.hpp","engine/src/third_party/nlohmann/LICENSE.MIT",
       "packaging/NOTICE.txt","packaging/README.txt","research/input_profile.py",PROFILE)
PATTERNS={"apps":(".cpp",".hpp"),"cmake":(".cmake",),"include":(".hpp",),"src":(".cpp",),
          "tests":(".cpp",".hpp",".py",".cmake")}


def check(condition,message):
    if not condition:
        raise ValueError(message)


def contents(root):
    root=root.resolve()
    mapping={name:name for name in FIXED}
    mapping["README.txt"]="packaging/SOURCE.txt"
    for folder,extensions in PATTERNS.items():
        for path in (root/folder).rglob("*"):
            if path.suffix not in extensions:
                continue
            name=path.relative_to(root).as_posix()
            if any(part.startswith(".") or part=="__pycache__" for part in path.relative_to(root).parts):
                continue
            mapping[name]=name
    result={}
    seen=set()
    for dest,name in sorted(mapping.items()):
        file=root/name
        check(file.resolve()==file and file.is_file() and 0<file.stat().st_size<=2**20,
              f"invalid input {name}")
        check(dest.casefold() not in seen and re.fullmatch(r"[\w./-]+",dest),"ambiguous archive name")
        seen.add(dest.casefold())
        text=file.read_text("utf-8")
        check("\0" not in text,f"binary input {name}")
        if name==PROFILE:
            report=json.loads(text)
            subset={ed:{key:report[ed][key] for key in ("tech","way_chunks")} for ed in ("gog","steam")}
            text=json.dumps(subset,indent=2,sort_keys=True)+"\n"
        result[f"{FOLDER}/{dest}"]=text.encode("utf-8")
    return result


def pack(entries):
    # Stored UTF-8 data, fixed entry attributes and no host-specific timestamps.
    out=BytesIO()
    with ZipFile(out,"w") as archive:
        for name,body in sorted(entries.items()):
            entry=ZipInfo(name)
            entry.create_system=3
            entry.external_attr=0o100644<<16
            archive.writestr(entry,body)
    return out.getvalue()


def extract_verified(data,entries,folder):
    with ZipFile(BytesIO(data)) as archive:
        check(archive.namelist()==sorted(entries),"different source file list")
        for entry in archive.infolist():
            name=entry.filename
            body=entries[name]
            check(entry.file_size==len(body) and archive.read(entry)==body,"source mismatch")
            # Write known bytes to expected paths only, never extract external metadata.
            path=folder/name
            path.parent.mkdir(parents=True,exist_ok=True)
            with path.open("xb") as f:
                f.write(body)
    return folder/FOLDER


def isolated(data,entries,preset,jobs,local=False):
    with TemporaryDirectory(prefix="reHT2 clean ") as temp:
        root=extract_verified(data,entries,Path(temp))
        clean=dict(os.environ)
        for key in ("HT2_GOG","HT2_STEAM","RIGNROLL","CMAKE_PREFIX_PATH","PYTHONPATH"):
            clean.pop(key,None)

        def execute(*args,environment=None):
            p=subprocess.run(args,cwd=root,env=environment or clean,stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT,timeout=900)
            log=p.stdout.decode("utf-8","replace")
            if p.returncode:
                raise RuntimeError(f"{args[0]} returned {p.returncode}\n{log[-2500:]}")
            return log

        def suite(*args,environment=None):
            log=execute("ctest","--preset",preset,"--output-on-failure",*args,environment=environment)
            size=re.search(r"100% tests passed, 0 tests failed out of (\d+)",log)
            check(size and int(size[1])>0,"empty test suite")
            return int(size[1])

        execute("cmake","--preset",preset,"-DREHT2_ENHANCED=OFF","-DREHT2_TEST_INSTALLATIONS=OFF")
        execute("cmake","--build","--preset",preset,"--parallel",str(jobs))
        summary=dict(preset=preset,synthetic=suite())
        if local:
            env=dict(clean)
            for key in ("HT2_GOG","HT2_STEAM"):
                env[key]=str(Path(os.environ[key]).resolve(strict=True))
            execute("cmake","--preset",preset,"-DREHT2_TEST_INSTALLATIONS=ON",environment=env)
            execute("cmake","--build","--preset",preset,"--parallel",str(jobs),environment=env)
            summary["installations"]=suite("-L","local",environment=env)
            check(summary["installations"]==4,"missing installation test")
        return summary


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    modes=parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--out",type=Path,help="write a new ZIP or verify an identical one")
    modes.add_argument("--check",type=Path,help="verify the given ZIP against the working tree")
    parser.add_argument("--preset",choices=("headless","headless-x64","headless-x86"))
    parser.add_argument("--local",action="store_true",help="also test HT2_GOG and HT2_STEAM")
    parser.add_argument("--jobs",type=int,default=4)
    args=parser.parse_args()
    if args.jobs<1 or (args.local and not args.preset):
        parser.error("use positive --jobs and a --preset for --local")
    entries=contents(ROOT)
    data=pack(entries)
    path=args.out or args.check
    if args.out and not path.exists():
        path.parent.mkdir(parents=True,exist_ok=True)
        with path.open("xb") as f:
            f.write(data)
    check(path.stat().st_size==len(data) and path.read_bytes()==data,"different ZIP, choose a new output")
    result=dict(files=len(entries),bytes=len(data),sha256=sha256(data).hexdigest())
    if args.preset:
        result.update(isolated(data,entries,args.preset,args.jobs,args.local))
    print(json.dumps(result,indent=2))


if __name__=="__main__":
    main()
