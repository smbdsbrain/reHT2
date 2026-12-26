"""Wave 0 can be verified without Wine, Pillow or an original installation."""
import copy
import hashlib
from pathlib import Path
import tempfile
import unittest

import ref_collect as collect
import ref_compare as cmp
import ref_inputs as inputs
from reference.instruments import LARGE, MASKS, digits, read_hud


class Instruments(unittest.TestCase):
    def test_numeric_segments(self):
        for mask, value in MASKS.items():
            lit = {p for i, p in enumerate(LARGE) if mask & (64 >> i)}
            self.assertEqual(value, digits(lambda x, y: (x, y) in lit, LARGE, [0]))
        self.assertIsNone(digits(lambda x, y: (x, y) == LARGE[0], LARGE, [0]))
        for color in [(0, 0, 0), (255, 255, 255)]:
            class Pixels:
                def __getitem__(self, _):
                    return color
            self.assertIsNone(read_hud(Pixels())["kmh"])

    def test_clock_jump_keeps_monotonic_latency(self):
        def sample(t, jump, speed):
            return dict(before=[t, t+jump], after=[t+1000, t+jump+1000],
                        kmh=speed, rpm100=2, gear="N", remaining=0)

        a = sample(0, 0, 0)
        b = sample(50000000, 540000000, 10)
        reduced = collect.reduce_pass(dict(samples=[a, b], commands=[]))
        self.assertEqual(reduced["changes"][-1][1], 50000)
        self.assertEqual(reduced["wall_jumps_us"], [[50000, 540000]])
        for wrong in [a, dict(b, gear=None), dict(b, remaining=45)]:
            with self.assertRaises(ValueError):
                collect.reduce_pass(dict(samples=[a, wrong], commands=[]))

    def test_stage_filter(self):
        for name in ["MUSIC/track.mp3", "intro.avi", "owner.pl1", "save/game.dll", "warn.log"]:
            self.assertFalse(inputs.select(name.lower()))
        self.assertTrue(inputs.select("env/bf.way"))
        profile = b"[profile]\r\nsound=on\r\n"
        self.assertEqual(inputs.normalize(profile, {"sound": "off"}), profile.replace(b"on", b"off"))
        with self.assertRaises(ValueError):
            inputs.normalize(profile*2, {"sound": "off"})

    def test_snapshot_detects_new_missing_and_modified(self):
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            (folder/"a").write_bytes(b"a")
            (folder/"b").write_bytes(b"b")
            before = inputs.snapshot(folder)
            (folder/"a").unlink()
            (folder/"b").write_bytes(b"c")
            (folder/"c").write_bytes(b"")
            self.assertEqual(["a", "b", "c"], inputs.changes(before, inputs.snapshot(folder)))


