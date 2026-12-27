"""Player-facing paths and protection of local career inputs."""
import argparse
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import play


class LaunchTests(unittest.TestCase):
    def test_game_command(self):
        (self.data/"set.json").write_text('{"id":"steam"}')
        args = argparse.Namespace(program=self.program, data=self.data, edition="steam", profile=self.profile,
                                  check=False, headless=True)
        cmd = play.game_command(args)
        self.assertEqual(cmd,[self.program,"--sets",self.data.parent,"--set","steam","--profile",self.profile,"--headless"])
        args.edition = "gog"
        with self.assertRaises(ValueError):
            play.game_command(args)

    def test_graphical_default_starts_the_launcher(self):
        root = self.data.parent
        binary = (root / "build/Windows/enhanced-x64/Release/reht2.exe" if play.os.name == "nt"
                  else root / "build/Linux/enhanced/reht2")
        launcher = binary.with_name("reht2_launcher" + binary.suffix)
        binary.parent.mkdir(parents=True)
        binary.touch()
        launcher.touch()
        (root / "sets").mkdir()
        (self.data / "set.json").write_text('{"id":"steam"}')
        args = argparse.Namespace(program=None, data=self.data, edition="steam", profile=self.profile,
                                  check=False, headless=False)
        with patch.object(play, "ROOT", root):
            command = play.game_command(args)
            self.assertEqual(command[0], launcher)
            self.assertEqual([command[i+1] for i, flag in enumerate(command) if flag == "--sets"],
                             [root, root / "sets"])
            self.assertEqual(command[command.index("--set")+1], "steam")
            for mode in ("check", "headless"):
                setattr(args, mode, True)
                self.assertEqual(play.game_command(args)[0], binary)
                setattr(args, mode, False)

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        base = Path(temp.name).resolve()
        self.profile = base / "driver"
        self.data = base / "game"
        self.data.mkdir()
        self.program = base / "trip"
        self.program.touch()
        self.tables = base / "tables"
        self.tables.mkdir()
        for name in ("merchandise.txt", "evehicles.txt"):
            (self.tables / name).write_bytes(b"fixture")
        self.opts = argparse.Namespace(program=self.program, data=self.data, edition="steam", screen=2,
                                       career=False, supply=None, table_dir=None, from_save=None)

    def test_free_ride(self):
        cmd = play.command(self.opts, self.profile)
        self.assertIn("--menu", cmd)
        self.assertNotIn("--career", cmd)
        self.assertNotIn("--run-save", cmd)
        self.assertEqual(list(self.data.iterdir()), [])

    def test_installation(self):
        with self.assertRaises(ValueError):
            play.command(self.opts, self.data / "saves")
        self.assertEqual(list(self.data.iterdir()), [])

    def test_missing_stock(self):
        self.opts.career = True
        self.opts.table_dir = self.tables
        with self.assertRaises(ValueError):
            play.command(self.opts, self.profile)

    def test_local_stock(self):
        self.opts.career = True
        self.opts.table_dir = self.tables
        self.opts.from_save = [self.tables / "input.pl1"]
        with patch.object(play, "stock_from_saves", return_value=b"first"):
            new = play.command(self.opts, self.profile)
            self.assertEqual(play.command(self.opts, self.profile), new)
        stock = self.profile / "stock.rhto"
        self.assertEqual(new[new.index("--supply") + 1], str(stock))
        self.assertIn("--free", new)
        with patch.object(play, "stock_from_saves", return_value=b"other"):
            with self.assertRaises(ValueError):
                play.command(self.opts, self.profile)
        self.assertEqual(stock.read_bytes(), b"first")
        self.opts.from_save = None
        self.assertEqual(new, play.command(self.opts, self.profile))

    def test_corrupted_save(self):
        self.opts.career = True
        self.opts.table_dir = self.tables
        file = self.tables / "bad.pl1"
        file.write_bytes(bytes(1024))
        self.opts.from_save = [file]
        with self.assertRaises(ValueError):
            play.command(self.opts, self.profile)
        self.assertFalse((self.profile / "stock.rhto").exists())
        self.assertEqual(file.read_bytes(), bytes(1024))

    def test_smoke_uses_temporary_files(self):
        self.opts.career = True
        self.opts.table_dir = self.tables
        self.opts.supply = self.tables / "stock.rhto"
        self.opts.supply.touch()
        cmd = play.command(self.opts, self.profile)
        with patch.object(play.subprocess, "run") as run:
            run.return_value.stdout = b'{"ticks":80,"speed":1,"resumed":80,"career":{"loads":1,"ticket":3}}'
            play.check_launch(cmd, True)
            self.assertEqual(run.call_count, 2)
            for call in run.call_args_list:
                for value in call.args[0]:
                    self.assertNotIn(str(self.profile), value)


if __name__ == "__main__":
    unittest.main()
