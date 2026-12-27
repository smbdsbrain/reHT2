"""Запуск reHT2 на данных игрока. Сторонние модули Python не нужны."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def stock_from_saves(files, goods):
    """Use only the IDs seen on the player's boards. Never import cash or outcomes."""
    sys.path.insert(0, str(ROOT / "research"))
    try:
        from probe_depots import listings, supply
    finally:
        sys.path.pop(0)
    if not goods.is_file() or not 0 < goods.stat().st_size <= 512 * 1024:
        raise ValueError("Проверьте merchandise.txt в каталоге таблиц")
    if not files:
        raise ValueError("Нет снимков складов")
    def frames():
        for path in files:
            if not path.is_file() or not 512 <= path.stat().st_size <= 7_000_000:
                raise ValueError(f"Неподдерживаемый размер сохранения {path}")
            yield listings(path.read_bytes())

    data, groups = supply([("profile", frames())], goods)
    if any(not items for items in groups):
        raise ValueError("В сохранении отсутствуют предложения некоторых городов")
    return data


def prepare_stock(files, goods, path):
    data = stock_from_saves(files, goods)
    if path.exists():
        if path.stat().st_size != len(data) or path.read_bytes() != data:
            raise ValueError("В профиле уже другой ассортимент. Выберите новый каталог --profile")
        return
    with path.open("xb") as stream:
        stream.write(data)


def executable():
    if os.name == "nt":
        return ROOT / "build/Windows/gles-x64/Release/reht2_trip.exe"
    return ROOT / "build/Linux/gles/reht2_trip"


def command(args, profile):
    data = (args.data or ROOT / ".local/game" / args.edition).resolve()
    program = args.program.resolve()
    if not program.is_file():
        raise ValueError(f"Сначала соберите reht2_trip с графикой или задайте --program. Ожидался {program}")
    if not data.is_dir():
        raise ValueError(f"Импортируйте данные через tools/import_game.py или задайте --data. Ожидался {data}")
    if profile == data or data in profile.parents:
        raise ValueError("Храните профиль за пределами каталога игры")
    if not args.career and (args.table_dir or args.supply or args.from_save):
        raise ValueError("Для заказов укажите --career")
    cmd = [program, "--data", data, "--menu", "--bonnet", "--quality", "1",
           "--screen", str(args.screen), "--preferences", profile / "settings.rhti"]
    if args.edition == "gog":
        cmd += ["--layout", "gog"]
    if args.career:
        tables = args.table_dir or os.environ.get("HT2_TABLES")
        if not tables:
            raise ValueError("Укажите --tables с готовыми merchandise.txt и evehicles.txt")
        tables = Path(tables).resolve()
        for name in ("merchandise.txt", "evehicles.txt"):
            if not (tables / name).is_file():
                raise ValueError(f"В каталоге таблиц нет {name}")
        stock = args.supply or profile / "stock.rhto"
        if args.from_save:
            profile.mkdir(parents=True, exist_ok=True)
            prepare_stock(args.from_save, tables / "merchandise.txt", stock)
        if not stock.is_file():
            raise ValueError("Нужен список товаров. Укажите --from-save ПУТЬ.pl1 или --supply ПУТЬ.rhto")
        cmd += ["--career", "0104", "--free", "--seed", "38", "--tables", tables, "--supply",
                stock, "--run-save", profile / "trip.rhtk"]
    profile.mkdir(parents=True, exist_ok=True)
    return list(map(str, cmd))


def check_launch(cmd, career):
    # Exercise the menu and the same journal path in a throwaway profile.
    with tempfile.TemporaryDirectory(prefix="reht2-check-") as tmp:
        cmd = cmd.copy()
        for flag, name in (("--preferences", "test.rhti"), ("--run-save", "test.rhtk")):
            if flag in cmd:
                cmd[cmd.index(flag) + 1] = str(Path(tmp) / name)
        cmd += ["--headless", "--mute", "--ticks", "80"]
        if career:
            cmd += ["--population"]

        def invoke(*keys):
            proc = subprocess.run([*cmd, *keys], stdout=subprocess.PIPE, timeout=90, check=True)
            return json.loads(proc.stdout)

        result = invoke("--menu-input", "WAIT,ENTER,ENTER", "--keys-at", "1",
                        "ENTER" if career else "-", "--keys-at", "3", "-", "--keys-at", "24", "UP")
        if result["ticks"] != 80 or result["speed"] <= 0:
            raise ValueError("После старта машина не поехала")
        if career:
            if not result["career"]["loads"]:
                raise ValueError("Заказ не принят")
            restored = invoke("--menu-input", "WAIT,DOWN,ENTER")
            if restored["resumed"] != 80 or restored["career"]["ticket"] != result["career"]["ticket"]:
                raise ValueError("Заказ не восстановился")
            print("Карьера, погрузка, движение и продолжение проверены")
        else:
            print("Свободная поездка и движение проверены")