class References(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.paths = {ed: cmp.EVIDENCE/f"ref0-{ed}.json" for ed in ("gog", "steam")}
        cls.originals = {ed: cmp.load(p) for ed, p in cls.paths.items()}

    def test_wrong_edition_or_mixed_archive(self):
        a, b = [v["runs"]["sim2"]["binaries"] for v in self.originals.values()]
        self.assertEqual(a["vehicle.tech"], b["vehicle.tech"])
        for name in ("mess.txt", "king.exe", "merchandise.sch"):
            for wrong in (b[name], None):
                with self.assertRaisesRegex(ValueError, "profile mismatch"):
                    cmp.identify(dict(a, **{name: wrong}), a)
        with self.assertRaises(ValueError):
            cmp.check_original(self.originals["steam"], "gog")

    def test_incomplete_or_inconsistent_capture(self):
        for fault in ("modified", "commands", "changes", "control", "clock", "binaries"):
            data = copy.deepcopy(self.originals["gog"])
            run = data["runs"]["sim3"]
            attempt = run["passes"][0]
            if fault == "modified":
                run["modified"].append("vehicle.tech")
            elif fault == "control":
                run["control"] = "kickdown"
            elif fault == "clock":
                attempt["commands"][1][2] = 0
            elif fault == "binaries":
                run["binaries"]["TRUCK.INI"] = "other"
            else:
                attempt[fault].pop(0)
            with self.assertRaises(ValueError, msg=fault):
                cmp.check_original(data, "gog")

    def test_timing_and_counterexample(self):
        a = self.originals["steam"]["runs"]["sim2"]["passes"][0]
        self.assertEqual(cmp.intervals(a)[:2], [61, 427])
        self.assertEqual(cmp.first_difference([1, 2], [1, 3]), 2)
        self.assertIsNone(cmp.first_difference([1, 2], [1, 2]))
        with self.assertRaises(ValueError):
            cmp.first_difference([1], [1, 2])
        rows = [dict(tick=1, speed_m_s=10, events=2), dict(tick=2, speed_m_s=0, events=4)]
        self.assertEqual(cmp.compare(a, rows, [30, 34])["first_outside"], 1)
        self.assertIsNone(cmp.compare(a, rows, [30, 35])["first_outside"])
        self.assertEqual(cmp.compare(a, rows, [38, 40])["first_outside"], 2)

    def test_separate_stall_and_focus_probes(self):
        for ed, original in self.originals.items():
            trial = cmp.load(cmp.EVIDENCE/f"ref0-timing-{ed}.json")
            self.assertEqual(ed, trial["edition"])
            for mode in cmp.MODES:
                run = trial["runs"]["stall"+mode]
                same = original["runs"]["sim2" if mode == "sim" else "arc1"]
                self.assertEqual(run["binaries"], same["binaries"])
                self.assertEqual(run["modified"], [])
                events = run["focus"]
                self.assertEqual([e[0] for e in events],
                                 ["normal", "missed", "stalled", "stalled", "resumed", "running",
                                  "unfocused", "unfocused", "return", "normal", "clicked", "panel"])
                self.assertEqual([e[1] for e in events], [True]*6+[False]*2+[True]*4)
                self.assertGreater(events[3][3]-events[2][5], 2000000)
                self.assertEqual(events[2][2], events[3][2])
                self.assertLess(events[5][2], events[3][2])
                self.assertEqual(len({e[2] for e in events[6:]}), 1)
                self.assertGreater(events[-1][3]-events[8][5], 5000000)

    def test_published_runs(self):
        expected = {}
        for ed, original in self.originals.items():
            aa = cmp.check_original(original, ed)
            self.assertEqual(set(aa), {f"{m}.{k}" for m in cmp.MODES for k in ("up", "kickdown")})
            for label, control in aa.items():
                self.assertTrue(control["stable"], label)
                for name, attempt in cmp.passes(original, label):
                    expected[ed, name] = (label, attempt)
            self.assertEqual(len([s for s in original["runs"].values() if "focus" in s]), 2)
            self.assertEqual(original["initial"]["cash"], 40000)
            self.assertEqual(original["order"]["limit_s"], 1738)
        self.assertEqual(len(expected), 44)
        first = None
        for platform in ("win32", "win64", "linux64"):
            port = cmp.load(cmp.EVIDENCE/f"ref0-{platform}.json")
            self.assertEqual(port["platform"], platform)
            self.assertEqual(port["margin_kmh"], cmp.LIMIT)
            seen = set()
            for ed, result in port["results"].items():
                original = self.originals[ed]
                self.assertEqual(cmp.digest(self.paths[ed]), result["reference"])
                cmp.identify(result["inputs"], original["runs"]["sim2"]["binaries"])
                self.assertEqual(result["aa"], cmp.check_original(original, ed))
                for name, r in result["runs"].items():
                    seen.add((ed, name))
                    condition, a = expected[ed, name]
                    m = cmp.metrics(a)
                    self.assertEqual(condition, r["condition"])
                    self.assertEqual(r["hud_peak"], m["peak"])
                    self.assertEqual(r["edges"], m["edges"])
                    plan = cmp.drive("105fa13fd71daafd", r["edges"])
                    self.assertEqual(hashlib.sha256(plan).hexdigest(), r["plan"])
                    self.assertEqual(r["shifted_first"], r["edges"][0]+1)
                    self.assertTrue(r["irregular_equal"])
                    self.assertAlmostEqual(r["port_peak"]-r["hud_peak"], r["delta"])
                    self.assertGreater(r["port_peak"], result["aa"][condition]["band"][1]+cmp.LIMIT)
                    self.assertTrue(0 < r["first_outside"] <= r["peak_tick"])
            self.assertEqual(seen, set(expected))
            if first is None:
                first = port["results"]
            self.assertEqual(first, port["results"])
