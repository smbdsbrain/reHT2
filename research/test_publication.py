"""Synthetic tests for player import, offline Pages and the Git preflight."""
from contextlib import redirect_stdout
from io import StringIO
import json
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import build_site as site
import check_public as public
import import_game as game


def synthetic_tech():
    # One invented vehicle and one roadside prop. The source path is deliberately absent.
    def header(stride):
        return struct.pack("<9I", stride, 1, 0, 1, 1, 1, 1, 1, 1)
    truck = bytearray(80 * 2416)
    struct.pack_into("<ff", truck, 96, 1234.5, 0.5)
    struct.pack_into("<f", truck, 112, float("nan"))
    struct.pack_into("<i", truck, 144, 4)
    truck[2342:2346] = b"Kite"
    return (struct.pack("<I", 7) + b"dev.tch" + bytes(4) + header(2416) + truck +
            bytes(4) + header(876) + bytes(35 * 876))


def image():
    # A primary descriptor without a usable tree, then a Joliet tree with full names.
    block = game.BLOCK
    data = bytearray(block * 36)

    def put(sector, offset, raw):
        start = sector * block + offset
        data[start:start + len(raw)] = raw

    def record(name, sector, length=block, folder=False):
        name = name.encode("utf-16be") if name else bytes(1)
        row = bytearray((34 + len(name)) // 2 * 2)
        row[0], row[25], row[32] = len(row), 2 if folder else 0, len(name)
        struct.pack_into("<I", row, 2, sector)
        struct.pack_into("<I", row, 10, length)
        row[33:33+len(name)] = name
        return row

    for sector, kind in [(16, 1), (17, 2), (18, 255)]:
        put(sector, 0, bytes([kind]) + b"CD001\x01")
    put(17, 88, b"%/E")
    put(17, 128, b"\x00\x08")
    put(17, 156, record("", 19, folder=True))
    folders = {"": 19, "env": 20, "common": 21}
    children = {f: bytearray() for f in folders}
    for folder in ("env", "common"):
        children[""].extend(record(folder, folders[folder], folder=True))
    for sector, key in enumerate(sorted(game.REQUIRED | {"game.exe", "env/save.pl1"}), 22):
        folder, _, name = key.rpartition("/")
        raw = synthetic_tech() if key == "vehicle.tech" else key.encode()
        put(sector, 0, raw)
        children[folder].extend(record(name + ";1", sector, len(raw)))
    for folder, rows in children.items():
        put(folders[folder], 0, rows)
    return data


class ImportTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "original"
        self.dest = self.root.parent / "data"
        for name in game.REQUIRED | {"user.pl1", "game.exe", "env/image.bmp", "common/user.txt",
                                     "env/a/b.b3d", "common/x.wav", "options.ini", "vd.txt", "log.log"}:
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(synthetic_tech() if name == "vehicle.tech" else name.encode())

    def test_full_game_input_and_menu(self):
        extra = {"kmjin.ini", "MENU.SFT", "D1.SFT", "mess.txt", "load.ovl", "trbn.bne"}
        for name in extra | {"profile.ini", "other.bne", "unrelated.txt", "steam_api.dll"}:
            (self.root / name).write_bytes(b"fixture")
        count = game.install(self.root, self.dest, "steam", v2=True)
        self.assertEqual(len(game.REQUIRED) + len(extra), count[0])
        self.assertEqual(count, game.verify(self.dest, "steam"))
        manifest = json.loads((self.dest / "set.json").read_bytes())
        self.assertEqual(manifest["schema"], "reht2.set/2")
        rows = manifest["objects"]
        self.assertEqual(set(rows), game.REQUIRED | {name.lower() for name in extra})
        self.assertEqual(rows["kmjin.ini"]["text"], "fixture")
        self.assertEqual(rows["menu.sft"]["sha256"], rows["load.ovl"]["sha256"])
        self.assertEqual(len(list((self.dest / "objects").iterdir())), len(game.REQUIRED)+1)
        self.assertFalse((self.dest / "vehicle.tech").exists())
        object_file = self.dest / "objects" / (rows["menu.sft"]["sha256"] + ".bin")
        object_file.write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "Изменился"):
            game.verify(self.dest, "steam")

    def test_typed_vehicles(self):
        game.install(self.root, self.dest, "steam", v2=True)
        row=json.loads((self.dest/"set.json").read_bytes())["objects"]["vehicle.tech"]
        self.assertEqual(row["codec"],"reht2.vehicles/1")
        payload=(self.dest/"objects"/(row["sha256"]+".json")).read_bytes()
        self.assertNotIn(b"dev.tch",payload)
        vehicle,=json.loads(payload)["vehicles"]["records"]
        self.assertEqual((vehicle["mass"],vehicle["wheelRadius"],vehicle["gearsCount"],vehicle["carNode"]),
                         (1234.5,0.5,4,"Kite"))
        self.assertIsNone(vehicle["fuelTimeEndurance"])
        for raw in [synthetic_tech()[:-1],bytes(205),synthetic_tech()+b"!"]:
            with self.assertRaises((ValueError,struct.error)):
                game.vehicle_table(raw)

    def test_config_encoding_and_limits(self):
        ini = b"[TEST]\r\n" + "Порт".encode("cp1251")
        (self.root / "truck.ini").write_bytes(ini)
        game.install(self.root, self.dest, "gog", v2=True)
        path = self.dest / "set.json"
        doc = json.loads(path.read_bytes())
        self.assertEqual(doc["objects"]["truck.ini"]["text"].encode("cp1251"), ini)
        doc["objects"]["vehicle.tech"]["sha256"] = "../bad"
        path.write_text(json.dumps(doc), encoding="utf-8")
        with self.assertRaises(ValueError):
            game.verify(self.dest, "gog")

    def test_selection_and_integrity(self):
        for edition in ("steam", "gog"):
            dest = self.dest / edition
            count = game.install(self.root, dest, edition, dry_run=True)
            self.assertEqual(len(game.REQUIRED), count[0])
            self.assertFalse(dest.exists())
            self.assertEqual(count, game.install(self.root, dest, edition, legacy=True))
            self.assertEqual(count, game.verify(dest, edition))
            self.assertEqual({p.relative_to(dest).as_posix() for p in dest.rglob("*") if p.is_file()},
                             game.REQUIRED | {"reht2-local.json", "set.tsv"})
            manifest = dest / "set.tsv"
            self.assertEqual(manifest.read_bytes(), game.set_manifest(edition))
            manifest.write_bytes(game.set_manifest("cd"))
            with self.assertRaises(ValueError):
                game.verify(dest, edition)
            manifest.unlink()
            self.assertEqual(count, game.verify(dest, edition))  # импорт до появления set.tsv
            with self.assertRaises(ValueError):
                game.verify(dest, "cd")
            (dest / "vehicle.tech").write_bytes(b"changed")
            with self.assertRaises(ValueError):
                game.verify(dest, edition)
            with self.assertRaises(ValueError):
                game.install(self.root, dest, edition)
            self.assertEqual((self.root / "vehicle.tech").read_bytes(), synthetic_tech())

    def test_cd(self):
        source = self.root.parent / "disc.iso"
        source.write_bytes(image())
        count = game.install(source, self.dest, "cd", v2=True)
        self.assertEqual(game.verify(self.dest, "cd"), count)
        self.assertEqual(len(game.REQUIRED), count[0])
        rows = json.loads((self.dest / "set.json").read_bytes())["objects"]
        self.assertEqual(rows["vehicle.tech"]["codec"], "reht2.vehicles/1")
        for name in game.REQUIRED - {"vehicle.tech"}:
            obj = self.dest / "objects" / (rows[name]["sha256"]+".bin")
            self.assertEqual(obj.read_bytes(), name.encode())

    def test_unplayable_iso_is_not_installed(self):
        source = self.root.parent / "disc.iso"
        source.write_bytes(image())
        with self.assertRaisesRegex(ValueError, "kmjin.ini"):
            game.install(source, self.dest, "cd", playable=True)
        self.assertFalse(self.dest.exists())

    def test_installed_steam_build_only(self):
        apps = self.root.parent / "steamapps"
        copy = apps / "common" / "Game"
        copy.mkdir(parents=True)
        path = apps / "appmanifest_4487840.acf"
        acf = ('"AppState" { "appid" "4487840" "installdir" "Game" "buildid" "567" '
               '"TargetBuildID" "999" "StateFlags" "4" "Extra" { "buildid" "000" } }')
        path.write_text(acf, encoding="utf-8-sig")
        self.assertEqual(game.steam_build(copy), "567")
        self.assertIsNone(game.steam_build(copy.parent / "Another"))
        with self.assertRaisesRegex(ValueError, "изменилась"):
            game.install(copy, self.dest, "steam", expected_build="999")
        for bad in (acf.replace('"4"', '"1026"'), acf.replace("4487840", "111"), acf.replace("567", "0")):
            path.write_text(bad, encoding="utf8")
            with self.assertRaises(ValueError):
                game.steam_build(copy)
        self.assertFalse(self.dest.exists())

    def test_bad_image(self):
        source = self.root.parent / "disc.iso"
        for raw in (bytes(100), image()[:23*game.BLOCK], image()[:19*game.BLOCK+6]):
            source.write_bytes(raw)
            with self.assertRaises(ValueError):
                game.install(source, self.dest, "cd", v2=True)
            self.assertFalse(self.dest.exists())

    def test_input_boundaries(self):
        for name in ("../a.b3d", "LPT1.res", "a.b3d:exe", "a/b.res", "save.pl1", "bad.b3d.exe"):
            self.assertFalse(game.supported("ENV", name))
        with self.assertRaises(ValueError):
            game.install(self.root, self.root / "sub", "gog")
        with patch.object(game, "copy_item", side_effect=OSError):
            with self.assertRaises(OSError):
                game.install(self.root, self.dest, "gog", v2=True)
        self.assertFalse(self.dest.exists())
        (self.root / "vehicle.tech").unlink()
        with self.assertRaises(ValueError):
            game.inventory(self.root)

    def test_duplicate(self):
        one = game.Entry("ENV/BF.B3D", 10, self.root)
        two = game.Entry("env/bf.b3d", 10, self.root)
        with patch.object(game, "directory", return_value=[one, two]):
            with self.assertRaisesRegex(ValueError, "Две версии"):
                game.inventory(self.root)


