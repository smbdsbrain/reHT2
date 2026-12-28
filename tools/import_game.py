"""Импорт собственных игровых данных reHT2. Python 3.9+, без внешних модулей."""
import argparse
from dataclasses import dataclass
import hashlib
import json
import math
import os
from pathlib import Path
import re
import stat
import struct
import subprocess
import tempfile


DATA_DIRS = {"COMMON", "ENV", "MENV", "MTB", "MTR"}
VIDEO_DIRS = {"MOVIE", "MOVIES", "VIDEO"}
VIDEO_NAMES = {"kotr.avi", "kotrdemo.avi", "kotrnewgame.avi"}
TRACK_FORMATS = {".wav", ".mid", ".mp3"}
DIRECTORIES = DATA_DIRS | VIDEO_DIRS | {"MUSIC"}
EXTENSIONS = {".b3d", ".res", ".way", ".raw", ".cnf", ".sch", ".ovl"}
ROOT_FILES = """vehicle.tech merchandise.sch evehicles.sch etrashboxes.sch restable.sch
vd.sch names.sch ms.sch weather.ini truck.ini menu.fon large.fon menublk.fon
matrix.fon matrix1.fon matrix2.fon icon.fon load.res
kmjin.ini load.ovl d1.sft menu.sft mess.txt rnrnfo.scq
trbn.bne trirr.bne trml.bne trmm.bne trp.bne trw.bne trw1.bne""".split()
REQUIRED = {"vehicle.tech", "merchandise.sch", "common/trucks.b3d",
            "common/common.res", "env/bf.way", "env/bf.b3d", "env/bf.res"}
BLOCK = 2048
LIMIT = 2 * 1024**3


@dataclass(frozen=True)
class Entry:
    name: str
    size: int
    source: Path
    offset: int = 0


def require(ok, message):
    if not ok:
        raise ValueError(message)


def supported(folder, name):
    if not folder:
        return name.lower() in ROOT_FILES or name.lower() in VIDEO_NAMES
    if folder.upper() in VIDEO_DIRS:
        return name.lower() in VIDEO_NAMES
    if folder.upper() == "MUSIC":
        return Path(name).suffix.lower() in TRACK_FORMATS and not any(c in name for c in "/\\:\0")
    if not re.fullmatch(r"[a-zA-Z0-9_][a-zA-Z0-9_-]*\.[a-zA-Z0-9]+", name):
        return False
    return (folder.upper() in DATA_DIRS and Path(name).suffix.lower() in EXTENSIONS
            and not re.fullmatch(r"CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9]", Path(name).stem.upper()))


def local_file(p):
    info = p.lstat()
    require(not stat.S_ISLNK(info.st_mode) and not getattr(info, "st_file_attributes", 0) & 1024,
            f"Ссылка вместо игрового файла или папки — {p}")
    return info


def directory(root, folder=""):
    for path in root.iterdir():
        if not folder and path.name.upper() in DIRECTORIES:
            require(stat.S_ISDIR(local_file(path).st_mode), f"Ожидался каталог {path}")
            yield from directory(path, path.name)
        elif supported(folder, path.name):
            info = local_file(path)
            require(stat.S_ISREG(info.st_mode), f"Ожидался обычный файл {path}")
            yield Entry((folder + "/" if folder else "") + path.name, info.st_size, path)


def u32(record, i):
    return struct.unpack_from("<I", record, i)[0]


