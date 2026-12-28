"""Проверка содержимого Git и локальный снимок для просмотра перед публикацией."""
import argparse
from collections import defaultdict
from fnmatch import fnmatchcase
from hashlib import sha256
from pathlib import Path, PurePosixPath
import re
import subprocess
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

if __package__:
    from .import_game import REGISTRY
else:
    from import_game import REGISTRY

ROOT = Path(__file__).resolve().parents[1]
# Only these assets have a recorded origin in PROVENANCE.md.
ASSETS = {
    "apps/art/badge.png": "43d57743261b132c536f571f8aa8c7346afef252f6738e650c59227cc48fd0f4",
    "apps/art/oswald-cyrillic.ttf": "b95c871547ffd49dab7965e4e818d9fd94d63a431fda24d8aef294393983e5c2",
    "apps/art/oswald-latin.ttf": "4844a11fa0d8136594eb5a2b4e63f76affdc81bf35880fa42f8f5afe5a5755fd",
    "apps/art/pass.png": "a2b36612c647987d02226fbf96749aee853e26ba13fc57f661e8d479eca4dda7",
    "site/assets/cyrillic.woff2": "3757007b20abb7bde46ad84500a9edc36095c7819b996f74f72a72a71edac4a8",
    "site/assets/latin.woff2": "3f9911e99640d103b5c696981bb31913f21a452d181b3e84704f5f56195e4fa5",
    "site/assets/pass.webp": "b70390fc45c7cc3e9164a6c1867f74484472fff4bd8ceefdb86c2390c87824c6",
}
SPECIAL = {".gitignore", ".gitattributes", "LICENSE", "research/reference/Containerfile",
           "CMakeLists.txt", "tests/CMakeLists.txt", "examples/flat.drive", "coverage/dashboard.html.in",
           "packaging/NOTICE.txt", "packaging/PLAY.txt", "packaging/README.txt", "packaging/SOURCE.txt",
           "site/assets/OFL.txt",
           "research/results/probe-gcc.txt", "research/results/probe-objects.txt",
           "research/results/probe-x64.txt", "research/results/probe-x86.txt"}
SPECIAL.add("include/reht2/formats/resources.inc")
SPECIAL.add("tests/android/TitanKeyboardTest.java")
DIRS = set(".github apps cmake coverage docs include research site src tests tools".split())
TEXT = set(".md .cpp .hpp .cmake .py .sh .ps1 .json .tsv .svg .html .js .css .yml".split())
BAD = re.compile(
    rb"[A-Z]:[\\/]+Users[\\/]+(?!Public\b|Default\b|<|\$|%)\w+"
    rb"|/(?:home|Users)/[a-z0-9_-]+/"
    rb"|\\\\(?:\d{1,3}\.){3}\d{1,3}\\"
    rb"|-----BEGIN (?:\w+ )?PRIVATE KEY-----"
    rb"|(?:gh[pousr]_|github_pat_)[a-z0-9_]{25,}"
    rb"|\b(?:AKIA|ASIA)[A-Z0-9]{16}\b", re.I)


# Библиотеки, готовые шейдеры, конфигурации и документация импорта 022f5929
# с проверенными изменениями конфигурации Android, значка, строк приложения
# и упаковки лицензии Oswald в APK.
# Учитываются имена и содержимое. Эти файлы не входят в публичный архив.
ENGINE_INPUTS = "52e7f7c703b4dc5c92a9406b82efcbcbc891dbdf73056b43933d31e7513118a2"
ANDROID_SOURCES = {"engine/android/app/src/main/java/com/king/enhanced/" + name
                   for name in ("MainActivity.java", "TitanKeyboard.java", "TitanPointer.java")}


def local_source(name):
    """Файлы для дальнейшей работы над движком. Данные и зависимости сюда не входят."""
    return name == "engine/CMakeLists.txt" or name in ANDROID_SOURCES or (
        name.startswith(("engine/src/", "engine/tools/", "engine/cmake/"))
        and not name.startswith("engine/src/third_party/")
        and PurePosixPath(name).suffix in {".cpp", ".c", ".h", ".hpp", ".cmake", ".py", ".mm"}
    )


