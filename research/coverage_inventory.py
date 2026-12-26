"""Rebuild the public coverage index from two owner-supplied installations.

Only symbolic identifiers, counts and cross-edition equality leave this process.
The walk checks framing, not the meaning of arbitrary B3D payloads.
"""
import argparse
import hashlib
import json
import os
from collections import Counter
from pathlib import Path
import struct

TARGET = Path(__file__).resolve().parents[1] / "coverage" / "inventory.json"


def require(condition, msg):
    if not condition:
        raise ValueError(msg)


def b3d(file,uses=None):
    """Audit the framing of trusted local B3D data. No meshes or textures are emitted."""
    raw = file.read_bytes()
    sig, words, base, n, start, size, materials = struct.unpack_from("<4s6I", raw)
    require(sig == b"b3d\0" and words*4 == len(raw) and base == 6 and
            base+n == start and start+size == words and 8*materials+1 == n, file.name)
    offset = start*4
    records = []

    def advance(count):
        nonlocal offset
        offset += count*4
        require(offset <= len(raw), (file.name, "bounds", offset))

    def number():
        x, = struct.unpack_from("<I", raw, offset)
        advance(1)
        return x

    def label():
        s = raw[offset:offset+32].split(b"\0", 1)[0].decode("ascii", "replace")
        advance(8)
        return s

    def marker():
        while True:
            x = number()
            if x not in (444, 666):
                return x

    def visit(depth):
        require(depth < 96, "depth")
        at = offset-4
        name, kind = label(), number()
        children = 0
        if kind in (0, 1, 18, 25, 27, 30):
            advance({0: 11, 1: 16, 18: 20, 25: 22, 27: 9, 30: 18}[kind])
        elif kind in (2, 3, 4, 5, 9, 10, 11, 19, 21, 22, 24, 26, 33, 39):
            advance({2: 8, 3: 4, 4: 20, 5: 12, 9: 8, 10: 8, 11: 8, 19: 0, 21: 6,
                     22: 8, 24: 13, 26: 13, 33: 22, 39: 9}[kind])
            children = number()
        elif kind in (6, 7, 36, 37):
            advance(20 if kind in (6, 36) else 12)
            stride = 5
            if kind >= 36:
                fmt = number()
                stride += (fmt >> 8)*2 + (3 if fmt & 255 in (1, 2) else 1)
            advance(number()*stride)
            children = number()
        elif kind in (8, 28, 35):
            advance({8: 4, 28: 7, 35: 6}[kind])
            for _ in range(number()):
                fmt = number()
                advance(2)
                material = number()
                stride = 2 if kind == 28 else 1
                if fmt & 2:
                    stride += 2*(1 + ((fmt >> 8) & 255))
                if kind != 28 and fmt & 48 == 48:
                    stride += 1 if fmt & 1 else 3
                count = number()
                if uses is not None:
                    require(count>=3 and material<len(uses), (file, material, count))
                    uses[material]+=count-2
                advance(count*stride)
        elif kind in (12, 13, 14, 15, 16, 17, 40):
            advance({12: 10, 13: 6, 14: 10, 15: 6, 16: 14, 17: 14, 40: 22}[kind])
            advance(number())
        elif kind == 29:
            advance(4)
            advance(5+number())
            children = number()
        elif kind == 20:
            advance(4)
            count = number()
            advance(2)
            advance(number()+3*count)
        elif kind == 23:
            advance(2)
            advance(number())
            for _ in range(number()):
                advance(3*number())
        elif kind == 31:
            advance(6)
            advance(8+2*number())
        elif kind == 34:
            advance(5)
            advance(4*number())
        else:
            raise ValueError((file.name, at, name, kind))
        records.append((depth, name, kind, at))
        for _ in range(children):
            require(marker() == 333, (file.name, "child", at, name, kind, offset))
            visit(depth+1)
        require(marker() == 555, (file.name, "close", at, name, kind, offset))

    require(number() == 111, "start")
    while (tag := marker()) == 333:
        visit(0)
    require(tag == 222 and offset == len(raw), (file.name, "trailer", offset, tag))
    return records, materials


def chunks(data):
    pos = 0
    while pos < len(data):
        tag, size = struct.unpack_from("<4sI", data, pos)
        pos += 8
        end = pos + size
        pos += (size + 3) & ~3
        require(pos <= len(data), (tag, size))
        yield tag.decode("ascii"), data[end-size:end]


def way(file):
    rooms = []
    tower = dict(chunks(file.read_bytes()))["WTWR"]
    for tag, room in chunks(dict(chunks(tower))["GDAT"]):
        name, segments, nodes = None, 0, []
        for field, value in chunks(room):
            if field == "RNAM":
                name = value.rstrip(b"\0").decode("ascii")
            elif field == "RNOD":
                nodes.append(dict(chunks(value))["NNAM"].rstrip(b"\0").decode("ascii"))
            elif field == "RSEG":
                segments += 1
        require(name is not None, (file, tag))
        rooms.append([name, segments, nodes])
    return rooms