def joliet(source):
    # The Russian 8.0 CD uses truncated DOS aliases in the primary volume.
    # Read its Joliet tree directly. No mount, autorun, installer or SDK.
    limit = source.stat().st_size
    with source.open("rb") as stream:
        def read(at, size):
            require(at <= limit and 0 <= size <= limit - at, "Блок вне образа диска")
            stream.seek(at)
            data = stream.read(size)
            require(len(data) == size, "Образ обрезан")
            return data

        def records(entry, folder=""):
            offset, length = u32(entry, 2) * BLOCK, u32(entry, 10)
            require(0 < length <= 2**20, "Неверная длина оглавления")
            data = read(offset, length)
            i = 0
            while i < length:
                size = data[i]
                if not size:
                    i += BLOCK - i % BLOCK
                    continue
                row = data[i:i+size]
                require(len(row) == size and size >= 34 and 33 + row[32] <= size, "Ошибка каталога ISO")
                i += size
                raw = row[33:33+row[32]]
                if raw in (b"\x00", b"\x01"):
                    continue
                name = raw.decode("utf-16be").removesuffix(";1")
                if row[25] & 2:
                    if not folder and name.upper() in DIRECTORIES:
                        yield from records(row, name)
                elif supported(folder, name):
                    at, size = u32(row, 2) * BLOCK, u32(row, 10)
                    require(not (row[25] & 128 or row[1] or row[26] or row[27]) and at + size <= limit,
                            f"Неподдерживаемые блоки ISO у {name}")
                    yield Entry((folder + "/" if folder else "") + name, size, source, at)

        for i in range(16, 48):
            block = read(i * BLOCK, BLOCK)
            require(block[1:7] == b"CD001\x01", "Ожидается ISO 9660 с Joliet")
            if block[0] == 255:
                break
            if block[0] == 2 and block[88:91] in (b"%/@", b"%/C", b"%/E"):
                require(block[128:130] == b"\x00\x08", "Нестандартный размер сектора")
                yield from records(block[156:190])
                return
        raise ValueError("Нет оглавления Joliet. Укажите установленный каталог или смонтированный диск.")


def inventory(root):
    entries = {}
    for item in (directory(root) if root.is_dir() else joliet(root)):
        key = item.name.lower()
        require(key not in entries, f"Две версии файла {key}")
        require(0 < item.size <= 256 * 1024**2 and len(entries) < 4096, f"Неверный размер или число файлов у {key}")
        entries[key] = item
    missing = REQUIRED - entries.keys()
    require(not missing, "Не найдены игровые данные — " + ", ".join(sorted(missing)))
    require(sum(item.size for item in entries.values()) <= LIMIT, "Объём данных больше 2 ГиБ")
    return entries


def copy_item(item, root):
    dest = root / item.name
    dest.parent.mkdir(parents=True, exist_ok=True)
    total = item.size
    digest = hashlib.sha256()
    with item.source.open("rb") as src, dest.open("xb") as out:
        src.seek(item.offset)
        while total:
            chunk = src.read(min(total, 1024**2))
            require(chunk, f"Преждевременный конец {item.name}")
            digest.update(chunk)
            out.write(chunk)
            total -= len(chunk)
    return digest.hexdigest()


def set_manifest(edition):
    require(edition in ("steam", "gog", "cd"), "Неизвестная редакция")
    return (f"reht2-set\t1\nengine\t1\nid\t{edition}\nversion\t1\nprovider\t{edition}\n").encode()


def category(alias, compiled=False):
    ext = Path(alias).suffix
    if ext in TRACK_FORMATS:
        return "music"
    if compiled and ext in (".avi", ".bne"):
        return "video"
    if alias in ("truck.ini", "kmjin.ini"):
        return "settings"
    if alias in ("merchandise.sch", "restable.sch"):
        return "economy"
    if alias in ("vehicle.tech", "evehicles.sch", "vd.sch", "common/trucks.b3d"):
        return "vehicles"
    return {".way": "map", ".raw": "terrain", ".b3d": "geometry", ".res": "materials",
            ".fon": "font", ".sft": "ui", ".txt": "locale", ".ini": "climate"}.get(ext, "scenario")