class PublicTests(unittest.TestCase):
    def test_previous_blob_under_another_name(self):
        with TemporaryDirectory() as repo, TemporaryDirectory() as outside:
            def git(*args):
                subprocess.run(["git", "-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                                "-c", "commit.gpgsign=false", *args], cwd=repo, check=True,
                               stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
            git("init", "--quiet")
            old = Path(repo) / "old.dat"
            old.write_bytes(b"synthetic\0fixture")
            git("add", "old.dat")
            git("commit", "-m", "temporary fixture")
            git("rm", "old.dat")
            git("commit", "-m", "removed")
            copy = Path(outside) / "other.name"
            with patch.object(public, "ROOT", Path(repo)):
                public.check_history()
                copy.write_bytes(b"synthetic\0fixturE")
                self.assertEqual(public.check_content([Path(outside)]), (1, 1, 1))
                copy.write_bytes(b"synthetic\0fixture")
                with self.assertRaisesRegex(ValueError, "В истории есть копия"):
                    public.check_content([Path(outside)])
                # The path alone must also fail when the original is unavailable.
                asset = Path(repo) / "nested" / "sample.B3D"
                asset.parent.mkdir()
                asset.write_bytes(b"synthetic")
                git("add", "-f", "nested/sample.B3D")
                git("commit", "-m", "temporary path")
                git("rm", "nested/sample.B3D")
                git("commit", "-m", "removed path")
                with self.assertRaisesRegex(ValueError, "в истории ветки"):
                    public.check_history()

    def test_not_publishable(self):
        for name in ("site/game.iso", "apps/truck.b3d", "tests/profile.pl1", ".local/file.json",
                     "docs/../README.md", "coverage/reht2-local.json", "site/assets/pass.webp",
                     "tools/merchandise.txt", "site/game.exe", "docs/screenshots.jpg"):
            with self.assertRaises(ValueError, msg=name):
                public.check(name, b"example")
        for name in ("sets/archive/harbor/sky.tsv", "sets/harbor/set.json", "site/packs/SET.TSV",
                     "engine/tools/harness/truck.ini", "apps/KMJIN.INI",
                     "engine/android/vehicle.TECH", "site/folder/load.RES", "docs/TEST.RAW",
                     "docs/mess.txt", "site/sample.APK", "apps/test.pl1", "tools/dump.settings.json",
                     "tests/parcel/price.tsv", "tools/Harbor/text.tsv", "apps/objects/aa.json", "docs/item.rpk"):
            with self.assertRaisesRegex(ValueError, "вне Git"):
                public.check(name, b"example")
            with self.assertRaisesRegex(ValueError, "вне Git"):
                public.snapshot({name: b"data"}, public.ROOT / ".local/public.zip")
        for value in (b"abc\0xyz", b"ghp_" + b"x"*36, b"C:\\" + b"Users\\player\\archive"):
            with self.assertRaises(ValueError):
                public.check("docs/README.md", value)
        public.check("tools/import_game.py", b"print('offline')")

    def test_verdict_precedence(self):
        self.assertEqual(site.state({"internal", "different", "match"}), 1)
        self.assertEqual(site.state({"internal", "match"}), 0)
        self.assertEqual(site.state(set(), pending=True), 3)
        for value in (set(), {"blocked", "internal", "absent", "observed"}):
            self.assertEqual(site.state(value), 2)

    def test_private_engine(self):
        source = "engine/src/core/Span.h"
        public.check(source, b"#pragma once", private=True)
        with self.assertRaises(ValueError):
            public.check(source, b"#pragma once")
        for path, data in [(source, b"a\0"), ("engine/src/vehicle.tech", b"data"),
                           ("engine/src/third_party/song.cpp", b"data")]:
            with self.assertRaises(ValueError):
                public.check(path, data, private=True)
        with self.assertRaisesRegex(ValueError, "полная сборка"):
            public.snapshot({source: b"data"}, public.ROOT / ".local/public.zip")

    def test_android_sources(self):
        public.check("tests/android/TitanKeyboardTest.java", b"class TitanKeyboardTest {}")
        java = "engine/android/app/src/main/java/"
        for cls in ("MainActivity", "TitanKeyboard", "TitanPointer"):
            path = java + "com/king/enhanced/" + cls + ".java"
            public.check(path, b"class Example {}", private=True)
            with self.assertRaises(ValueError):
                public.check(path, b"class Example {}")
            with self.assertRaises(ValueError):
                public.check(path, b"binary\0", private=True)
        self.assertFalse(public.local_source(java + "org/libsdl/app/SDLActivity.java"))
        self.assertFalse(public.local_source("engine/android/app/build.gradle"))
        for path in ("tests/android/Game.java", "tests/android/app.apk", "tools/debug.keystore"):
            with self.assertRaises(ValueError):
                public.check(path, b"example")

    def test_current_scenario_progress(self):
        # The public board must work without the archive and ignore old matches on the same IDs.
        with TemporaryDirectory() as temp, patch.object(site, "DATA", Path(temp)):
            root = site.DATA
            (root / "scenarios.tsv").write_bytes((public.ROOT / "coverage/scenarios.tsv").read_bytes())
            proof = root / "evidence"
            proof.mkdir()
            (proof / "original.md").write_text("reference")
            (proof / "current.md").write_text("game")
            header = "\t".join(site.matrix.FIELDS) + "\n"
            def paired(edition, mode, host, verdict):
                return (f"DRIVE-02\t{edition}\t{mode}\t{host}\t{verdict}\tevidence/original.md"
                        "\tevidence/current.md\ttest\tprivate note\n")
            match = paired("steam", "sim", "win64", "match")
            (root / "results.tsv").write_text(header + match)
            journal = root / "enhanced.tsv"
            journal.write_text(header)
            fresh = site.public_data()
            self.assertTrue(all(row[4] == "222" and not any(row[8]) for row in fresh["cases"]))
            self.assertNotIn("Сверено ранее", site.page(fresh))
            journal.write_text(header + match + paired("steam", "arcade", "linux64", "different")
                               + paired("cd", "sim", "arm64", "match")
                               + "DRIVE-02\tgog\tsim\twin32\tinternal\t-\tevidence/current.md\ttest\tprivate note\n")
            current = site.public_data()
            checked, = [row for row in current["cases"] if row[4] != "222"]
            self.assertEqual(checked[0], "DRIVE-02")
            self.assertEqual(checked[4], "120")
            self.assertNotIn("private note", site.page(current))
            journal.write_text(header + match.replace("evidence/original.md", "-"))
            with self.assertRaises(ValueError):
                site.public_data()

    def test_current(self):
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            out = Path(temp)
            site.build(out)
            html = (out / "index.html").read_text(encoding="utf-8")
            board = json.loads(html.split('id="matrix-data">',1)[1].split('</script>',1)[0])
            self.assertEqual(board,site.public_data())
            self.assertNotIn("objects",board)
            keys = {c[0] for c in board["cases"]}
            self.assertEqual(len(keys), len(board["cases"]))
            self.assertTrue(100 <= len(keys) <= 250)
            self.assertTrue({"DRIVE-02", "TRAFFIC-01", "HITCH-02", "SAVE-03", "REF-15"} <= keys)
            self.assertTrue(all(len(c[4]) == len(c[8]) == 3 and all(c[5:8]) for c in board["cases"]))
            self.assertTrue(all('id="'+k+'"' in html for k in ("cards", "query", "pages", "dialog")))
            self.assertNotIn("TRUCK.COMMON.TRUCKS",html)
            self.assertLess(len(html.encode("utf8")), 350000)
            sets = {row["id"]:row["runs"] for row in board["sets"]}
            self.assertEqual(set(sets), {"harbor", "steam", "gog", "cd"})
            self.assertTrue(all(row["version"] == 3 for row in board["sets"]))
            self.assertNotIn("history", board)
            history = {row["id"]: row["runs"] for row in site.matrix.resource_sets.current()["history"]}
            self.assertEqual(set(history), {"harbor", "harbor+parcel", "steam", "gog", "cd"})
            for key, runs in sets.items():
                if key=="cd":
                    self.assertTrue(all(entry["values"]["missing"]=="kmjin.ini" for entry in runs.values()))
                else:
                    self.assertEqual(set(runs),set(board["hosts"]))
            for host, run in sets["harbor"].items():
                self.assertEqual(run["values"]["headless"], sets["steam"][host]["values"]["headless"])
                self.assertEqual(run["values"]["headless"], sets["gog"][host]["values"]["headless"])
                self.assertGreater(run["values"]["players"], 1)
            self.assertIn("OpenGL", sets["harbor"]["linux64"]["outputs"])
            self.assertEqual(history["harbor"]["win32"]["values"]["kg"],204)
            self.assertEqual(history["harbor+parcel"]["armhf"]["values"]["kg"],850)
            self.assertEqual(set(history["steam"]["win64"]["outputs"]),{"OpenGL","Direct3D 11"})
            self.assertEqual(sets["gog"]["arm64"]["outputs"],[])
            self.assertIn('id="pack-platform"',html)
            self.assertIn('id="pack-select"',html)
            latest = public.ROOT/"coverage/evidence/game-v3-linux64-gl.json"
            target = out/latest.name
            target.write_bytes(latest.read_bytes())
            site.matrix.resource_sets.current(out)
            invalid = json.loads(latest.read_bytes())
            invalid["samples"]["harbor"]["players"] = 0
            target.write_text(json.dumps(invalid))
            with self.assertRaises(ValueError):
                site.matrix.resource_sets.current(out)
            target.write_bytes(latest.read_bytes())
            sample=next((public.ROOT/"coverage/evidence").glob("game-v2-win64-gl.json"))
            doc=json.loads(sample.read_bytes())
            doc["samples"]["steam"]["headless"]="0"*16
            (out/sample.name).write_text(json.dumps(doc))
            with self.assertRaises(ValueError):
                site.matrix.resource_sets.current(out)

    def test_archive_export(self):
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            out = Path(temp)
            site.build(out,archive=True)
            actual = {p.relative_to(out).as_posix() for p in out.rglob("*") if p.is_file()}
            self.assertEqual(actual, {"index.html", *site.FILES})
            html = (out / "index.html").read_text(encoding="utf-8")
            self.assertFalse("@@BOARD@@" in html or "evidence/" in html)
            payload = html.split('id="matrix-data"', 1)[1].split('>', 1)[1].split('</script>', 1)[0]
            board = json.loads(payload)
            resources = board["resources"]
            sets = {row["id"]: row for row in resources["sets"]}
            self.assertEqual(set(sets), {"harbor", "harbor+parcel", "island", "steam", "gog", "cd"})
            self.assertEqual(set(resources["hosts"]), {"armhf", "arm64", "win32", "win64", "linux64"})
            for entry in sets.values():
                self.assertEqual(set(entry["platforms"]), set(resources["hosts"]))
                self.assertTrue(entry["format"] and entry["behavior"])
                self.assertNotIn("match", entry)
            self.assertIn("204 кг", sets["harbor"]["behavior"])
            self.assertEqual(sets["harbor+parcel"]["overlays"], ["parcel@1"])
            self.assertIn("80 тактов", sets["steam"]["behavior"])
            self.assertIn('id="pack-select"', html)
            self.assertIn('id="pack-platform"', html)
            self.assertIn('id="pack-program"', html)
            game = resources["game"]
            self.assertTrue(any(row["id"] == "steam" and "Direct3D 11" in row["mode"]
                                and row["platforms"] == ["win64"] for row in game))
            self.assertTrue(all(set(row["platforms"]) <= set(resources["hosts"]) for row in game))
            self.assertTrue(all(row["id"] in sets for row in game))
            drives = [row for row in game if row["mode"].startswith("Полная игра")]
            self.assertTrue({"win64", "linux64"} <= {row["platforms"][0] for row in drives})
            signatures = {}
            for path in (public.ROOT / "coverage/evidence").glob("game-v1-*.json"):
                for key, sample in json.loads(path.read_text(encoding="utf8"))["samples"].items():
                    if "state" in sample:
                        signatures.setdefault(key, set()).add(sample["state"])
            for row in drives:
                self.assertEqual("различаются" in row["behavior"], len(signatures[row["id"]]) > 1)
            # A stable ID belongs in the URL, never in the car's visible title.
            objects = {row[0]: row[2] for row in board["objects"]}
            self.assertIn("TRUCK.COMMON.TRUCKS.2298", objects)
            self.assertEqual("ГАЗель", objects["TECH.00"])
            self.assertFalse(any("TRUCK.COMMON.TRUCKS." in title for title in objects.values()))
            _, items, _ = site.matrix.catalogue()
            self.assertEqual(set(items), {r[0] for k in ("cases", "objects") for r in board[k]})
            self.assertTrue(all(len(r[4]) == len(site.EDITIONS) and set(r[4]) <= set("0123")
                                for k in ("cases", "objects") for r in board[k]))
            for r in board["cases"]:
                for ix, flag in enumerate(r[4]):
                    if flag == "1":
                        self.assertTrue(r[9][ix])
                    elif flag != "0":
                        self.assertIsNone(r[9][ix])
            (out / "extra.tmp").touch()
            with patch.object(site, "archive_data", return_value=board), self.assertRaises(ValueError):
                site.build(out,archive=True)


if __name__ == "__main__":
    unittest.main()