RESOURCE_DIRS = ("sets", "harbor", "parcel", "objects")
# Keep the tree and Git history checks in sync with the v3 import registry.
# The only .txt input is the game's message table.
RESOURCE_FILES = ("set.json", "set.tsv", "reht2-local.json", "mess.txt", "*.rpk", "*.bin",
                  "*.scq", "*.pl[0-9]", "*.sav", "*.settings.json", "*.iso", "*.apk", "*.aab",
                  "*.keystore", "*.jks", *("*" + ext for ext in REGISTRY if ext != ".txt"))
# FreeType's autoconf template is text. Its contents are pinned by ENGINE_INPUTS.
FREETYPE_CONFIG = "engine/src/third_party/freetype/builds/unix/configure.raw"


def check_resource_path(name):
    path = PurePosixPath(name.casefold())
    if name != FREETYPE_CONFIG and (any(d in RESOURCE_DIRS for d in path.parts[:-1])
                                    or any(fnmatchcase(path.name, p) for p in RESOURCE_FILES)):
        raise ValueError(f"игровые ресурсы хранятся вне Git — {name}")


def check(name, data, *, private=False):
    check_resource_path(name)
    path = PurePosixPath(name)
    if (path.is_absolute() or ".." in path.parts or path.as_posix() != name
            or not re.fullmatch(r"[\w./-]+", name)):
        raise ValueError(f"небезопасный путь {name}")
    if name in ASSETS:
        if sha256(data).hexdigest() != ASSETS[name]:
            raise ValueError(f"изменён файл оформления {name}")
        return
    if private and not local_source(name):
        raise ValueError(f"неизвестный исходник движка {name}")
    if not private and name not in SPECIAL and not (
        path.suffix in TEXT and (path.parts[0] in DIRS or
                                 len(path.parts) == 1 and (path.suffix == ".md" or name == "CMakePresets.json"))
        and not any(part.startswith(".") for part in path.parts if part != ".github")
        and path.name.lower() not in ("reht2-local.json", "cmakeuserpresets.json")
    ):
        raise ValueError(f"файл вне списка публикации {name}")
    if b"\0" in data:
        raise ValueError(f"бинарные данные в {name}")
    data.decode("utf8")
    match = BAD.search(data)
    if match:
        # Never echo the matching token.
        line = data.count(b"\n", 0, match.start()) + 1
        raise ValueError(f"проверьте локальный путь или секрет в {name}, строка {line}")


def check_history():
    # A removed package would still be reachable by cloning the branch.
    if not REGISTRY:
        raise ValueError("Нет реестра форматов для проверки истории")
    if subprocess.check_output(["git", "rev-parse", "--is-shallow-repository"], cwd=ROOT).strip() != b"false":
        raise ValueError("Для проверки публикации нужна полная история ветки")
    patterns = (*RESOURCE_FILES, *(d + "/**" for d in RESOURCE_DIRS))
    revision = subprocess.check_output(
        ["git", "rev-list", "--full-history", "-1", "HEAD", "--",
         *(":(icase,glob)**/" + pattern for pattern in patterns),
         ":(exclude,literal)" + FREETYPE_CONFIG], cwd=ROOT, text=True).strip()
    if revision:
        raise ValueError(f"в истории ветки обнаружены игровые ресурсы — {revision}")


