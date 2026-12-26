"""Exchange identical RHTV files, compare every frame on three builds and keep just checksums."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess

from probe_depots import ARCHIVE, TARGETS, digest, fingerprint, ref, require
from probe_video import RUN

REPORT = ref.EVIDENCE / "video-transfer.json"
EDITIONS = ("steam", "gog")


def check(data, baseline):
    require(data["run"] == baseline["run"] == RUN and set(data["readers"]) == TARGETS, "reader list")
    signatures = {}
    for reader, row in data["readers"].items():
        require(row["program"] == baseline["visual_programs"][reader]["trip"], "stale player")
        require(set(row["films"]) == set(EDITIONS) and row["foreign"] == 2, "edition checks")
        for edition, films in row["films"].items():
            require(set(films) == TARGETS, "writer list")
            for writer, result in films.items():
                require(result["program"] == baseline["visual_programs"][writer]["trip"], "stale recorder")
                require(result["count"] == 278 and result["end"] == 1105 and result["contact"] == 54, "sequence")
                require(result["state"] == "4352c2f7326b1491e6aa31bbec6323f1660e724ac90abf8da3d124bb45c9b0e8",
                        "different playback")
                require(signatures.setdefault(edition, result["file"]) == result["file"], "different recording")
    require(signatures == {"steam": "80ef90ab38e54ceacf17e085fb6d7a0fca552cf92a36fe69af3d35f4ee245ad0",
                           "gog": "d4d0f8778a20ea048184a1035176d6382b82a00b6a3eb65f12abdddb89b4e05b"},
            "unexpected movie data")


def run(program, dest, writing, baseline):
    target = ref.platform_of(program)
    sha = digest(program)
    require(sha == baseline["visual_programs"][target]["trip"], "wrong trip executable")

    def invoke(edition, folder, *args, bad=False):
        root = ARCHIVE / edition / "lab13/game"
        cmd = [program, "--data", root, "--films", folder, "--headless", "--lite", *args]
        p = subprocess.run(cmd, capture_output=True, timeout=60)
        if bad:
            require(p.returncode in (1, 2) and b"incompatible film" in p.stderr, "foreign recording")
            return
        require(not p.returncode and not p.stderr, (edition, p.returncode, p.stderr[:160]))
        return json.loads(p.stdout)

    def film(edition, writer):
        folder = dest / writer / edition
        path = folder / "film-Wall.rhtv"
        stamp = folder / "writer.json"
        if writing:
            live = invoke(edition, folder, "--record", "Wall", "--world", "--vehicle", "21", "--weather",
                          "--ticks", "1105", "--route", "wall", "--quality", "2")
            require(live["impacts"] == 1 and not live["recording"]["truncated"], "short film")
            stamp.write_text(json.dumps(dict(program=sha, file=digest(path))), "utf8")
            return
        source = ref.load(stamp)
        require(source["program"] == baseline["visual_programs"][writer]["trip"] and
                source["file"] == digest(path), "wrong input")
        if writer == target:
            invoke("gog" if edition == "steam" else "steam", folder, "--play", "Wall", bad=True)
        frames = invoke(edition, folder, "--play", "Wall", "--transport", ",".join(["next"] * 277))["steps"]
        hits = [f["frame"] for f in frames if f["events"] & 16]
        require([f["tick"] for f in frames] == [*range(0, 1105, 4), 1105] and hits == [54] and
                frames[53]["dents"] == 0 and frames[54]["dents"] == frames[-1]["dents"] == 2 and
                source["file"] == digest(path), "changed movie")
        return {**source, "state": fingerprint(frames), "count": len(frames),
                "end": frames[-1]["tick"], "contact": hits[0]}

    with ThreadPoolExecutor(max_workers=2) as pool:
        jobs = {ed: {w: pool.submit(film, ed, w) for w in ([target] if writing else sorted(TARGETS))}
                for ed in EDITIONS}
        films = {ed: {w: result.result() for w, result in row.items()} for ed, row in jobs.items()}
    if not writing:
        report = dict(program=sha, films=films, foreign=2)
        (dest / (target+".json")).write_text(json.dumps(report), "utf8")
    print(target, "recorded 2 films" if writing else "read 6 films and rejected 2 incompatible datasets")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--write", type=Path)
    action.add_argument("--read", type=Path)
    action.add_argument("--merge", action="store_true")
    action.add_argument("--audit", action="store_true")
    parser.add_argument("--work", type=Path)
    args = parser.parse_args()
    base = ref.load(ref.EVIDENCE / "video-reht2.json")
    if not args.audit and not args.work:
        parser.error("--work is required for recording, playback and merging")
    if args.write or args.read:
        run((args.write or args.read).resolve(), args.work, bool(args.write), base)
    else:
        report = ref.load(REPORT) if args.audit else dict(
            run=RUN, readers={t: ref.load(args.work / (t+".json")) for t in sorted(TARGETS)})
        check(report, base)
        if args.merge:
            REPORT.write_bytes((json.dumps(report, indent=1, sort_keys=True)+"\n").encode())
        print("6 movies, 18 playbacks, 5004 frames, 6 incompatible datasets rejected")