def vehicle_table(data):
    """Import the two typed tables. Discard local cache paths, timestamps and inactive slots."""
    layout = Path(__file__).resolve().parents[1] / "include/reht2/formats/vehicle_fields.hpp"
    fields = {"VEHICLE": [], "PROP": []}
    for line in layout.read_text(encoding="utf8").splitlines():
        if line.startswith("//"):
            continue
        match = re.fullmatch(r"RHT_(VEHICLE|PROP)\(\w+, (\w+), (\w+), (\d+)\)", line)
        require(match, "Ошибка схемы техники")
        table, key, kind, count = match.groups()
        code = dict(F32="f", I32="i", I16="h", PAD="x", TEXT="s")[kind]
        fields[table].append((key, kind, struct.Struct("<"+count+code)))

    def read_rows(offset, table, capacity):
        stride, active, *starts = struct.unpack_from("<9I", data, offset)
        require(stride == sum(fmt.size for _, _, fmt in fields[table]), "Неверный размер записи техники")
        require(0 < active <= capacity and starts == sorted(starts) and starts[0] == 0
                and starts[-1] == active, "Неверные границы классов техники")
        offset += 36
        rows = []
        for i in range(active):
            pos = offset + stride*i
            row = {}
            for key, kind, fmt in fields[table]:
                values = fmt.unpack_from(data, pos)
                pos += fmt.size
                if kind == "PAD":
                    continue
                if kind == "TEXT":
                    text = values[0].split(b"\0", 1)[0]
                    require(len(text) < fmt.size, f"Длинное поле {key}")
                    row[key] = text.decode("cp1251")
                elif key in ("fuelTimeEndurance","loadedTankTime","topSpeedTankTime") and not math.isfinite(values[0]):
                    # Unpowered vehicles use undefined and unbounded durations.
                    row[key] = None if math.isnan(values[0]) else ("infinite" if values[0] > 0 else "-infinite")
                else:
                    require(all(map(math.isfinite, values)), f"Неконечное поле {key}")
                    row[key] = values[0] if len(values) == 1 else values
            rows.append(row)
        return dict(classes=starts, records=rows), offset + stride*capacity

    path_size = u32(data, 0)
    require(path_size < 200, "Неверный заголовок техники")
    vehicles, pos = read_rows(8+path_size, "VEHICLE", 80)
    props, end = read_rows(pos+4*len(vehicles["records"]), "PROP", 35)
    require(end == len(data), "Неверный хвост таблицы техники")
    return dict(schema="reht2.vehicles/1", vehicles=vehicles, props=props)


def format_registry():
    layout = Path(__file__).resolve().parents[1] / "include/reht2/formats/resources.inc"
    # The historical P7 CLI distribution contains only this script and uses --legacy.
    if not layout.is_file():
        return {}
    lines = re.findall(r'REHT2_RESOURCE\("([^"]+)", "([^"]+)", "([^"]+)", "([^"]+)"\)',
                       layout.read_text(encoding="utf8"))
    return {ext: (role, codec, suffix) for role, ext, codec, suffix in lines}


REGISTRY = format_registry()
FORMATS = {ext: codec for ext, (_, codec, _) in REGISTRY.items()}
SUFFIXES = {codec: suffix for _, codec, suffix in REGISTRY.values()}
ROLES = {role: ext for ext, (role, _, _) in REGISTRY.items()}


def logical_id(alias):
    stem, _, ext = alias.rpartition(".")
    return REGISTRY["."+ext][0]+"/"+stem


def source_alias(key):
    role, _, stem = key.partition("/")
    require(role in ROLES and stem and "." not in stem, f"Неверный ключ {key}")
    return stem+ROLES[role]


def extension(row):
    return SUFFIXES[row["codec"]] if "codec" in row else ".bin"


def compiler_path(explicit):
    root = Path(__file__).resolve().parents[1]
    exe = "reht2.exe" if os.name == "nt" else "reht2"
    candidates = [Path(explicit)] if explicit else [
        root / "bin" / exe, root / "build/Linux/enhanced" / exe,
        *(root / ("build/Windows/enhanced-" + arch) / "Release" / exe for arch in ("x64", "x86"))]
    for path in candidates:
        if path.is_file():
            return path.resolve()
    raise ValueError("Соберите reht2 или укажите установленный файл через --engine")