def check_content(directories):
    """Match original files even when renamed or removed from HEAD. Never write Git objects."""
    def git(*args, data=None):
        return subprocess.check_output(["git", *args], cwd=ROOT, input=data)

    if git("rev-parse", "--is-shallow-repository").strip() != b"false":
        raise ValueError("Для сверки содержимого нужна полная история ветки")
    ids = git("rev-list", "--objects", "--no-object-names", "HEAD")
    rows = git("cat-file", "--batch-check=%(objectname) %(objecttype) %(objectsize)", data=ids)
    by_size = defaultdict(set)
    for row in rows.splitlines():
        oid, kind, size = row.split()
        if kind == b"blob":
            by_size[int(size)].add(oid)

    files = 0
    compared = 0
    for number, directory in enumerate(directories, 1):
        if not directory.is_dir():
            raise ValueError(f"Нет каталога для сверки № {number}")
        before = files
        candidates = []
        for path in directory.rglob("*"):
            if path.is_symlink() or not path.is_file():
                continue
            size = path.stat().st_size
            if not size:
                continue
            files += 1
            if size not in by_size:
                continue
            candidates.append((size, str(path.resolve())))
        # Small batches fit Windows command lines. Without -w these files never enter .git.
        for start in range(0, len(candidates), 16):
            batch = candidates[start:start+16]
            oids = git("hash-object", "--no-filters", "--", *(path for _, path in batch)).splitlines()
            if len(oids) != len(batch):
                raise ValueError("Неполный ответ git hash-object")
            for (size, _), oid in zip(batch, oids):
                compared += 1
                if oid in by_size[size]:
                    raise ValueError(f"В истории есть копия файла из каталога № {number} — {oid.decode()}")
        if files == before:
            raise ValueError(f"Нет непустых файлов в каталоге № {number}")
    return files, compared, sum(map(len, by_size.values()))


def candidates():
    listing = subprocess.check_output(
        ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"], cwd=ROOT)
    names = sorted(filter(None, listing.decode("utf8").split("\0")))
    if len({s.casefold() for s in names}) != len(names):
        raise ValueError("коллизия имён")
    required = {*ASSETS, *SPECIAL, "README.md", "coverage/results.tsv", "coverage/scenarios.tsv",
                "coverage/enhanced.tsv", "tools/import_game.py", "tools/build_site.py", "tools/check_public.py"}
    if required.difference(names):
        raise ValueError(f"не хватает файлов {sorted(required.difference(names))}")
    files = {}
    imported = sha256()
    private = 0
    for name in names:
        check_resource_path(name)
        path = ROOT / name
        if path.resolve() != path or not path.is_file() or path.stat().st_size > 64 * 1024**2:
            raise ValueError(f"недопустимый вход {name}")
        data = path.read_bytes()
        if name.startswith("engine/"):
            private += 1
            if local_source(name):
                check(name, data, private=True)
            else:
                imported.update(name.encode("utf8") + b"\0" + sha256(data).digest())
            continue
        check(name, data)
        files[name] = data if name in ASSETS else data.replace(b"\r\n", b"\n")
    if private:
        if imported.hexdigest() != ENGINE_INPUTS:
            raise ValueError("изменился состав или содержимое зависимостей и материалов Enhanced")
        print(f"Локальная полная сборка, исключено из публичного архива {private} файлов engine/")
    return files


def snapshot(files, dest):
    for name in files:
        check_resource_path(name)
    if any(name.startswith("engine/") for name in files):
        raise ValueError("полная сборка не входит в публичный архив")
    if ROOT / ".local" not in dest.resolve().parents or dest.suffix != ".zip":
        raise ValueError("снимок сохраняется только как .local/…/*.zip")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(dest, "x") as archive:
        for name, data in files.items():
            entry = ZipInfo("reHT2/" + name)
            entry.create_system = 3
            entry.external_attr = (0o100755 if name.endswith(".sh") else 0o100644) << 16
            archive.writestr(entry, data, compress_type=ZIP_DEFLATED)
    with ZipFile(dest) as archive:
        if archive.testzip() or len(files) != len(archive.infolist()):
            raise ValueError("ошибка проверки снимка")
    print(dest, sha256(dest.read_bytes()).hexdigest())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, help="Новый локальный ZIP проверенных файлов")
    parser.add_argument("--against", type=Path, action="append",
                        help="Сверить историю с непустыми файлами каталога установки или набора. Можно повторять")
    args = parser.parse_args()
    try:
        check_history()
        entries = candidates()
        if args.against:
            total, compared, blobs = check_content(args.against)
            print(f"Версий файлов в истории {blobs}, внешних файлов {total}, "
                  f"совпадений размера {compared}, полных совпадений 0")
        print(f"Проверено {len(entries)} файлов, {sum(map(len, entries.values())):,} байт")
        if args.archive:
            snapshot(entries, args.archive)
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