def sha(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024*1024), b""):
            digest.update(block)
    return digest.digest()


def index(folder):
    result = {}
    for path in folder.rglob("*"):
        if path.suffix.lower() not in {
                ".b3d", ".way", ".res", ".ovl", ".raw", ".tech", ".fon", ".sft", ".bne", ".cnf"}:
            continue
        key = path.relative_to(folder).as_posix().lower()
        require(key not in result, key)
        result[key] = path
    return result


def build(gog, steam, kb):
    def read(key):
        return json.loads((kb / "game_kb" / "data" / (key + ".json")).read_text("utf8"))

    a, b = index(gog), index(steam)
    require(a.keys() == b.keys(), a.keys() ^ b.keys())
    data = {"schema": 1, "b3d": {}, "way": {}, "packs": [], "tech": [], "kb": {}}
    for path in sorted(a):
        equal = sha(a[path]) == sha(b[path])
        if path.endswith((".b3d", ".way", ".tech")):
            require(equal, ("split inventory by edition", path))
        key = path.rsplit(".", 1)[0].replace("/", ".").upper()
        if path.endswith(".b3d"):
            records, materials = b3d(a[path])
            roots = []
            for depth, name, kind, _ in records:
                if not depth:
                    roots.append([name, kind, 0])
                roots[-1][2] += 1
            data["b3d"][key] = dict(materials=materials, roots=roots,
                                    kinds=dict(sorted(Counter(r[2] for r in records).items())))
        elif path.endswith(".way"):
            data["way"][key] = way(a[path])
        elif not path.endswith(".tech"):
            data["packs"].append([path, equal])
    raw = a["vehicle.tech"].read_bytes()
    count, = struct.unpack_from("<I", raw, 25)
    rig = read("vehicle_rig")
    slots = read("vehicles")["techs"]
    require(count <= len(slots) and 57+count*2416 <= len(raw), count)
    for i, car in enumerate(slots[:count]):
        pos = 57+2416*i+2342
        node = raw[pos:pos+32].split(b"\0")[0].decode("ascii")
        require(i == car["_slot"] and node == car["car_node"] and node in rig, (i, node))
        data["tech"].append([node, car["name"], car["category"], car["cockpit_space_name"],
                             car["prefix_cab"], len(rig[node]["modules"]), len(rig[node]["wheels"])])
    require(set(rig) == {row[0] for row in data["tech"]}, "rig coverage")
    for topic, fields in [("evehicles", ["class", "color"]), ("dealers", []),
                          ("cargo", ["carriers"]), ("upgrades", []), ("messages", [])]:
        data["kb"][topic] = [[item["id"], *(item[f] for f in fields)] for item in read(topic)]
    data["kb"]["roles"] = [[item["role"]] for item in read("names")]
    data["kb"]["weather"] = [[key] for key in read("params")["weather_presets"]]
    grip = read("surface_grip")
    cols = len(grip["load_coeff_Fx_A"])
    require(cols == len(grip["load_coeff_Fy_B"]), "grip")
    data["kb"]["grip"] = []
    for row, values in grip["grip_cap_by_condition"].items():
        require(len(values) == cols, row)
        data["kb"]["grip"].extend([[row, i] for i in range(cols)])
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="explicitly update inventory.json")
    args = parser.parse_args()
    roots = []
    for key in ("HT2_GOG", "HT2_STEAM", "RIGNROLL"):
        if not os.getenv(key) or not Path(os.environ[key]).is_dir():
            parser.error(key + " must point to a local directory")
        roots.append(Path(os.environ[key]))
    data = build(*roots)
    # One line per scene, so updates to a single file are easy to isolate.
    compact = lambda x: json.dumps(x, ensure_ascii=False, separators=(",", ":"))
    lines = []
    for key, value in data.items():
        if isinstance(value, dict):
            value_text = "{\n" + ",\n".join("    "+compact(k)+":"+compact(v)
                                            for k, v in value.items()) + "\n  }"
        else:
            value_text = compact(value)
        lines.append("  " + compact(key) + ":" + value_text)
    result = "{\n" + ",\n".join(lines) + "\n}\n"
    if args.write:
        TARGET.parent.mkdir(exist_ok=True)
        TARGET.write_bytes(result.encode("utf8"))
    elif TARGET.read_text("utf8") != result:
        parser.error("inventory drift, review identifiers and existing results before --write")
    print("inventory verified", len(data["b3d"]), "B3D", len(data["way"]), "WAY",
          len(data["packs"]), "packs", len(data["tech"]), "TECH")


if __name__ == "__main__":
    main()
