"""Автономные проверки переноса данных. Android SDK и телефон не требуются."""
import hashlib
import io
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import Mock
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from android import apk_notices, check_apk
from android_device import Device, Pack


class AndroidTools(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def test_bad_manifest(self):
        for data in ('{"schema":1,"schema":2}', '{"schema":"reht2.set/2"}',
                     '{"schema":"reht2.set/3","id":"../x","version":"1"}',
                     '{"schema":"reht2.set/3","id":"steam","version":"1;echo"}'):
            with self.subTest(data=data), self.assertRaises(ValueError):
                (self.root / "set.json").write_text(data, encoding="utf-8")
                Pack(self.root)

    def test_only_declared_files(self):
        pack = object.__new__(Pack)
        pack.root = self.root
        pack.key = "steam@123"
        pack.hashes = {}
        (self.root / "objects").mkdir()
        (self.root / "private.txt").write_bytes(b"ignore")
        for name, value in (("set.json", b"{}"), ("objects/test.rpk", b"\x00\x1a\r\n")):
            (self.root / name).write_bytes(value)
            pack.hashes[name] = hashlib.sha256(value).hexdigest()
        stream = io.BytesIO()
        pack.write(stream)
        stream.seek(0)
        with tarfile.open(fileobj=stream) as archive:
            self.assertEqual(archive.getnames(), list(pack.hashes))
            for entry in archive:
                self.assertEqual(archive.extractfile(entry).read(), (self.root / entry.name).read_bytes())
        lines = [f"{value}  {name}" for name, value in pack.hashes.items()]
        pack.check("\n".join(reversed(lines)))
        for listing in (lines[0], lines[1], "\n".join(lines + lines), "0 set.json\n" + lines[1]):
            with self.assertRaises(ValueError):
                pack.check(listing)

    def test_commit_after_verification(self):
        pack = Mock(key="steam@123", steam_build=True)
        device = Mock(spec=Device)
        device.shell.return_value = "steam@456"
        pack.check.side_effect = ValueError("partial upload")
        with self.assertRaises(ValueError):
            Device.deploy(device, pack)
        commands = [c.args[0] for c in device.shell.call_args_list]
        self.assertFalse(any("active.cfg" in c or "mv " in c for c in commands))
        self.assertTrue(commands[-1].startswith("rm -rf files/incoming-"))
        device.reset_mock()
        pack.check.side_effect = None
        Device.deploy(device, pack)
        self.assertIn("steam@123", device.shell.call_args.args[0])
        self.assertIn("files/active.cfg", device.shell.call_args.args[0])
        device.reset_mock()
        device.shell.return_value = "steam@123\nsteam@456"
        Device.deploy(device, pack)
        device.transfer.assert_not_called()
        self.assertIn("sha256sum", device.shell.call_args_list[1].args[0])

    def test_package_boundary(self):
        path = self.root / "app.apk"
        files = {name: b"" for name in ("AndroidManifest.xml", "classes.dex", "classes2.dex",
                                        "resources.arsc", "res/drawable/reht2.xml", "lib/arm64-v8a/libmain.so")}
        files.update({name: source.read_bytes() for name, source in apk_notices().items()})

        def write(entries):
            with zipfile.ZipFile(path, "w") as apk:
                for name, data in entries.items():
                    apk.writestr(name, data)

        write(files)
        check_apk(path, "arm64-v8a")
        with self.assertRaises(ValueError):
            check_apk(path, "x86")
        for name in ("assets/extra", "assets/licenses/extra", "assets/licenses/engine/LICENSE",
                     "res/raw/level", "sets/test/set.json", "objects/x.rpk", "COMMON/TRUCKS.B3D",
                     "vehicle.tech", "lib/x86/libmain.so", "classes.dex/extra", "META-INF/music.mp3"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                write({**files, name: b"synthetic"})
                check_apk(path, "arm64-v8a")
        del files["assets/licenses/oswald/OFL.txt"]
        write(files)
        with self.assertRaisesRegex(ValueError, "oswald"):
            check_apk(path, "arm64-v8a")


if __name__ == "__main__":
    unittest.main()