def game_command(args):
    default = (ROOT / "build/Windows/enhanced-x64/Release/reht2.exe" if os.name == "nt"
               else ROOT / "build/Linux/enhanced/reht2")
    if not (args.check or args.headless):
        default = default.with_name("reht2_launcher" + default.suffix)
    program = (args.program or default).resolve()
    data = (args.data or (ROOT / "sets/harbor" if args.edition == "harbor"
                          else ROOT / ".local/game" / args.edition)).resolve()
    if not program.is_file():
        raise ValueError(f"Соберите reht2 или задайте --program. Ожидался {program}")
    if not data.is_dir() and args.edition == "harbor":
        raise ValueError("Соберите Harbor через python tools/build_harbor.py --base ПУТЬ_К_НАБОРУ_V3")
    if not data.is_dir():
        raise ValueError(f"Импортируйте набор или задайте --data. Ожидался {data}")
    if (data / "set.json").is_file():
        manifest = json.loads((data / "set.json").read_bytes())
        key = manifest["id"]
    elif (data / "set.tsv").is_file():
        fields = dict(s.split("\t", 1) for s in (data / "set.tsv").read_text(encoding="utf8").splitlines() if s)
        key = fields["id"]
    else:
        raise ValueError("Нет set.json или set.tsv в каталоге набора")
    if key != args.edition:
        raise ValueError("Набор не соответствует выбранному изданию")
    if key == "steam" and (data / "set.json").is_file() and "steam" in manifest:
        key += "@" + manifest["steam"]["buildId"]
    cmd = [program, "--sets", data.parent, "--set", key]
    if not (args.program or args.check or args.headless):
        other = ROOT / (".local/sets" if key == "harbor" else "sets")
        if other.is_dir() and other.resolve() != data.parent:
            cmd.extend(["--sets", other])
    if args.profile:
        cmd.extend(["--profile", args.profile.resolve()])
    if args.check:
        cmd.append("--check-set")
    elif args.headless:
        cmd.append("--headless")
    return cmd


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("edition", choices=["steam", "gog", "cd", "harbor"])
    parser.add_argument("--archive", action="store_true", help="Повторить измерение исторического reht2_trip")
    parser.add_argument("--headless", action="store_true", help="Выполнить проверку мира Enhanced без вывода")
    parser.add_argument("--data", type=Path, help="Каталог импортированной игры")
    parser.add_argument("--program", type=Path, help="Собранный reht2 или архивный reht2_trip с --archive")
    parser.add_argument("--profile", type=Path, help="Отдельный каталог настроек и сохранения")
    parser.add_argument("--screen", type=int, default=3, choices=range(5), help="Начальное разрешение, 2 для 800×600")
    parser.add_argument("--career", action="store_true", help="Начать или продолжить карьеру")
    parser.add_argument("--tables", dest="table_dir", type=Path, help="Внешние текстовые таблицы или HT2_TABLES")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--supply", type=Path, help="Готовый локальный список RHTO")
    group.add_argument("--from-save", type=Path, nargs="+", help="Извлечь ассортимент из своих сохранений PL1")
    parser.add_argument("--check", action="store_true", help="Проверить запуск без окна и без замены журнала")
    args = parser.parse_args()
    default = ROOT / ".local/play" / args.edition / ("career" if args.career else "drive")
    try:
        if not args.archive:
            if args.table_dir or args.supply or args.from_save:
                parser.error("Для исторических RHTO и PL1 нужен --archive")
            cmd = game_command(args)
            if args.headless or args.check:
                result = subprocess.run(cmd, capture_output=True)
                sys.stdout.buffer.write(result.stdout)
                sys.stderr.buffer.write(result.stderr)
                return result.returncode
            return subprocess.call(cmd)
        if args.headless or args.edition == "harbor":
            parser.error("Для --headless и harbor используйте основную сборку")
        args.program = args.program or executable()
        cmd = command(args, (args.profile or default).resolve())
        if args.check:
            check_launch(cmd, args.career)
            return 0
        return subprocess.call(cmd)
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        print(f"reHT2 • {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