def import_tables(entries, stage, compiler):
    # Feed the existing game readers once. No game code or import tool is loaded from the input.
    names = sorted(n for n in entries if Path(n).suffix in (".way", ".sch", ".cnf"))
    with tempfile.TemporaryDirectory(dir=stage) as folder:
        for name in names:
            e = entries[name]
            require(e.size <= 16*1024**2, f"Слишком большая таблица {name}")
            copy_item(Entry(name, e.size, e.source, e.offset), Path(folder))
        proc = subprocess.run([compiler, "--import-tables"], cwd=folder, capture_output=True,
                              input=("\n".join(names)+"\n").encode("ascii"), timeout=180)
        require(not proc.returncode, "Ошибка импорта таблиц " + proc.stderr[-600:].decode("utf8","replace"))
        lines = proc.stdout.splitlines()
        require(len(lines) == len(names), "Неполный вывод импортёра таблиц")
        return {name: json.loads(line) for name, line in zip(names, lines)}


STEAM_APP = "4487840"


def steam_build(root):
    """Use only the manifest belonging to this common/<installdir>, never another library."""
    if root.parent.name.lower() != "common" or root.parent.parent.name.lower() != "steamapps":
        return None
    path = root.parent.parent / f"appmanifest_{STEAM_APP}.acf"
    if not path.is_file():
        return None
    require(path.stat().st_size <= 2**20, "Слишком большой манифест Steam")
    data = path.read_text(encoding="utf-8-sig")
    # Read the AppState fields, before nested depot and user configuration sections.
    fields = {k.lower(): v for k, v in re.findall(r'"([^"]+)"\s*"([^"]*)"', data.partition("{")[2].split("{", 1)[0])}
    if fields.get("installdir", "").casefold() != root.name.casefold():
        return None
    build = fields.get("buildid", "")
    require(fields.get("appid") == STEAM_APP and re.fullmatch(r"[1-9]\d{0,18}", build),
            "Неверный AppID или BuildID в манифесте Steam")
    require(fields.get("stateflags", "4") == "4", "Дождитесь окончания обновления Steam")
    return build


def package(entries, stage, edition, compiler=None, *, build=None):
    # No source paths, executable files or profiles in the package. Object names are derived, never supplied.
    folder = stage / "objects"
    folder.mkdir(parents=True)
    records = {}
    tables = import_tables(entries, stage, compiler) if compiler else {}
    pending = stage / "pending"
    tracks = {name: f"music/track{i:04d}"+Path(name).suffix
              for i, name in enumerate(sorted(k for k in entries if k.startswith("music/")))}
    for alias, item in sorted(entries.items(), key=lambda pair: pair[1].offset):
        if compiler and alias.startswith("music/"):
            alias = tracks[alias]
        if compiler and alias.endswith(".avi"):
            alias = Path(alias).name
        if compiler and alias == "rnrnfo.scq":
            # Installation metadata. No runtime consumer.
            continue
        table = tables.pop(alias, None)
        digest = ""
        if table is None:
            digest = copy_item(Entry("pending", item.size, item.source, item.offset), stage)
        row = dict(category=category(alias, bool(compiler)), size=item.size, sha256=digest)
        if compiler and table is None and alias != "vehicle.tech":
            if __package__:
                from .resource_codec import compile_asset
            else:
                from resource_codec import compile_asset
            ext = Path(alias).suffix
            require(ext in FORMATS and ext not in (".way", ".sch", ".cnf"), "Нет конвертера " + alias)
            try:
                encoded = compile_asset(ext, pending.read_bytes())
            except (ValueError, KeyError, IndexError, struct.error) as error:
                raise ValueError(f"{alias} — {error}") from error
            pending.write_bytes(encoded)
            digest = hashlib.sha256(encoded).hexdigest()
            row.update(codec=FORMATS[ext], size=len(encoded), sha256=digest, sourceSize=item.size)
        if alias == "vehicle.tech":
            require(item.size <= 2 * 1024**2, "Слишком большая таблица техники")
            table = vehicle_table(pending.read_bytes())
        if table is not None:
            require(table["schema"] == FORMATS[Path(alias).suffix], "Неверная схема " + alias)
            encoded = (json.dumps(table, ensure_ascii=False, sort_keys=True, separators=(",", ":"))+"\n").encode()
            pending.write_bytes(encoded)
            digest = hashlib.sha256(encoded).hexdigest()
            row.update(codec=table["schema"], size=len(encoded), sha256=digest, sourceSize=item.size)
        if not compiler and row["category"] == "settings" and item.size <= 128 * 1024:
            try:
                row["text"] = pending.read_bytes().decode("cp1251")
            except UnicodeDecodeError:
                pass  # Preserve opaque bytes of non-standard installations.
        target = folder / (digest + extension(row))
        if "text" in row or target.exists():
            pending.unlink()
        else:
            pending.rename(target)
        key = logical_id(alias) if compiler else alias
        require(key not in records, f"Две версии ресурса {key}")
        records[key] = row
    doc = dict(schema="reht2.set/3" if compiler else "reht2.set/2", api=1, id=edition, version="1", provider=edition, objects=records)
    if build:
        doc.update(version=build, steam={"appId": STEAM_APP, "buildId": build})
    (stage / "set.json").write_bytes((json.dumps(doc, sort_keys=True, indent=2, ensure_ascii=False)+"\n").encode())


