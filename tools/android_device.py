"""Перенос проверенного набора v3 в закрытый каталог локальной сборки reHT2."""
import hashlib
import json
from pathlib import Path
import re
import shlex
import stat
import subprocess
import tarfile
import uuid

from import_game import extension, local_file, missing_startup_roles, require, verify_package


PACKAGE = "org.reht2.game"
ACTIVITY = PACKAGE + "/com.king.enhanced.MainActivity"


def unique_fields(pairs):
    fields = dict(pairs)
    require(len(fields) == len(pairs), "Повторяющийся ключ в set.json")
    return fields


class Pack:
    def __init__(self, path):
        self.root = Path(path)
        manifest = self.root / "set.json"
        info = local_file(manifest)
        require(stat.S_ISREG(info.st_mode) and info.st_size <= 4 * 1024**2, "Некорректный set.json")
        raw = manifest.read_bytes()
        data = json.loads(raw, object_pairs_hook=unique_fields)
        require(data["schema"] == "reht2.set/3", "Для Android нужен готовый набор v3")
        self.name, version = data["id"], data["version"]
        for field in (self.name, version):
            require(re.fullmatch(r"[a-z0-9_-][a-z0-9_.-]{0,63}", field), "Недопустимый ID или версия")
        self.key = f"{self.name}@{version}"
        self.steam_build = "steam" in data
        authored = version if data["provider"] == "compiled" else None
        require(authored or self.name in ("steam", "gog", "cd"), "Нужен полный игровой набор")
        verify_package(self.root, self.name, authored_version=authored)
        missing = missing_startup_roles(data["objects"])
        require(not missing, "Не хватает данных для запуска — " + ", ".join(missing))
        self.hashes = {"set.json": hashlib.sha256(raw).hexdigest()}
        for row in data["objects"].values():
            digest = row["sha256"]
            self.hashes["objects/" + digest + extension(row)] = digest

    def write(self, stream):
        # Send only verified entries. No host paths, profiles, symlinks or archive on disk.
        with tarfile.open(fileobj=stream, mode="w|", format=tarfile.USTAR_FORMAT, bufsize=1024**2) as archive:
            for name in self.hashes:
                file = self.root / name
                entry = tarfile.TarInfo(name)
                entry.size = local_file(file).st_size
                entry.mode = 0o600
                with file.open("rb") as source:
                    archive.addfile(entry, source)

    def check(self, listing):
        received = {}
        for line in listing.splitlines():
            digest, name = line.split(maxsplit=1)
            require(name not in received, "Повтор объекта при проверке")
            received[name] = digest
        require(received == self.hashes, f"Данные {self.key} на устройстве отличаются от локальных")


class Device:
    def __init__(self, adb, serial):
        self.adb = [str(adb)]
        if serial:
            self.adb.extend(["-s", serial])
        # ADB rejects ambiguous device selection, offline and unauthorized devices.
        subprocess.run([*self.adb, "get-state"], check=True)

    def install(self, apk, abi):
        abis = subprocess.check_output([*self.adb, "shell", "getprop ro.product.cpu.abilist"],
                                       text=True).strip().split(",")
        require(abi in abis, f"Устройство не поддерживает {abi}")
        subprocess.run([*self.adb, "install", "-r", str(apk)], check=True)

    def command(self, script):
        # Only the debuggable package can be addressed this way. Nothing is written
        # to shared storage, and no global Android settings or permissions change.
        private_command = shlex.quote("umask 077; " + script)
        return [*self.adb, "shell", "-T", f"run-as {PACKAGE} sh -c {private_command}"]

    def shell(self, script):
        return subprocess.check_output(self.command(script), stdin=subprocess.DEVNULL,
                                       encoding="utf-8").strip()

    def transfer(self, pack, folder):
        # Windows adb shell treats 0x1a as EOF even with -T. exec-in uses
        # binary stdin. Verify every extracted file before activating the pack.
        command = [*self.adb, "exec-in", "run-as", PACKAGE, "tar", "-C", folder, "-xf", "-"]
        with subprocess.Popen(command, stdin=subprocess.PIPE) as proc:
            with proc.stdin:
                pack.write(proc.stdin)
            if proc.wait():
                raise subprocess.CalledProcessError(proc.returncode, proc.args)

    def deploy(self, pack):
        base = "files/sets"
        target = f"{base}/{pack.key}"
        suffix = uuid.uuid4().hex
        stage = "files/incoming-" + suffix
        pending = "files/active-" + suffix
        installed = self.shell(f"mkdir -p {base} && ls -1 {base}").splitlines()
        if not pack.steam_build:
            require(not any(item.startswith(pack.name + "@") and item != pack.key for item in installed),
                    f"В каталоге уже есть другой набор с ID {pack.name}")
        if pack.key in installed:
            pack.check(self.shell(f"cd {target} && sha256sum set.json objects/*"))
        else:
            self.shell(f"mkdir {stage} && mkdir {stage}/objects")
            try:
                self.transfer(pack, stage)
                pack.check(self.shell(f"cd {stage} && sha256sum set.json objects/*"))
                self.shell(f"test ! -e {target} && mv {stage} {target}")
            finally:
                # Only this invocation's temporary directory, never a mounted pack.
                self.shell(f"rm -rf {stage}")
        self.shell(f"printf 'reht2-selection\\t1\\n{pack.key}\\n' > {pending} && mv {pending} files/active.cfg")

    def start(self, restart=False):
        flags = ["-S"] if restart else []
        subprocess.run([*self.adb, "shell", "am", "start", "-W", *flags, "-n", ACTIVITY], check=True)
