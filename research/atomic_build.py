"""Set up an optional local Ninja tree for incremental, native atomic checks."""
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import time


def stage_trip_files(source,dest):
    """Stage meshes and quality-2 texture tables used in repeated headless runs."""
    common=dest/"COMMON"
    common.mkdir(exist_ok=True)
    for path in (source/"COMMON").iterdir():
        if path.stem.lower() in {"common","trucks","cabines","common2","trucks2","cabines2"}:
            shutil.copyfile(path,common/path.name)
    env=dest/"ENV"
    env.mkdir(exist_ok=True)
    for path in (source/"ENV").iterdir():
        shutil.copyfile(path,env/path.name)


def delivery_program(build,config):
    """Single- and multi-configuration CMake trees have different layouts."""
    suffix=".exe" if os.name=="nt" else ""
    file="reht2_delivery"+suffix
    return (build/file if (build/"build.ninja").is_file() and not (build/"build-Release.ninja").exists()
            else build/config/file if (build/config/file).is_file() else build/file)


def probe_program(program,group):
    exe=program.suffix.lower()==".exe"
    name="test_"+group+(".exe" if exe else "")
    if exe and not (program.parent/"tests").is_dir():
        return program.parent.parent/"tests"/program.parent.name/name
    return program.parent/"tests"/name


def apply_paths(paths):
    for key in ("PATH","INCLUDE","LIB"):
        os.environ[key]=os.pathsep.join([*paths[key],*filter(None,[os.environ.get(key)])])


def developer_environment(build):
    # Use the caller's toolchain whenever possible.
    if os.name!="nt" or os.environ.get("CXX") or any(shutil.which(x) for x in ("cl","g++","clang++")):
        return
    cache=build/"msvc-paths.json"
    if cache.is_file() and (build/"build.ninja").is_file():
        paths=json.loads(cache.read_text("utf8"))
        if all(Path(p).is_dir() for values in paths.values() for p in values):
            apply_paths(paths)
            return
    find=Path(os.environ["ProgramFiles(x86)"])/"Microsoft Visual Studio/Installer/vswhere.exe"
    if not find.is_file():
        raise RuntimeError("Run --dev in a compiler shell or use --build with an existing CMake tree")
    root=subprocess.check_output([find,"-latest","-products","*","-requires",
                                  "Microsoft.VisualStudio.Component.VC.Tools.x86.x64","-utf8",
                                  "-property","installationPath"]).decode("utf8").strip()
    if not root:
        raise RuntimeError("No Visual Studio C++ tools found. Set CXX or use a compiler shell")
    tools=Path(root)/"Common7/Tools"
    # Run a fixed command in the toolset directory. Keep only the compiler and
    # SDK directory additions. Never serialize the caller's environment or PATH.
    arch="arm64" if platform.machine().lower()=="arm64" else "x64"
    output=subprocess.check_output([os.environ["COMSPEC"],"/d","/u","/c",
            "call VsDevCmd.bat -no_logo -arch="+arch+" >nul && set"],cwd=tools)
    env={k.upper():v for line in output.decode("utf-16le").splitlines() for k,_,v in [line.partition("=")]}
    roots=[Path(root),Path(env["WINDOWSSDKDIR"])]
    paths={}
    for key in ("PATH","INCLUDE","LIB"):
        existing=set(os.environ.get(key,"").split(os.pathsep))
        paths[key]=[p for p in env[key].split(os.pathsep) if p and p not in existing and
                    any(Path(p).is_relative_to(r) for r in roots) and Path(p).is_dir()]
    apply_paths(paths)
    if not shutil.which("cl"):
        raise RuntimeError("Could not locate MSVC. Use a developer shell")
    build.mkdir(parents=True,exist_ok=True)
    cache.write_text(json.dumps(paths,indent=2),encoding="utf8")


def build_tree():
    start=time.monotonic()
    repo=Path(__file__).resolve().parents[1]
    build=repo/"build"/platform.system()/"atomic-ninja"
    developer_environment(build)
    if not shutil.which("ninja"):
        raise RuntimeError("--dev requires Ninja. Use --build for an existing CMake tree")
    if not (build/"build.ninja").is_file():
        subprocess.run(["cmake","-S",repo,"-B",build,"-G","Ninja","-DCMAKE_BUILD_TYPE=Release",
                        "-DCMAKE_PROJECT_reHT2_INCLUDE="+(repo/"cmake/AtomicNinja.cmake").as_posix(),
                        "-DBUILD_TESTING=ON","-DREHT2_ENHANCED=OFF","-DREHT2_GLES2=OFF"],check=True)
    print(f"Developer environment {time.monotonic()-start:.2f} seconds",flush=True)
    return build


def configured_ninja(build):
    # Even a read-only query like -t deps can discard .ninja_log if a
    # different Ninja implementation considers the log format obsolete.
    # Always pair the reader with the writer selected by CMake.
    cache=build/"CMakeCache.txt"
    if cache.is_file():
        for line in cache.read_text("utf-8").splitlines():
            if line.startswith("CMAKE_MAKE_PROGRAM:"):
                executable=line.partition("=")[2]
                if executable and os.path.isfile(executable):
                    return executable
                break
    raise RuntimeError("Cannot locate the Ninja binary selected by CMake. Reconfigure the atomic tree")


def check_dependencies(build):
    if os.name!="nt":
        return
    # A wrong localized /showIncludes prefix can silently result in stale
    # executables. All atomic targets use the portable Reader.
    obj="CMakeFiles/reht2_base.dir/src/base/reader.cpp.obj"
    if (build/obj).is_file():
        graph=subprocess.check_output([configured_ninja(build),"-C",build,"-t","deps",obj])
        if b"reht2/base/reader.hpp" not in graph.replace(b"\\",b"/"):
            raise RuntimeError("Missing header dependencies in Ninja. Reconfigure or use --build")