def verify_object(file, codec):
    if file.suffix == ".rpk":
        with file.open("rb") as stream:
            header = stream.read(8)
            require(len(header) == 8, "Неполный заголовок RPK")
            magic, n = struct.unpack("<4sI", header)
            require(magic == b"RHP3" and 0 < n <= 32*1024**2, "Неверный заголовок RPK")
            index = stream.read(n)
            require(len(index) == n, "Неполный индекс RPK")
            doc = json.loads(index)
    elif file.suffix == ".json":
        require(file.stat().st_size <= 16*1024**2, "Слишком большая таблица JSON")
        doc = json.loads(file.read_bytes())
    else:
        with file.open("rb") as stream:
            head = stream.read(12)
        signatures = {".avi": head[:4] == b"RIFF" and head[8:12] == b"AVI ",
                      ".wav": head[:4] == b"RIFF" and head[8:12] == b"WAVE",
                      ".mid": head[:4] == b"MThd",
                      ".mp3": head[:3] == b"ID3" or (len(head) > 1 and head[0] == 255 and head[1] & 224 == 224)}
        require(signatures.get(file.suffix), "Неверное содержимое мультимедиа")
        return
    require(isinstance(doc, dict) and doc.get("schema") == codec, "Другая схема объекта " + file.name)


def missing_startup_roles(objects):
    required = {"settings/kmjin", "settings/truck", "strings/mess", "libraries/load",
                "layers/load", "fonts/menu", "fonts/large"}
    return sorted(required.difference(objects))


