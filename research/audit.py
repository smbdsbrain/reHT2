"""Reproduce the source census at the pinned commits. No game files required."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import re
import subprocess

HERE = Path(__file__).resolve().parent
REFS = HERE.parent / ".refs"
PINS = json.loads((HERE / "refs.json").read_text())
REV = REFS / "ht2-rev"


def git(path, *args):
    return subprocess.check_output(["git", "-C", str(path), *args], text=True).strip()


def check_repos(clone=False):
    for name, sha in PINS.items():
        dest = REFS / name.split("/")[-1]
        if clone and not dest.exists():
            REFS.mkdir(exist_ok=True)
            git(REFS, "-c", "core.autocrlf=false", "clone", "--no-checkout",
                f"https://github.com/{name}.git", dest.name)
            git(dest, "checkout", "--detach", sha)
        if not dest.is_dir() or git(dest, "rev-parse", "HEAD") != sha:
            raise SystemExit(f"Expected {name} at {sha} under {dest}. See RESEARCH.md.")
        if git(dest, "status", "--porcelain", "--untracked-files=no"):
            raise SystemExit(f"Tracked changes in {dest}. Use a clean checkout.")


def read(path):
    return path.read_text(encoding="utf-8", errors="replace")


def tracked(repo, folder):
    return [repo / p for p in git(repo, "ls-files", "--", folder).splitlines()]


# Mask quoted literals as well as comments, so e.g. '//' in a string does not count.
MASK = re.compile(r'''//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*' ''',
                  re.DOTALL | re.VERBOSE)
VAR = re.compile(r"\bKING_VAR\(\s*([^,]+),\s*[^,]+,\s*([0-9a-fA-F]+)\s*\)")
FAST = re.compile(r"\b__fastcall\s+\w+\s*\(([^;(){}]*)\)\s*\{")
LABEL = re.compile(r"(?:FUN_|\$L_)([0-9a-fA-F]{6})\b")
PATTERNS = {
    "variable": r"\bKING_VAR\s*\(",
    "alias": r"\bKING_ALIAS\s*\(",
    "field": r"\b(?:F|FIELD)\s*\(",
    "assert_offset": r"\bCHECK_OFFSET\s*\(",
    "assert_size": r"\bstatic_assert\s*\(\s*sizeof\b",
    "raw_member": r"\bm_\d+\b",
    "win_ini": r"\b(?:Get|Write)PrivateProfile\w*\s*\(",
    "timer_api": r"\b(?:QueryPerformanceCounter|QueryPerformanceFrequency|timeGetTime|GetTickCount|Sleep)\s*\(",
    "com_slot": r"\b(?:off|offset|slot|vtblOffset)\s*/\s*4\b",
    "pack": r"(?m)^\s*#pragma\s+pack\s*\(\s*push",
    "ptr_words": r"\b(?:BYTE|DWORD|WORD|BOOL|HWND|HINSTANCE|HANDLE|LPSTR|LRESULT|WPARAM|LPARAM)\b",
    "cdecl": r"\b__cdecl\b",
    "fastcall": r"\b__fastcall\b",
    "thiscall": r"\b__thiscall\b",
    "stdcall": r"\b__stdcall\b",
    "stdcall_ptr": r"\b__stdcall\s*\*",
    "x86_intrinsic": r"\b__(?:rdtsc|cpuid|readeflags|writeeflags)\s*\(",
    "asm": r"\b(?:_asm|__asm|asm)\b",
    "X87": r"\bX87\b",
    "x87_helpers": r"\bx87_[a-z][a-z0-9_]*\s*\(",
    "register": r"\b(?:eax|ebx|ecx|edx|esi|edi|ebp|esp)\b",
    "dword_cast": r"\(\s*DWORD\s*\)",
    "FUN": r"\bFUN_[a-fA-F0-9]{6}\b",
    "file_calls": r"\b(?:fopen|fclose|fread|fwrite|fseek|_open|_read|_close|CreateFileA|ReadFile|WriteFile)\s*\(",
    **{f"Call{k}": rf"\bCall{k}\s*(?:<[^;(){{}}]+>)?\s*\(" for k in ("This", "C", "Std", "Virt")},
}


def census():
    files = [p for p in tracked(REV, "src") if p.suffix in (".h", ".cpp")]
    raw = {p: read(p) for p in files}
    includes = {p.name: set(re.findall(r'(?m)^#include\s*[<"]([^">]+)', s))
                for p, s in raw.items()}
    if len(includes) != len(files):
        raise ValueError("Include closure requires unambiguous basenames")
    for names in includes.values():
        while True:
            expanded = set().union(*(includes.get(name, set()) for name in names))
            if expanded <= names:
                break
            names.update(expanded)
    per_file, addresses, var_types, labels = {}, Counter(), Counter(), set()
    for path, source in raw.items():
        masked = MASK.sub(lambda m: " " + "\n" * m[0].count("\n"), source)
        # Exclude macro definitions and the four template signatures. No expansion.
        code = re.sub(r"(?m)^([ \t]*#define\b|__forceinline R Call)[^\n]*", "", masked)
        stats = Counter({k: len(re.findall(pat, code)) for k, pat in PATTERNS.items()})
        stats["indirect_nonvirtual"] = stats["CallThis"] + stats["CallC"] + stats["CallStd"]
        stats["lines"] = len(source.splitlines())
        stats["cpp"] = int(path.suffix == ".cpp")
        for header in ("king.h", "windows.h", "x87.h"):
            stats[header] = int(path.suffix == ".cpp" and header in includes[path.name])
        defs = FAST.findall(code)
        stats["fast_defs"] = len(defs)
        stats["fast_byte_self"] = sum(bool(re.match(r"\s*(?:const\s+)?(?:BYTE|void)\s*\*", a)) for a in defs)
        stats["fast_dummy"] = sum(bool(re.match(r"[^,]+,\s*void\s*\*\s*(?:,|$)", a)) for a in defs)
        for ty, address in VAR.findall(code):
            var_types[ty.strip()] += 1
            addresses[int(address, 16)] += 1
        labels.update(int(m, 16) for m in LABEL.findall(source))
        per_file[path.relative_to(REV / "src").as_posix()] = stats

    total = Counter()
    for stats in per_file.values():
        total.update(stats)
    if total["variable"] != sum(addresses.values()):
        raise ValueError("Unrecognised KING_VAR spelling")
    modules = sorted({p.split("/")[0] for p in per_file})
    units = list(csv.DictReader(read(REV / "units.csv").splitlines()))
    symbols = list(csv.DictReader(read(REV / "symbols.csv").splitlines()))
    game = [(int(u["start"], 16), int(u["end"], 16)) for u in units if u["basis"] != "library"]
    image = raw[REV / "src/engine/data_image.cpp"]
    make = read(REV / "Makefile")
    objs = set(re.findall(r"\b(\w+)\.obj\b", "\n".join(
        line for line in make.splitlines() if line.startswith(("ALLCPPOBJS =", "CPPOBJS =")))))
    cpp = {p.stem for p in files if p.suffix == ".cpp"}
    return {
        "totals": total,
        "files_with_marker": {k: sum(bool(s[k]) for s in per_file.values()) for k in total},
        "modules": {m: sum((v for p, v in per_file.items() if p.startswith(m + "/")), Counter())
                    for m in modules},
        "largest": {k: Counter({p: s[k] for p, s in per_file.items()}).most_common(5)
                    for k in ("lines", "variable", "field", "CallVirt", "x87_helpers", "register")},
        "make": {"objects": len(objs), "symmetric_difference": sorted(cpp ^ objs),
                 "system_libs": re.search(r"(?m)^LIBS = (.*)", make)[1].split()},
        "special_lines": {p: s["lines"] for p, s in per_file.items()
                          if Path(p).stem in ("copter_step", "hitch_solver", "data_image")},
        "addresses": {"unique": len(addresses), "top_types": var_types.most_common(10),
                      "by_image": Counter("rdata" if a < 0x66c000 else "data" if a < 0x68a820
                                          else "bss" for a in addresses),
                      "outside": sum(not 0x64b000 <= a < 0x77fb04 for a in addresses)},
        "image": {"ptr_fields": len(re.findall(r"const void\* p\d+;", image)),
                  "kd": len(re.findall(r'KING_ALIAS\("_KD\d+",', image)),
                  "trap": len(re.findall(r'KING_ALIAS\("_KD\d+", "_UnusedTrap"\)', image))},
        "units": {"basis": Counter(u["basis"] for u in units),
                  "gaps_or_overlaps": sum(u["end"] != v["start"] for u, v in zip(units, units[1:])),
                  "game_bytes": sum(b-a for a, b in game),
                  "game_intervals": len(game),
                  "intervals_without_labels": [[hex(a), hex(b)] for a, b in game
                                               if not any(a <= x < b for x in labels)],
                  "game_labels_including_comments": sum(any(a <= x < b for a, b in game) for x in labels),
                  "symbols_by_module": Counter(t["module"] for t in symbols)},
    }


def other_refs():
    repo = REFS / "openHT2"
    rust = {p: read(p) for p in tracked(repo, "crates") if p.suffix == ".rs"}
    tests = [s for p, s in rust.items() if p.match("ht2-sim/tests/golden_*.rs")]
    sim = [s for p, s in rust.items() if p.match("ht2-sim/src/*.rs")]
    return {"golden_files": len(tests), "golden_test_attributes": sum(s.count("#[test]") for s in tests),
            "sim_files": len(sim), "sim_files_with_Mem": sum(bool(re.search(r"\bMem\b", s)) for s in sim),
            "ksy": len(list((REFS / "RNRFileFormats/formats/ksy").glob("*.ksy")))}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clone", action="store_true", help="clone only missing repositories")
    args = parser.parse_args()
    check_repos(args.clone)
    print(json.dumps({"ht2-rev": census(), "references": other_refs()}, indent=2, sort_keys=True))
