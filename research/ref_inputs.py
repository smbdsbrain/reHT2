"""Prepare and audit isolated profiles of the owner's Windows installations."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat

LOCAL = Path(__file__).resolve().parents[1] / ".local" / "ref0"
DIRECTORIES = {"common", "env", "menv", "mtr", "mtb"}
ROOT_FILES = {"king.exe", "disk1", "mess.txt", "steam_appid.txt", "dxcfg.ini",
              "truck.ini", "weather.ini", "kmjin.ini", "fpslimiter.ini", "workshop.cfg"}
EXTENSIONS = {".dll", ".res", ".ovl", ".fon", ".sft", ".bne", ".tech", ".sch",
              ".scq", ".i", ".chm", ".way", ".b3d", ".raw", ".cnf"}
OPTIONS = {"sound": "off", "midivol": "0", "sfxvol": "0", "engvol": "0", "skivol": "0",
           "control": "0", "autgb": "on", "days": "50", "weats": "60", "arcad": "0",
           "cartruck": "1", "trafs": "100", "trafm": "100", "video": "290",
           "fullscreen": "off", "xres": "800", "yres": "600", "joystick": "off"}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(file):
    h = hashlib.sha256()
    with file.open("rb") as stream:
        for buf in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(buf)
    return h.hexdigest()


def snapshot(root):
    snap = {}
    for file in sorted(root.rglob("*")):
        if not file.is_file():
            continue
        rel = file.relative_to(root).as_posix().lower()
        require(rel not in snap, rel)
        s = file.stat()
        # Music and cinematics are excluded from the experiment.
        sha = None if file.suffix.lower() in (".mp3", ".avi") else digest(file)
        snap[rel] = [s.st_size, s.st_mtime_ns, sha, bool(s.st_mode & stat.S_IWRITE)]
    return snap


def select(rel):
    p = Path(rel)
    if len(p.parts) > 1:
        return p.parts[0] in DIRECTORIES and p.suffix in EXTENSIONS
    return rel in ROOT_FILES or p.suffix in EXTENSIONS


def normalize(data, options):
    for k, v in options.items():
        data, n = re.subn(rb"(?im)^" + k.encode() + rb"=[^\r\n]*",
                          (k+"="+v).encode(), data)
        require(n == 1, (k, n))
    return data


def prepare(source, folder, edition, mode, display):
    require((source / "king.exe").is_file(), "missing king.exe")
    require((source / "steam_appid.txt").exists() == (edition == "steam"), "edition mismatch")
    require(not folder.exists(), "Use a fresh run identifier")
    require(source not in folder.parents and source != folder, "source overlaps work tree")
    before = snapshot(source)
    game = folder / "game"
    game.mkdir(parents=True)
    (game / "MUSIC").mkdir()
    (game / "screenshots").mkdir()
    for file in source.rglob("*"):
        rel = file.relative_to(source)
        name = rel.as_posix().lower()
        if not file.is_file() or not select(name):
            continue
        require(source in file.resolve().parents, "unexpected link")
        target = game / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        if name == "truck.ini":
            options = dict(OPTIONS, arcad=str(int(mode == "arcade")))
            target.write_bytes(normalize(file.read_bytes(), options))
        elif name == "dxcfg.ini":
            target.write_bytes(normalize(file.read_bytes(), {"presentation": display}))
        else:
            shutil.copyfile(file, target)
            if name not in ("kmjin.ini", "workshop.cfg", "fpslimiter.ini"):
                target.chmod(stat.S_IREAD)
    staged = snapshot(game)
    for name in before:
        if select(name) and name not in ("truck.ini", "dxcfg.ini"):
            require(before[name][2] == staged[name][2], name)
    require(not any(k.endswith(".pl1") for k in staged), "profile exists")
    state = {"source": before, "staged": staged, "edition": edition, "mode": mode}
    (folder / "before.json").write_text(json.dumps(state, indent=1), encoding="utf8")
    print(edition, mode, "original", len(before), "staged", len(staged),
          "unchanged king.exe", staged["king.exe"][2])


def changes(before, after):
    return sorted(k for k in set(before) | set(after) if before.get(k) != after.get(k))


def audit(source, folder):
    pre = json.loads((folder / "before.json").read_text("utf8"))
    src, stage = snapshot(source), snapshot(folder / "game")
    altered = changes(pre["source"], src)
    changed = changes(pre["staged"], stage)
    protected = {k for k, v in pre["staged"].items() if not v[-1]}
    summary = {"original_files": len(src), "source_changes": len(altered),
               "staged_files": len(pre["staged"]), "read_only": len(protected),
               "protected_changes": len(protected.intersection(changed)),
               "changed_types": sorted(Path(k).suffix for k in changed)}
    (folder / "after.json").write_text(json.dumps(dict(summary=summary, changed=changed,
        altered=altered, staged=stage), indent=1), encoding="utf8")
    print(json.dumps(summary))
    require(not altered and not protected.intersection(changed), "inspect local changes")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["prepare", "audit"])
    parser.add_argument("edition", choices=["gog", "steam"])
    parser.add_argument("run")
    parser.add_argument("--mode", choices=["sim", "arcade"], default="sim")
    parser.add_argument("--display", choices=["application", "windowed", "desktop", "fullscreen"],
                        default="application")
    args = parser.parse_args()
    require(re.fullmatch(r"[a-z0-9_-]+", args.run), "invalid run")
    root = Path(os.environ["HT2_"+args.edition.upper()]).resolve(strict=True)
    folder = LOCAL / args.edition / args.run
    if args.command == "prepare":
        prepare(root, folder, args.edition, args.mode, args.display)
    else:
        audit(root, folder)


if __name__ == "__main__":
    main()