def verify_package(dest, edition, *, authored_version=None):
    path = dest / "set.json"
    info = local_file(path)
    require(stat.S_ISREG(info.st_mode) and info.st_size <= 4 * 1024**2, "Некорректный set.json")
    doc = json.loads(path.read_text(encoding="utf8"))
    compiled = doc["schema"] == "reht2.set/3"
    provider = "compiled" if authored_version else edition
    if "steam" in doc:
        require(compiled and provider == "steam" and isinstance(doc["version"], str) and
                re.fullmatch(r"[1-9][0-9]{0,18}", doc["version"]) and
                doc["steam"] == {"appId": STEAM_APP, "buildId": doc["version"]}, "Неверная сборка Steam")
    version = doc["version"] if "steam" in doc else (authored_version or "1")
    require((compiled or (not authored_version and doc["schema"] == "reht2.set/2")) and doc["api"] == 1
            and doc["version"] == version and doc["id"] == edition
            and doc["provider"] == provider, "Несовместимый набор")
    rows = doc["objects"]
    if compiled:
        require(isinstance(rows, dict), "Ожидается список ресурсов")
        rows = {source_alias(key): row for key, row in rows.items()}
    require(isinstance(rows, dict) and REQUIRED <= rows.keys() and len(rows) <= 4096, "Неполная опись")
    folder = dest / "objects"
    require(stat.S_ISDIR(local_file(folder).st_mode), "Нет объектов")
    objects = {}
    total = 0
    for alias, row in rows.items():
        parent, _, name = alias.rpartition("/")
        require(alias == alias.lower() and alias == (parent + "/" if parent else "") + name
                and supported(parent, name) and category(alias, compiled) == row["category"], "Неизвестная запись")
        digest, size = row["sha256"], row["size"]
        require(re.fullmatch(r"[a-f0-9]{64}", digest) and 0 < size <= 256 * 1024**2, "Ошибка записи")
        typed = "codec" in row
        schema = FORMATS.get(Path(alias).suffix) if compiled or alias == "vehicle.tech" else None
        require(not compiled or (typed and "text" not in row), f"Нет преобразования {alias}")
        require(row.get("codec") == schema and typed == bool(schema), f"Неверный формат {alias}")
        if typed and not authored_version:
            require(0 < row["sourceSize"] <= 256 * 1024**2, f"Размер источника {alias}")
        total += row["sourceSize"] if typed and not authored_version else size
        require(total <= LIMIT, "Слишком большой набор")
        if "text" in row:
            require(row["category"] == "settings" and size <= 128 * 1024, "Ошибка настроек")
            raw = row["text"].encode("cp1251")
            require(len(raw) == size and hashlib.sha256(raw).hexdigest() == digest, f"Изменился {alias}")
        else:
            file = folder / (digest + extension(row))
            info = local_file(file)
            require(stat.S_ISREG(info.st_mode) and info.st_size == size, f"Ошибка размера {alias}")
            if file.name in objects:
                require(objects[file.name] == schema, f"Две схемы одного объекта {alias}")
            else:
                objects[file.name] = schema
                check = hashlib.sha256()
                with file.open("rb") as stream:
                    for part in iter(lambda: stream.read(1024**2), b""):
                        check.update(part)
                require(check.hexdigest() == digest, f"Изменился {alias}")
                if compiled:
                    verify_object(file, schema)
    require(objects.keys() == {p.name for p in folder.iterdir()}, "Опись объектов изменилась")
    return len(rows), total


def install(root, dest, edition, dry_run=False, legacy=False, compiler=None, *, v2=False,
            expected_build=None, playable=False):
    root, dest = root.resolve(strict=True), dest.absolute()
    require(not dest.is_symlink() and not dest.exists(), f"Каталог назначения уже существует — {dest}")
    require(root not in dest.resolve().parents and dest.resolve() != root, "Выберите папку вне установки игры")
    build = steam_build(root) if edition == "steam" and not (legacy or v2) else None
    require(expected_build is None or expected_build == build, "Сборка Steam изменилась. Обновите список")
    entries = inventory(root)
    require(not (legacy and v2), "Выберите одну версию пакета")
    if playable:
        missing = missing_startup_roles({logical_id(k) for k in entries if Path(k).suffix in FORMATS})
        require(not missing, "Не хватает файлов для запуска — " + ", ".join(source_alias(k) for k in missing))
    if not dry_run and not legacy and not v2:
        require(REGISTRY, "Для v3 нужен комплект импортёра из компонента Engine")
        compiler = compiler_path(compiler)
    else:
        compiler = None
    if not dry_run:
        dest.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
            stage = Path(tmp) / "game"
            if legacy:
                files = {item.name: copy_item(item, stage) for item in sorted(entries.values(), key=lambda e:e.offset)}
                report = {"edition": edition, "files": files}
                (stage / "reht2-local.json").write_text(json.dumps(report, sort_keys=True, indent=2)+"\n", encoding="utf8")
                (stage / "set.tsv").write_bytes(set_manifest(edition))
            else:
                package(entries, stage, edition, compiler, build=build)
                summary = verify_package(stage, edition)
                if playable:
                    subprocess.run([compiler, "--sets", tmp, "--set", edition, "--check-set", "--profile",
                                    Path(tmp) / "probe"], check=True, timeout=120, stdout=subprocess.DEVNULL)
                if build:
                    require(steam_build(root) == build, "Сборка Steam изменилась во время импорта")
            require(not dest.exists() and not dest.is_symlink(), "Место назначения уже занято")
            stage.rename(dest)
    if not dry_run and not legacy:
        return summary
    return len(entries), sum(f.size for f in entries.values())


