"""Read-only local checks. Writes aggregate metadata to stdout, never exports assets."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import sqlite3
import struct

from input_profile import tech, way
from audit import MASK, REV, check_repos, read, tracked


def anchors():
    # Annotations are candidate checks, not ground truth. Skip escaped strings.
    pattern = re.compile(r'^KING_VAR\([^\n]+,\s*([0-9a-fA-F]{6})\)\s*//\s*"([ -~]{5,})"\s*$', re.M)
    return {(int(a, 16), s.encode("ascii") + b"\0")
            for path in tracked(REV, "src") if path.suffix in (".h", ".cpp")
            for a, s in pattern.findall(read(path)) if '"' not in s and "\\" not in s}


def api_names():
    tokens = {}
    for path in tracked(REV, "src"):
        if path.suffix not in (".h", ".cpp"):
            continue
        code = MASK.sub(" ", read(path))
        tokens[path] = Counter(re.findall(r"\b([A-Za-z_]\w*)\s*\(", code))
    return tokens


def binary(exe, candidates, tokens):
    import pefile
    data = exe.read_bytes()
    pe = pefile.PE(data=data, fast_load=True)
    pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]])
    base = pe.OPTIONAL_HEADER.ImageBase
    sections = {s.Name.rstrip(b"\0").decode(): [hex(base + s.VirtualAddress),
                hex(base + s.VirtualAddress + s.Misc_VirtualSize)] for s in pe.sections}
    imports = {lib.dll.decode(): len(lib.imports) for lib in pe.DIRECTORY_ENTRY_IMPORT}
    names = {imp.name.decode() for lib in pe.DIRECTORY_ENTRY_IMPORT for imp in lib.imports if imp.name}
    hits = Counter()
    files = 0
    for counts in tokens.values():
        found = counts.keys() & names
        files += bool(found)
        hits.update({api: counts[api] for api in found})
    matches = sum(pe.get_data(va - base, len(lit)) == lit for va, lit in candidates)
    return {"size": len(data), "sha256": hashlib.sha256(data).hexdigest(),
            "version_strings": [x.decode() for x in re.findall(rb"v \d+\.\d+ \d\d\.\d\d\.\d\d", data)],
            "machine": hex(pe.FILE_HEADER.Machine), "base": hex(base), "sections_va": sections,
            "imports": imports, "import_count": sum(imports.values()),
            "candidate_pairs": len(candidates), "matching_pairs": matches,
            "named_import_markers": {"unique_names": len(hits), "names_checked": len(names),
                                     "occurrences": sum(hits.values()), "files": files}}


def b3d_profile(b):
    if len(b) < 24:
        return False
    tag, words, mat, mat_len, nodes, node_len = struct.unpack_from("<4s5I", b)
    return (tag == b"b3d\0" and words * 4 == len(b) and mat == 6 and
            mat + mat_len == nodes and nodes + node_len == words)


def inventory(root):
    env = root / "ENV"
    groups, ways = {}, {}
    models = []
    for ext in (".way", ".raw", ".b3d", ".res"):
        hashes = {}
        for file in sorted(env.iterdir()):
            if file.suffix.lower() != ext or not file.is_file():
                continue
            key = file.name.casefold()
            if key in hashes:
                raise ValueError("ambiguous path")
            data = file.read_bytes()
            hashes[key] = hashlib.sha256(data).digest()
            if ext == ".way":
                ways[file.stem.casefold()] = way(data)
            if ext == ".b3d":
                models.append((len(data), b3d_profile(data)))
        groups[ext] = hashes
    raw_sizes = Counter(f.stat().st_size for f in env.iterdir() if f.suffix.lower() == ".raw")
    profile, mass = tech((root / "vehicle.tech").read_bytes())
    summary = {"env_counts": {k: len(v) for k, v in groups.items()}, "raw_sizes": raw_sizes,
               "b3d_size": sum(n for n, _ in models), "b3d_header_matches": sum(ok for _, ok in models),
               "way_chunks": sum(ways.values(), Counter()), "tech": profile}
    return summary, groups, ways, mass


def compare_kb(root, ways, masses):
    data = root / "game_kb/data"
    world = json.loads(read(data / "world.json"))
    vehicles = json.loads(read(data / "vehicles.json"))["techs"]
    result = {"way_maps": len(world),
              "matching_chunk_inventories": sum(ways.get(w["map"].lower()) == w["chunk_inventory"]
                                                for w in world),
              "vehicles": len(vehicles),
              "matching_mass_in_row_order": sum(v["mass"] == m for v, m in zip(vehicles, masses))}
    db = (root / "knowledge_base/data/chat.db").resolve()
    if db.is_file():
        conn = sqlite3.connect(db.as_uri() + "?mode=ro&immutable=1", uri=True)
        try:
            result["main_message_ids_present"] = [r[0] for r in conn.execute(
                "SELECT msg_no FROM messages WHERE chat_src='main' AND "
                "msg_no IN (13132,26489,50959,50966) AND length(text)>0 ORDER BY msg_no")]
        finally:
            conn.close()
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gog", type=Path, required=True)
    parser.add_argument("--steam", type=Path, required=True)
    parser.add_argument("--kb", type=Path)
    parser.add_argument("--pe", action="store_true", help="inspect king.exe metadata with pefile")
    args = parser.parse_args()
    result = {}
    if args.pe:
        check_repos()
        candidates = anchors()
        tokens = api_names()
    gog, g, ways, masses = inventory(args.gog)
    steam, s, _, _ = inventory(args.steam)
    result.update(gog=gog, steam=steam)
    if args.pe:
        for name in ("gog", "steam"):
            result[name]["exe"] = binary(getattr(args, name) / "king.exe", candidates, tokens)
    result["env_comparison"] = {}
    for ext in g:
        common = g[ext].keys() & s[ext].keys()
        result["env_comparison"][ext] = {"same_path": len(common),
            "same_sha256": sum(g[ext][p] == s[ext][p] for p in common)}
    if args.kb:
        result["kb_vs_gog"] = compare_kb(args.kb, ways, masses)
    print(json.dumps(result, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
