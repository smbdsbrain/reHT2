"""Сборка Harbor 3 из готового локального набора v3. Художнику нужны только описания слотов."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import tempfile

import import_game
from resource_codec import Bundle, encode, require

ROOT = Path(__file__).resolve().parents[1]
VERSION = "3"
LIBRARY = "reht2.library/1"
BLOBS = {"clips": "wav", "palettes": "rgb"}


def manifest(root):
    return json.loads((root / "set.json").read_bytes())


def object_path(root, row):
    return root / "objects" / (row["sha256"] + import_game.extension(row))


def read_library(stream):
    magic, n = struct.unpack("<4sI", stream.read(8))
    require(magic == b"RHP3" and 0 < n <= 32*1024**2, "Неверная библиотека")
    doc = json.loads(stream.read(n))
    require(doc["schema"] == LIBRARY, "Неизвестная версия библиотеки")
    return doc, 8+n


def read_blob(stream, start, span):
    offset, size = span
    require(0 <= offset and 0 <= size <= 256*1024**2, "Неверный диапазон")
    stream.seek(start+offset)
    data = stream.read(size)
    require(len(data) == size, "Неполный буфер")
    return data


def dimensions(slot):
    w, h = slot["width"], slot["height"]
    require(0 < w <= 8192 and 0 < h <= 8192 and w*h <= 16777216, "Размер текстуры")
    lengths = {"pixels": w*h*(1 if slot["format"] == "index8" else 2)}
    if slot["format"] == "index8":
        lengths["rgb"] = 768
    if "mips" in slot:
        require(w == h and w > 1 and w & (w-1) == 0, "Размер пирамиды")
        lengths["mips"] = (w*h-1)*2//3
    for field in ("pixels", "mips", "rgb"):
        require((field in slot) == (field in lengths) and
                (field not in slot or slot[field][1] == lengths[field]), f"Неверный {field} у {slot['id']}")
    return lengths


def scene_palette(path):
    with path.open("rb") as stream:
        doc, start = read_library(stream)
        data = read_blob(stream, start, doc["palettes"][0]["rgb"])
        require(len(data) == 768, "Нет базовой палитры материалов")
        return [((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3) for r, g, b in zip(
            data[::3], data[1::3], data[2::3])]


def repaint(stream, role, art, colors):
    doc, start = read_library(stream)
    library = Bundle(LIBRARY)
    library.index = doc
    # Fresh body. Only these non-image buffers may be read from the base library.
    palette = None
    for group, field in BLOBS.items():
        for item in doc.get(group, []):
            data = (art.menu_palette() if role == "libraries/load" and group == "palettes"
                    else read_blob(stream, start, item[field]))
            item[field] = library.add(data)
            if group == "palettes" and palette is None:
                palette = data
    for item in doc.get("masks", []):
        w, h = item["width"], item["height"]
        require(0 < w <= 8192 and 0 < h <= 8192 and w*h <= 16777216, "Размер спрайта")
        item["spans"] = library.add(art.sprite_spans(item["id"], item["format"], w, h, palette))
    # SceneElement uses the last material bound to a keyed surface, including its palette index.
    keys = {m["image"]: colors[m.get("color", 0)] for m in doc.get("materials", []) if "image" in m}
    for i, slot in enumerate(doc.get("images", [])):
        sizes = dimensions(slot)
        buffers = art.paint(role, slot["id"], slot["format"], slot["width"], slot["height"],
                            "mips" in sizes, palette if "rgb" in sizes else None, keys.get(i, 0))
        require(sizes == {k: len(v) for k, v in buffers.items()}, f"Неверные размеры {slot['id']}")
        for field in sizes:
            slot[field] = library.add(buffers[field])
    return library.pack()


def check_base(root):
    doc = manifest(root)
    require(doc["schema"] == "reht2.set/3" and doc["id"] in ("steam", "gog", "cd"),
            "Нужен готовый импорт v3")
    import_game.verify_package(root, doc["id"])
    missing = import_game.missing_startup_roles(doc["objects"])
    require(not missing, "Для запуска не хватает " + ", ".join(missing))
    return doc["objects"]


def build(base, rows, out):
    import harbor_art
    colors = scene_palette(object_path(base, rows["libraries/common/common"]))
    require(not out.exists(), "Каталог уже существует. Выберите новый --out")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent, prefix=".harbor-") as tmp:
        stage = Path(tmp) / "harbor"
        (stage / "objects").mkdir(parents=True)
        result = {}
        for role, source in rows.items():
            row = {k: source[k] for k in ("category", "codec", "size", "sha256")}
            src = object_path(base, row)
            if row["codec"] == LIBRARY:
                with src.open("rb") as stream:
                    data = repaint(stream, role, harbor_art, colors)
                row.update(sha256=hashlib.sha256(data).hexdigest(), size=len(data))
                object_path(stage, row).write_bytes(data)
            else:
                shutil.copyfile(src, object_path(stage, row))
            result[role] = row
        doc = dict(schema="reht2.set/3", api=1, id="harbor", provider="compiled", version=VERSION, objects=result)
        (stage / "set.json").write_bytes(encode(doc)+b"\n")
        stats = verify(stage, base, rows)
        stage.rename(out)
    return stats


def audit_library(path, stats=None):
    """Compare by logical buffer, independent of changed packing offsets."""
    with path.open("rb") as stream:
        doc, start = read_library(stream)
        for group, field in BLOBS.items():
            for record in doc.get(group, []):
                record[field] = hashlib.sha256(read_blob(stream, start, record[field])).hexdigest()
        images = []
        for mask in doc.get("masks", []):
            data = read_blob(stream, start, mask.pop("spans"))
            images.append({"spans": hashlib.sha256(data).digest()})
            if stats is not None:
                stats["sprites"] += 1
        for slot in doc.get("images", []):
            hashes = {}
            for field in dimensions(slot):
                data = read_blob(stream, start, slot.pop(field))
                hashes[field] = hashlib.sha256(data).digest()
            images.append(hashes)
            if stats is not None:
                stats["textures"] += 1
                stats["mipChains"] += int("mips" in hashes)
                stats["formats"][slot["format"]] = stats["formats"].get(slot["format"], 0)+1
        return doc, images


def verify(out, base=None, rows=None):
    count, size = import_game.verify_package(out, "harbor", authored_version=VERSION)
    result = manifest(out)["objects"]
    require(not import_game.missing_startup_roles(result), "Неполный набор v3")
    require(rows is None or rows.keys() == result.keys(), "Изменился состав набора")
    stats = dict(files=count, bytes=size, libraries=0, textures=0, sprites=0, mipChains=0, formats={})
    for key, row in result.items():
        path = object_path(out, row)
        if rows is not None:
            ref = rows[key]
            require((ref["codec"], ref["category"]) == (row["codec"], row["category"]), key)
            if row["codec"] != LIBRARY:
                require(ref["sha256"] == row["sha256"], f"Изменились данные {key}")
        if row["codec"] == LIBRARY:
            stats["libraries"] += 1
            doc, images = audit_library(path, stats)
            if rows is not None:
                original, before = audit_library(object_path(base, ref))
                if key == "libraries/load":
                    require(doc["palettes"][0].pop("rgb") != original["palettes"][0].pop("rgb"),
                            "Прежняя палитра меню")
                require(doc == original, f"Изменились связи или нетекстурные данные {key}")
                slots = doc.get("masks", []) + doc.get("images", [])
                for slot, old, new in zip(slots, before, images):
                    for field in ("pixels", "mips", "spans", "rgb"):
                        require(field not in old or old[field] != new[field],
                                f"Совпали {key} {slot['id']} {field}")
    require(stats["textures"] > 0, "Пакет без текстур")
    stats["compared"] = rows is not None
    return stats


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, help="импортированный пакет v3, например .local/sets-v3/steam")
    parser.add_argument("--out", type=Path, default=ROOT / "sets/harbor")
    parser.add_argument("--verify", action="store_true", help="проверить пакет, с --base сравнить каждый слот")
    args = parser.parse_args()
    if not args.verify and not args.base:
        parser.error("для сборки нужен --base")
    try:
        if args.base:
            require(args.base.resolve() not in args.out.resolve().parents, "Выход внутри исходного набора")
        rows = check_base(args.base) if args.base else None
        stats = verify(args.out, args.base, rows) if args.verify else build(args.base, rows, args.out)
    except (OSError, ValueError, ImportError, KeyError, TypeError, IndexError, struct.error) as error:
        parser.error(str(error))
    print(json.dumps(stats, sort_keys=True))


if __name__ == "__main__":
    main()