def verify(dest, edition):
    if (dest / "set.json").exists():
        return verify_package(dest, edition)
    manifest = dest / "set.tsv"
    if manifest.exists():
        status = local_file(manifest)
        require(stat.S_ISREG(status.st_mode) and status.st_size <= 8192
                and manifest.read_bytes() == set_manifest(edition), "Изменился set.tsv")
    report = json.loads((dest / "reht2-local.json").read_text(encoding="utf8"))
    require(report["edition"] == edition, "Другая редакция в манифесте")
    items = inventory(dest)
    require(set(report["files"]) == {item.name for item in items.values()}, "Список файлов изменился")
    for item in items.values():
        digest = hashlib.sha256()
        with item.source.open("rb") as stream:
            for chunk in iter(lambda: stream.read(1024**2), b""):
                digest.update(chunk)
        require(digest.hexdigest() == report["files"][item.name], f"Изменился {item.name}")
    return len(items), sum(f.size for f in items.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("edition", choices=["steam", "gog", "cd"])
    parser.add_argument("source", type=Path, nargs="?", help="Папка игры или ISO диска с Joliet")
    parser.add_argument("--out", type=Path, help="Новая папка, по умолчанию .local/game/РЕДАКЦИЯ")
    parser.add_argument("--engine", type=Path, help="Собранный reht2 для преобразования данных")
    parser.add_argument("--steam-build", help="Ожидаемый BuildID обнаруженной установки")
    parser.add_argument("--playable", action="store_true", help="Проверить запуск набора перед установкой")
    parser.add_argument("--v2", action="store_true", help="Предыдущий формат поставки v2")
    parser.add_argument("--legacy", action="store_true", help="Каталог v1 для архивных измерений")
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--verify", action="store_true", help="Сверить импорт с локальной описью")
    action.add_argument("--register", action="store_true", help="Проверить прежний импорт и добавить set.tsv")
    action.add_argument("--dry-run", action="store_true", help="Только проверить состав источника")
    args = parser.parse_args()
    dest = args.out or Path(".local") / "game" / args.edition
    try:
        if args.verify or args.register:
            require(args.source is None, "Для проверки укажите --out без источника")
            count, size = verify(dest, args.edition)
            if args.register and not (dest / "set.tsv").exists() and not (dest / "set.json").exists():
                with (dest / "set.tsv").open("xb") as stream:
                    stream.write(set_manifest(args.edition))
        else:
            hint = "HT2_" + args.edition.upper()
            source = args.source or os.getenv(hint)
            require(source, f"Укажите источник или задайте {hint}")
            count, size = install(Path(source), dest, args.edition, args.dry_run, args.legacy, args.engine,
                                  v2=args.v2, expected_build=args.steam_build, playable=args.playable)
        if not any((args.dry_run, args.verify, args.register, args.legacy, args.v2)):
            print("Импорт v3. В пакет входят игровые ресурсы. Служебный rnrnfo.scq не используется.")
        print(f"{args.edition} / {count} файлов / {size:,} байт исходных данных")
        if not args.dry_run and (dest / "set.json").is_file():
            doc = json.loads((dest / "set.json").read_bytes())
            if doc["schema"] == "reht2.set/3":
                missing = missing_startup_roles(doc["objects"])
                if missing:
                    print("Неполный набор. Для запуска не хватает " + ", ".join(missing))
            key = args.edition + ("@" + doc["steam"]["buildId"] if "steam" in doc else "")
            print(f'Проверка движком — reht2 --sets "{dest.parent}" --set {key} --check-set')
    except (ValueError, IndexError, KeyError, TypeError, OSError, struct.error, subprocess.SubprocessError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
