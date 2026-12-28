"""Локальная сборка reHT2, установка APK и проверка управления Titan 2."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zipfile

from android_device import Device, Pack


ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / "engine/android"
OUT = ROOT / "build/Android"
ABIS = ("arm64-v8a", "armeabi-v7a", "x86_64", "x86")
NDK = "27.1.12297006"
GRADLE = "8.13"
WINDOWS = os.name == "nt"
EXE = ".exe" if WINDOWS else ""


def sdk_path(explicit):
    for candidate in (explicit, os.getenv("ANDROID_HOME"), os.getenv("ANDROID_SDK_ROOT")):
        if candidate:
            return Path(candidate).expanduser().resolve()
    home = Path.home()
    for sdk in (home / "AppData/Local/Android/Sdk", home / "Android/Sdk",
                home / "Library/Android/sdk", Path("C:/Android") if WINDOWS else None):
        if sdk and (sdk / "platforms").is_dir():
            return sdk
    raise ValueError("Укажите Android SDK через --sdk или ANDROID_HOME")


def jdk_path(explicit):
    homes = []
    if explicit:
        homes.append(explicit)
    else:
        if os.getenv("JAVA_HOME"):
            homes.append(Path(os.environ["JAVA_HOME"]))
        if shutil.which("javac"):
            homes.append(Path(shutil.which("javac")).resolve().parents[1])
        if WINDOWS:
            programs = Path(os.environ["ProgramFiles"])
            for vendor in ("Microsoft", "Eclipse Adoptium", "Java"):
                homes.extend(sorted((programs / vendor).glob("jdk-17*")))
            homes.append(programs / "Android/Android Studio/jbr")
    for home in homes:
        if (home / ("bin/javac" + EXE)).is_file() and (home / "release").is_file():
            release = (home / "release").read_text(encoding="utf-8")
            if re.search(r'JAVA_VERSION="(17|21)(?:[."]|$)', release):
                return home.resolve()
    raise ValueError("Нужен JDK 17 или 21. Укажите --jdk или JAVA_HOME")


def gradle_path(explicit):
    command = "gradle.bat" if WINDOWS else "gradle"
    if explicit:
        return explicit.resolve(strict=True)
    if os.getenv("GRADLE_HOME"):
        return Path(os.environ["GRADLE_HOME"]) / "bin" / command
    if shutil.which(command):
        return Path(shutil.which(command))
    cache = Path(os.getenv("GRADLE_USER_HOME", Path.home() / ".gradle"))
    for path in (cache / "wrapper/dists").glob(f"gradle-{GRADLE}-*/*/gradle-{GRADLE}/bin/{command}"):
        return path
    raise ValueError(f"Установите Gradle {GRADLE} и задайте GRADLE_HOME или --gradle")


def check_keys(jdk, sdk):
    classes = OUT / "keytests"
    classes.mkdir(parents=True, exist_ok=True)
    subprocess.run([jdk / ("bin/javac" + EXE), "-encoding", "UTF-8", "-cp",
                    sdk / "platforms/android-35/android.jar", "-d", classes,
                    PROJECT / "app/src/main/java/com/king/enhanced/TitanKeyboard.java",
                    ROOT / "tests/android/TitanKeyboardTest.java"], check=True)
    subprocess.run([jdk / ("bin/java" + EXE), "-cp", classes, "com.king.enhanced.TitanKeyboardTest"],
                   check=True)


def apk_notices():
    # Match the actual bytes of the notices copied by copyNotices in app/build.gradle.
    paths = ["LICENSE", "packaging/NOTICE.txt", "engine/LICENSE", "engine/THIRD_PARTY.md", "engine/README.md"]
    paths.extend("engine/src/third_party/" + name for name in (
        "SDL3/LICENSE.txt", "freetype/LICENSE.TXT", "freetype/docs/FTL.TXT", "enet/LICENSE",
        "imgui/LICENSE.txt", "miniaudio/LICENSE", "nlohmann/LICENSE.MIT", "simpleini/LICENCE.txt", "fonts/OFL.txt"))
    notices = {"assets/licenses/" + name: ROOT / name for name in paths}
    notices["assets/licenses/oswald/OFL.txt"] = ROOT / "site/assets/OFL.txt"
    return notices


def check_apk(path, abi):
    notices = apk_notices()
    required = {"AndroidManifest.xml", f"lib/{abi}/libmain.so", "classes.dex",
                "resources.arsc", "res/drawable/reht2.xml", *notices}
    with zipfile.ZipFile(path) as apk:
        names = set(apk.namelist())
        if len(names) != len(apk.infolist()):
            raise ValueError("Повторяющиеся имена в APK")
        if required - names:
            raise ValueError("В APK отсутствуют обязательные файлы — " + ", ".join(sorted(required - names)))
        for name in names - required:
            if name != "META-INF/com/android/build/gradle/app-metadata.properties" and not re.fullmatch(
                    r"classes[1-9][0-9]*\.dex", name):
                raise ValueError(f"Посторонние данные в APK — {name}")
        for name, source in notices.items():
            if apk.getinfo(name).file_size != source.stat().st_size or apk.read(name) != source.read_bytes():
                raise ValueError(f"Содержимое лицензии в APK изменилось — {name}")


def apk_path(abi):
    return OUT / f"reht2-{abi}.apk"


def build(args, sdk):
    jdk = jdk_path(args.jdk)
    gradle = gradle_path(args.gradle)
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", args.ndk):
        raise ValueError("Ожидается номер версии NDK")
    for tool in ("platforms/android-35/android.jar", "build-tools/35.0.0",
                 "cmake/3.22.1/bin/cmake" + EXE, f"ndk/{args.ndk}/build/cmake/android.toolchain.cmake"):
        if not (sdk / tool).exists():
            raise ValueError(f"Установите компонент Android SDK — {sdk / tool}")
    check_keys(jdk, sdk)
    env = dict(os.environ, JAVA_HOME=str(jdk), ANDROID_HOME=str(sdk), ANDROID_SDK_ROOT=str(sdk))
    if "GRADLE_USER_HOME" not in env:
        # Isolate transforms from other projects. Share downloaded dependencies read-only.
        env["GRADLE_USER_HOME"] = str(ROOT / ".local/android-gradle")
        cache = Path.home() / ".gradle/caches"
        if (cache / "modules-2").is_dir():
            env.setdefault("GRADLE_RO_DEP_CACHE", str(cache))
    options = ["--offline"] if args.offline else []
    subprocess.run([gradle, "--console=plain", *options, f"-Preht2Abi={args.abi}",
                    f"-Preht2Ndk={args.ndk}", ":app:assembleDebug"], cwd=PROJECT, env=env, check=True)
    source = PROJECT / "app/build/outputs/apk/debug/app-debug.apk"
    check_apk(source, args.abi)
    shutil.copyfile(source, apk_path(args.abi))
    print(apk_path(args.abi))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    compile_app = commands.add_parser("build", help="Собрать оптимизированный локальный APK")
    test = commands.add_parser("test", help="Проверить аппаратную раскладку на ПК")
    install = commands.add_parser("deploy", help="Установить APK и отдельный набор v3")
    start = commands.add_parser("run", help="Открыть уже установленную игру")
    for cmd in (compile_app, test, install, start):
        cmd.add_argument("--sdk", type=Path, help="Корень Android SDK")
    for cmd in (compile_app, test):
        cmd.add_argument("--jdk", type=Path, help="Корень JDK 17 или 21")
    for cmd in (compile_app, install):
        cmd.add_argument("--abi", choices=ABIS, default=ABIS[0])
    for cmd in (install, start):
        cmd.add_argument("--serial", help="Серийный номер из adb devices")
    compile_app.add_argument("--gradle", type=Path, help="Файл gradle или gradle.bat")
    compile_app.add_argument("--ndk", default=NDK)
    compile_app.add_argument("--offline", action="store_true", help="Использовать кэш Gradle")
    install.add_argument("pack", type=Path, help="Папка с set.json и objects")
    install.add_argument("--data-only", action="store_true", help="Пропустить установку APK")
    install.add_argument("--run", action="store_true", help="Перезапустить игру с выбранным набором")
    args = parser.parse_args()
    sdk = sdk_path(args.sdk)
    if args.command == "test":
        check_keys(jdk_path(args.jdk), sdk)
    elif args.command == "build":
        build(args, sdk)
    else:
        device = Device(sdk / ("platform-tools/adb" + EXE), args.serial)
        if args.command == "run":
            device.start()
        else:
            pack = Pack(args.pack)
            if not args.data_only:
                apk = apk_path(args.abi)
                check_apk(apk, args.abi)
                device.install(apk, args.abi)
            device.deploy(pack)
            print(f"Выбран {pack.key}. Проверено файлов на устройстве — {len(pack.hashes)}", flush=True)
            if args.run:
                device.start(restart=True)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, TypeError, OSError, subprocess.CalledProcessError, zipfile.BadZipFile) as e:
        sys.exit(f"reHT2 Android — {e}")
